/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * T096 SX1262 owner. Semtech DS.SX1261-2.W.APP rev2.2 sections13-15;
 * Heltec Mesh_Node_T096_V0.2 schematic / official FEM control table.
 * Public Zephyr SPI/GPIO and allocated nrfx TIMER4/GPIOTE/PPI only.
 */
#include "lora_hw.h"
#include "lora_watchdog.h"
#include "capture.h"
#include "radio_nrf5_resources.h"
#include <errno.h>
#include <nrfx_gpiote.h>
#include "r2_ppi.h"
#include <nrfx_timer.h>
#include <string.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#define R2_LOCK_UNIT 25u
#include "health_lock.h"

#define SPI_BYTES (R2_LORA_HW_BYTES + 3u)
#ifdef R2_HT1
/* T1 uses SX1262 DIO2 RF switching, with no T096 FEM GPIOs. */
#define CUTOFF_PIN NRF_GPIO_PIN_MAP(0, 2)
#define BUSY_PIN NRF_GPIO_PIN_MAP(0, 29)
#define DIO_PIN NRF_GPIO_PIN_MAP(0, 31)
#define TX_CHIP_DBM 21
#define TCXO_VOLTAGE 2u /* SX1262 SetDIO3AsTCXOCtrl encoding for 1.8 V. */
#else
#define CUTOFF_PIN NRF_GPIO_PIN_MAP(0, 12)
#define BUSY_PIN NRF_GPIO_PIN_MAP(0, 19)
#define DIO_PIN NRF_GPIO_PIN_MAP(0, 21)
/* SX1262 drive into the T096 external PA; nominal board output ~28dBm. */
#define TX_CHIP_DBM 18
#define TCXO_VOLTAGE 2u
#endif
#define RX_GAIN_REG 0x08acu
#define RX_GAIN_BOOSTED 0x96u
#define TIMING_CUTOFF_US 360000u
#define DIAGNOSTIC_CUTOFF_US 450000u
#define BUSY_MS 30u
#define DMA_MS 10u
#define SX1262_IRQ_RX_DONE 0x02u
#define SX1262_IRQ_HEADER_VALID 0x10u
BUILD_ASSERT(EVENT_TIMER_ID != 3 && EVENT_TIMER_ID != 4);
BUILD_ASSERT(IS_ENABLED(CONFIG_SOC_NRF52840));
BUILD_ASSERT(!IS_ENABLED(CONFIG_PM_DEVICE_RUNTIME));
BUILD_ASSERT(!DT_NODE_HAS_STATUS(DT_NODELABEL(timer4), okay));
#ifdef __ZEPHYR__
static nrfx_timer_t cutoff = NRFX_TIMER_INSTANCE(NRF_TIMER4);
/* nrfx 4 stores channel ownership in the GPIO driver's instance. */
static nrfx_gpiote_t *capture_gpiote(void)
{
 return gpio_nrf_gpiote_by_port_get(DEVICE_DT_GET(DT_NODELABEL(gpio0)));
}
#else
static const nrfx_timer_t cutoff = NRFX_TIMER_INSTANCE(4);
static const nrfx_gpiote_t gpiote = NRFX_GPIOTE_INSTANCE(0);
static const nrfx_gpiote_t *capture_gpiote(void){return &gpiote;}
#endif
static const struct device *const spi = DEVICE_DT_GET(DT_NODELABEL(spi1));
static const struct gpio_dt_spec reset =
    GPIO_DT_SPEC_GET(DT_NODELABEL(lora_reset), gpios);
#ifndef R2_HT1
static const struct gpio_dt_spec ctx =
    GPIO_DT_SPEC_GET(DT_NODELABEL(lora_ctx), gpios);
static const struct gpio_dt_spec power =
    GPIO_DT_SPEC_GET(DT_NODELABEL(lora_fem_power), gpios);
#endif
static const struct gpio_dt_spec busy =
    GPIO_DT_SPEC_GET(DT_NODELABEL(lora_busy), gpios);
static const struct gpio_dt_spec dio =
    GPIO_DT_SPEC_GET(DT_NODELABEL(lora_dio1), gpios);
static const struct gpio_dt_spec chip_select =
    GPIO_DT_SPEC_GET(DT_NODELABEL(lora_cs), gpios);
static const struct spi_config spi_config = {
    .frequency = 8000000,
    .operation = SPI_WORD_SET(8) | SPI_TRANSFER_MSB,
    .slave = 0};
/* SPI1 has exactly this peripheral. NSS is explicitly GPIO-owned: the pinned
 * async SPI backend calls completion BEFORE its own GPIO-CS finalization.
 * With no SPI-context CS, callback retirement cannot race a later CS change. */
static K_SEM_DEFINE(completed, 0, 1);
static uint8_t dma_tx[SPI_BYTES], dma_rx[SPI_BYTES];
static struct spi_buf tx_buffer = {.buf = dma_tx}, rx_buffer = {.buf = dma_rx};
static const struct spi_buf_set tx_buffers = {.buffers = &tx_buffer,
                                              .count = 1};
static const struct spi_buf_set rx_buffers = {.buffers = &rx_buffer,
                                              .count = 1};
static struct gpio_callback dio_callback;
static struct r2_capture edge;
static uint64_t edge_us;
static uint64_t active_epoch;
static uint32_t generation, edge_generation;
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
static atomic_t prepared_budget;
static uint32_t prepared_generation;
#endif
static nrf_ppi_channel_t cutoff_channel,done_channel;
static uint8_t task_channel;
static bool resources, capture_owned, receive_mode;
/* Init failures are permanent faults, but even a partial owner is inhibited. */
static uint8_t resource_flags;
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
static uint8_t passive_phy;
#ifdef R2_LORA_HW_CONFIG_LOST
static uint32_t hf_sync;
#endif
static uint64_t source_until_tick;
static void reject_launch(unsigned,unsigned,uint32_t,uint32_t,uint64_t,uint64_t,bool);

#endif
#define HAVE_CUTOFF_CHANNEL 1u
#define HAVE_CUTOFF_TIMER 2u
#define HAVE_BUSY_TRIGGER 4u
#define HAVE_DONE_CHANNEL 8u
#ifdef R2_HT1
#define HAVE_RESET_TASK 16u
/* GPIOTE owns the pad independently of the GPIO OUT latch. */
static bool reset_asserted(void) {
  return resource_flags & HAVE_RESET_TASK ? !nrf_gpio_pin_read(CUTOFF_PIN) :
                                           !nrf_gpio_pin_out_read(CUTOFF_PIN);
}
#endif
static atomic_t running, dma_inflight, result, fault, latched, phase,
    cutoff_expired, stop_serial, launch_aborted;
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
static atomic_t rx_done_armed;
#endif
static struct r2_lora_hw_diag counters;
#define wd r2_diag_scratch.lora
static int enable_fem(bool transmit, uint32_t budget, uint64_t latest_finish,
                      bool *deferred);
/* phase:0 inhibited/reset,1 idle,2 single RX,3 retired TX command,
 * 4 software TX launch not yet retired. No SPI or waiting from IRQ. */
static uint64_t now_us(void) { return k_ticks_to_us_floor64(k_uptime_ticks()); }
static void count(uint32_t *v) {
  if (*v != UINT32_MAX)
    ++*v;
}
static void stage(unsigned value) {
  unsigned key=irq_lock();
  wd.stage=(value<<8)|dma_tx[0];wd.stage_at=k_uptime_get_32();
  irq_unlock(key);
}
static void note_fault(int rc,bool terminal) {
  unsigned key=irq_lock();
  /* Preserve the first terminal cause. A terminal cause supersedes an
   * uncommitted recoverable launch, counted as coalesced, never as saved. */
  if(wd.terminal||(wd.serial!=wd.saved&&!terminal)) {
    count(&wd.coalesced);irq_unlock(key);return;
  }
  if(wd.serial!=wd.saved)count(&wd.coalesced);
  if(wd.serial!=UINT32_MAX)++wd.serial;
  uint32_t at=k_uptime_get_32();
  uint32_t *p=wd.record;
  p[0]=R2_LORA_FAULT_MAGIC;p[1]=(uint32_t)rc;p[2]=at;
  p[3]=wd.stage;p[4]=wd.stage_at;
  p[5]=(uint32_t)atomic_get(&phase)|((uint32_t)!!atomic_get(&running)<<8)|
    ((uint32_t)!!atomic_get(&dma_inflight)<<9)|((uint32_t)atomic_get(&latched)<<10)|
    ((uint32_t)capture_owned<<12)|((uint32_t)receive_mode<<13)|
    ((uint32_t)atomic_get(&launch_aborted)<<14)|((uint32_t)!!atomic_get(&cutoff_expired)<<16);
  p[6]=generation;p[7]=(uint32_t)edge.epoch;p[8]=(uint32_t)edge.tick;p[9]=(uint32_t)(edge.tick>>32);
  int busy_value=gpio_pin_get_dt(&busy),dio_value=gpio_pin_get_dt(&dio),
      cs_value=gpio_pin_get_dt(&chip_select);
  p[10]=wd.irq_status|((uint32_t)(busy_value>0)<<16)|((uint32_t)(dio_value>0)<<17)|
    ((uint32_t)(busy_value<0)<<18)|((uint32_t)(dio_value<0)<<19)|
    ((uint32_t)(cs_value>0)<<20)|((uint32_t)(cs_value<0)<<21);
  p[11]=(uint32_t)atomic_get(&stop_serial);
  p[12]=counters.spi_ok;p[13]=counters.spi_error;p[14]=counters.cutoffs;
  p[15]=(counters.launch_aborts>65535?65535:counters.launch_aborts)|((uint32_t)counters.busy_aborts<<16);
  if(terminal){wd.terminal=1;wd.fault_at=at;}
  irq_unlock(key);
}
static void inhibit(void) {
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
  atomic_clear(&prepared_budget);
#endif
  unsigned key = irq_lock();
  atomic_clear(&running);
#ifdef R2_HT1
  int r = 0;
  if (resource_flags & HAVE_RESET_TASK)
    nrfx_gpiote_clr_task_trigger(capture_gpiote(), CUTOFF_PIN);
  else
    r = gpio_pin_set_dt(&reset, 1);
#else
  if (resources)nrfx_gpiote_clr_task_trigger(capture_gpiote(), CUTOFF_PIN);
#endif
  if(resource_flags&HAVE_CUTOFF_CHANNEL)(void)nrfx_ppi_channel_disable(cutoff_channel);
  if(resource_flags&HAVE_DONE_CHANNEL)(void)nrfx_ppi_channel_disable(done_channel);
  if(resource_flags&HAVE_CUTOFF_TIMER)nrfx_timer_disable(&cutoff);
  if(resource_flags&HAVE_BUSY_TRIGGER)nrfx_gpiote_trigger_disable(capture_gpiote(),BUSY_PIN);
#ifdef R2_HT1
  if (r || !reset_asserted()) atomic_cas(&fault, 0, r ? r : -EIO);
#else
  int rc = gpio_pin_set_dt(&ctx, 0);
  int p = gpio_pin_set_dt(&power, 0);
  int r = gpio_pin_set_dt(&reset, 1);
  if (rc || p || r)
    atomic_cas(&fault, 0, rc ? rc : p ? p : r);
#endif
  atomic_clear(&phase);
  irq_unlock(key);
}
static int fail(int rc) {
  note_fault(rc,true);
  atomic_cas(&fault, 0, rc);
  inhibit();
  return rc;
}
static void latch_edge(atomic_val_t state) {
  if (!r2_capture_lora(&edge)) {
    /* A delayed/invalid timestamp drops this observation, not BLE or the
     * radio owner. The worker still verifies cause and retires the FIFO.
     * Epoch zero can never become a valid projected timing event. */
    edge = (struct r2_capture){0};
    count(&counters.invalid_capture);
  }
  edge_us = now_us();
  edge_generation = generation;
  if (resources)
    nrfx_timer_disable(&cutoff);
  atomic_set(&latched, state);
}
static void cutoff_irq(nrf_timer_event_t event, void *unused) {
  if (event == NRF_TIMER_EVENT_COMPARE0 &&
      (atomic_get(&phase) == 3 || atomic_get(&phase) == 4) &&
#ifdef R2_HT1
      reset_asserted()) {
#else
      !atomic_get(&latched)) {
    /* Higher-priority BLE may delay the software DIO callback past this
     * compare. A pending physical DIO already captured CC4 and inhibited
     * the FEM. Latch it now; only the worker's IRQ-status read can classify
     * DONE versus chip timeout. Neither IRQ arrival becomes a timestamp. */
    if (gpio_pin_get_dt(&dio) > 0) {
      latch_edge(2); /* Ordinary DIO callback is still pending. */
      return;
    }
    /* The hardware compare -> CSD CLR route already inhibited the FEM. */
#endif
    if (atomic_get(&phase) == 4 && !wd.command_committed) {
      /* BLE can preempt this low-priority worker before/during SetTx. The
       * original hardware window still ends now: reset aborts any partial
       * RF and cancels further commands. No completed-launch claim exists.
       * This may have reached a listener, so the caller must retire the
       * proposed sequence and perform full bounded DMA/capture closure.
       * A real SPI error or a retired TX timeout remains permanently fatal. */
      atomic_set(&launch_aborted, 1);
      count(&counters.launch_aborts);
      note_fault(-EINTR,false);
      inhibit();
      return;
    }
    atomic_set(&cutoff_expired, 1);
    count(&counters.cutoffs);
    /* A preempted worker must not resume into SetTx after its FEM window.
     * Assert reset and cancel commands without SPI, including an already
     * submitted transfer. An earlier latched DONE retains its physical event.
     */
    (void)fail(-ETIMEDOUT);
  }
}
static void dio_irq(const struct device *dev, struct gpio_callback *cb,
                    uint32_t pins) {
  if (!atomic_get(&running))
    return;
#ifdef R2_HT1
  /* A compare at the same time as DIO1 can already have reset the chip. */
  if (reset_asserted()) return;
#endif
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
  /* The second edge reuses CC4. The header snapshot remains in edge. */
  if (atomic_get(&rx_done_armed)) return;
#endif
  if (atomic_cas(&latched, 2, 1))
    return; /* The cutoff ISR already captured this exact pending edge. */
  /* TX: DONE has inhibited FEM; timestamp is the earlier one-shot BUSY.
   * RX: first HeaderValid edge stays HIGH until DONE/error. Leave RX enabled
   * and keep its physical capture frozen while the packet finishes. */
  if (atomic_get(&latched)) {
    count(&counters.overflow);
    return;
  }
  latch_edge(1);
}
static void spi_done(const struct device *dev, int rc, void *unused) {
  bool callback_ok = !rc;
  bool set_tx = dma_tx[0] == 0x83 && atomic_get(&phase) == 4;
  if (!rc && set_tx) {
    bool deferred = false;
    rc = enable_fem(true, wd.launch_budget, wd.launch_finish, &deferred);
    if (deferred) {
      /* Bytes arrived, but NSS is still LOW: reset BEFORE releasing it.
       * No new RF window/source permission is created after this deadline.
       * Conservatively consume this identity and require complete closure. */
      atomic_set(&launch_aborted, 3);
      count(&counters.launch_aborts);
      wd.stage=(R2_LORA_STAGE_PRECOMMIT<<8)|0x83u;
      wd.stage_at=wd.precommit_ms;
      note_fault(-EINTR, false);
      inhibit();
      rc = -ECANCELED;
    }
  }
  if (rc && (!callback_ok || rc != -ECANCELED) && !atomic_get(&fault)) {
    /* A failed transfer may contain a partial command. Assert reset BEFORE
     * raising NSS; it must not accidentally commit that command as success. */
    note_fault(rc, true);
    atomic_cas(&fault, 0, rc);
    inhibit();
  }
  /* Successful SetTx releases NSS in the same bounded FEM fence below.
   * Other completions/errors/cancellations release only this GPIO. No SPI,
   * wait, buffer mutation or resource reuse occurs in this callback. */
  if (!set_tx || rc) {
    int cs = gpio_pin_set_dt(&chip_select, 0);
    if (cs && (!rc || (callback_ok && rc == -ECANCELED)))
      rc = cs;
  }
  /* A completed DMA canceled by our stop/reset fence is not a peripheral
   * callback error. Preserve genuine callback errno verbatim. The worker's
   * existing running/abort/fault checks classify this internal cancellation. */
  if (callback_ok && rc == -ECANCELED && !atomic_get(&running))
    rc = 0;
  if (rc && !atomic_get(&fault)) {
    note_fault(rc, true);
    atomic_cas(&fault, 0, rc);
    inhibit();
  }
  atomic_set(&result, rc);
  atomic_clear(&dma_inflight);
  k_sem_give(&completed);
}
#if defined(R2_LORA_DUAL_PROFILE) && !defined(R2_HT1)
static uint64_t set_tx_floor;
static uint16_t post_busy_aborts,post_busy_edges;
uint32_t r2_lora_hw_sr_busy(void){
 unsigned key=irq_lock();
 uint32_t value=post_busy_aborts|((uint32_t)post_busy_edges<<16);
 irq_unlock(key);
 return value;
}
#endif
static int busy_deadline(void) {
  unsigned key = irq_lock();
  int rc = -ETIMEDOUT;
  if (!atomic_get(&running))
    rc = -ECANCELED;
  else {
    /* Re-read under the fence: a preempted old HIGH observation cannot turn
     * an already-ready chip into a timeout. No SPI or wait inside the fence. */
    int high = gpio_pin_get_dt(&busy);
    if (high <= 0)
      rc = high;
    else {
      counters.last_busy_op = dma_tx[0];
      if (dma_tx[0] == 0x83 && atomic_get(&phase) == 4 &&
          !atomic_get(&fault) && !atomic_get(&dma_inflight)) {
#if defined(R2_LORA_DUAL_PROFILE) && !defined(R2_HT1)
      /* A delayed worker can see BUSY high again after the first falling
       * edge. Only that command's one-shot PPI timestamp can prove the
       * original wait completed within budget. This retires the SetTx
       * command only. DIO, IRQ status and the physical cutoff still govern
       * TX completion. Each later SPI operation checks BUSY anew. */
      if(LP_FAST_PAIR&&wd.command_committed){
        struct r2_lora_hw_edge start;
        if(r2_lora_hw_tx_edge(&start)&&start.generation==generation&&
           start.tick>=set_tx_floor&&start.tick-set_tx_floor<=BUSY_MS*16000u){
          if(post_busy_edges!=UINT16_MAX)++post_busy_edges;
          irq_unlock(key);
          return 0;
        }
        if(post_busy_aborts!=UINT16_MAX)++post_busy_aborts;
      }
#endif
      /* Only an unretired SetTx launch can take this bounded reset path.
       * RF delivery is ambiguous; the caller consumes its sequence and
       * closes before retry. A stuck BUSY remains visible, never hidden as
       * a successful launch. Other operations and real DMA errors fault. */
      atomic_set(&launch_aborted, 2);
      count(&counters.launch_aborts);
      if (counters.busy_aborts != UINT16_MAX)
        ++counters.busy_aborts;
      note_fault(-EINTR,false);
      inhibit();
      rc = -ECANCELED;
      }
    }
  }
  irq_unlock(key);
  return rc;
}
static int wait_busy(void) {
  int64_t until = k_uptime_get() + BUSY_MS;
  for (;;) {
    if (!atomic_get(&running))
      return -ECANCELED;
    int value = gpio_pin_get_dt(&busy);
    if (value < 0)
      return value;
    if (!value)
      return 0;
    if (k_uptime_get() >= until)
      return busy_deadline();
    k_sleep(K_MSEC(1));
  }
}
static int transfer(size_t n) {
  if (!atomic_get(&running))
    return -ECANCELED;
  if (atomic_get(&dma_inflight) || atomic_get(&fault))
    return -EBUSY;
  stage(R2_LORA_STAGE_BUSY_BEFORE);
  int rc = wait_busy();
  if (rc)
    return rc;
  tx_buffer.len = rx_buffer.len = n;
  k_sem_reset(&completed);
  rc = gpio_pin_set_dt(&chip_select, 1);
  if (rc)
    return fail(rc);
  atomic_set(&dma_inflight, 1);
  stage(R2_LORA_STAGE_DMA);
  bool set_tx = dma_tx[0] == 0x83 && atomic_get(&phase) == 4;
#ifdef R2_LORA_FIXED500_EXPERIMENT
  /* SPI1 is private to this owner. Keep the four-byte async submission
   * together across thread scheduling. IRQs and all completion waits
   * remain outside this scheduling constraint. */
  bool scheduled_tx = set_tx && wd.launch_finish;
  if (scheduled_tx)
    k_sched_lock();
#endif
  if (set_tx) {
    /* Start the local precommit budget at SPI submission. Waiting to run or
     * for BUSY still consumes the original RF finish and source bounds. */
    wd.precommit_us = (uint32_t)now_us();
    wd.precommit_ms = k_uptime_get_32();
  }
  rc = spi_transceive_cb(spi, &spi_config, &tx_buffers, &rx_buffers, spi_done,
                         NULL);
#ifdef R2_LORA_FIXED500_EXPERIMENT
  if (scheduled_tx)
    k_sched_unlock();
#endif
  if (rc) {
    atomic_clear(&dma_inflight);
    count(&counters.spi_error);
    int failed = fail(rc); /* Reset before a rejected/partial command's NSS. */
    (void)gpio_pin_set_dt(&chip_select, 0);
    return failed;
  }
  if (k_sem_take(&completed, K_MSEC(DMA_MS))) {
    /* Driver/DMA still owns both buffers AND descriptors. Permanent fault:
     * never mutate/retry/release/uninit these objects, even if callback late.
     */
    count(&counters.spi_error);
    return fail(-ETIMEDOUT);
  }
  rc = atomic_get(&result);
  if (rc) {
    count(&counters.spi_error);
    return fail(rc);
  }
  count(&counters.spi_ok);
  stage(R2_LORA_STAGE_BUSY_AFTER);
  return wait_busy();
}
static int command(uint8_t op, const uint8_t *args, size_t n) {
  if (!atomic_get(&running))
    return -ECANCELED;
  if (atomic_get(&fault) || atomic_get(&dma_inflight))
    return -EBUSY;
  if (n + 1 > SPI_BYTES)
    return -EINVAL;
  dma_tx[0] = op;
  if (n)
    memcpy(dma_tx + 1, args, n);
  return transfer(n + 1);
}
static bool status_ok(uint8_t s) {
  unsigned v = (s >> 1) & 7u;
  return s && s != 255 && v != 3 && v != 4 && v != 5;
}
static bool capture_live(void) {
  struct r2_capture current;
  return r2_capture_now(&current) && current.epoch == active_epoch;
}
static int reg_write(uint16_t reg, uint8_t value) {
  uint8_t a[] = {reg >> 8, reg, value};
  return command(0x0d, a, sizeof(a));
}
static int reg_read(uint16_t reg, uint8_t *value) {
  uint8_t a[] = {reg >> 8, reg, 0, 0};
  int rc = command(0x1d, a, sizeof(a));
  if (!rc && !status_ok(dma_rx[3]))
    rc = -EIO;
  if (!rc)
    *value = dma_rx[4];
  return rc;
}
static int packet_params(uint8_t length) {
  const uint8_t a[] = {0, 12, 0, length, 1, 0};
  return command(0x8c, a, sizeof(a));
}
static int clear_irq(void) {
  const uint8_t a[] = {0xff, 0xff};
  return command(0x02, a, sizeof(a));
}
static int mask_irq(bool tx) {
  /* HeaderValid is the first successful RX cause. Do not clear it until
   * RxDone: DIO remains high and its first edge cannot be replaced. Errors
   * win over success. PreambleDetected is acquisition-dependent; LoRa has
   * no SyncWordValid IRQ (that event is GFSK-only). */
  uint16_t flags = tx ? 0x201 : 0x272;
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
#ifndef R2_LORA_FIXED500_EXPERIMENT
  if(!tx&&passive_phy==R2_LORA_DTS)flags=0x262; /* DIO rises at physical RxDone. */
#endif
#endif
  uint8_t a[] = {flags >> 8, flags, flags >> 8, flags, 0, 0, 0, 0};
  return command(0x08, a, sizeof(a));
}
static int enable_fem(bool transmit, uint32_t budget, uint64_t latest_finish,
                      bool *deferred) {
  if (deferred)
    *deferred = false;
  unsigned key = irq_lock();
  int rc = -ECANCELED;
  if (atomic_get(&running) && !atomic_get(&fault)) {
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
    if(transmit){
      struct r2_capture at;
      uint64_t required=((uint64_t)budget+R2_LORA_HW_LAUNCH_MARGIN_US)*16;
      if(!r2_capture_now(&at)||at.epoch!=active_epoch||at.tick>=source_until_tick||
         required>source_until_tick-at.tick){
        reject_launch(R2_LORA_REJECT_SOURCE,4,generation,budget+R2_LORA_HW_LAUNCH_MARGIN_US,source_until_tick,latest_finish,false);
        if(deferred)*deferred=true;
        irq_unlock(key);return -EAGAIN;
      }
#if defined(R2_LORA_DUAL_PROFILE) && !defined(R2_HT1)
      set_tx_floor=at.tick;
#endif
    }
#endif
    uint64_t now = now_us();
    if (transmit && latest_finish &&
        (now >= latest_finish ||
         (uint64_t)budget + R2_LORA_HW_LAUNCH_MARGIN_US > latest_finish - now)) {
      #if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
      reject_launch(R2_LORA_REJECT_FINISH,5,generation,budget+R2_LORA_HW_LAUNCH_MARGIN_US,source_until_tick,latest_finish,false);
#endif
      if (deferred)
        *deferred = true;
      irq_unlock(key);
      return -EAGAIN;
    }
    bool check_precommit = transmit;
#ifdef R2_LORA_FIXED500_EXPERIMENT
    /* A scheduled packet has an absolute finish and a capture-domain source
     * bound, both checked above. Worker delay after the software submit stamp
     * cannot consume an extra packet-length window before NSS commits. */
    check_precommit = transmit && !latest_finish;
#endif
    if (check_precommit && (uint32_t)((uint32_t)now - wd.precommit_us) > budget) {
      if (deferred)
        *deferred = true;
      irq_unlock(key);
      return -EAGAIN;
    }
    /* T096 KCT8103L: RX LNA CSD=1,CTX=0; TX CSD=1,CTX=1,DIO2(CPS)=1.
     * Chip drive is18dBm; nominal PA output is28dBm, not measured power. */
#ifdef R2_HT1
    rc = 0; /* The SX1262 owns its DIO2 switch in both directions. */
#else
    /* In RX standby DIO2/CPS stays low. CTX high selects the KCT8103L
     * bypass path there. Only the existing TX branch can issue SetTx. */
    bool ctx_high = transmit;
#ifdef R2_T096_TIMING_TRIAL
    if (!transmit && r2_lora_sr_rx_bypass()) ctx_high = true;
#endif
    rc = gpio_pin_set_dt(&ctx, ctx_high ? 1 : 0);
#endif
    if (!rc && transmit) {
      wd.launch_us=(uint32_t)now;wd.launch_ms=(uint32_t)(now/1000u);
      atomic_clear(&cutoff_expired);
      nrfx_timer_clear(&cutoff);
      nrfx_timer_extended_compare(&cutoff, NRF_TIMER_CC_CHANNEL0, budget,
                                  NRF_TIMER_SHORT_COMPARE0_STOP_MASK, true);
      rc = nrfx_ppi_channel_enable(cutoff_channel) == NRFX_SUCCESS ? 0 : -EIO;
      if (!rc)
        nrfx_timer_enable(&cutoff);
    }
#ifndef R2_HT1
    if (!rc)
      nrfx_gpiote_set_task_trigger(capture_gpiote(), CUTOFF_PIN);
#endif
    if (!rc && transmit) {
      /* All command bytes have retired from DMA. Start the ORIGINAL FEM
       * window immediately before the real NSS command-commit edge. This
       * GPIO/timer fence contains no SPI or scheduler calls. BLE priorities stay
       * unchanged; a delayed worker return cannot renew this window. */
      /* Arm only after the SetTx bytes have retired, immediately before its
       * NSS commit. No preceding command/internal BUSY fall can masquerade
       * as this packet's start. BUSY must still be low before commit. */
      int level=gpio_pin_get_dt(&busy);
      if(level)rc=level<0?level:-EIO;
      else rc=r2_capture_lora_arm(true);
#if defined(R2_T096_TIMING_TRIAL) && defined(__ZEPHYR__)
      /* SR and HF. Quantize both NSS releases to the next 8 us grid
       * inside the existing 1 ms margin, after source and cutoff checks.
       * Worker lateness changes the slot index, not the intended phase. */
      bool align=!rc&&r2_lora_sr_grid_tx();
      uint32_t phase_tick=align?r2_capture_sr_align_locked(r2_lora_sr_slot_phase()):0;
#endif
      if(!rc)rc=atomic_get(&running) ? gpio_pin_set_dt(&chip_select, 0) : -ECANCELED;
      if (!rc) {
        wd.command_commit_us = (uint32_t)now_us();
        wd.command_committed = 1;
#if defined(R2_T096_TIMING_TRIAL) && defined(__ZEPHYR__)
        if(align)r2_lora_sr_commit_phase(phase_tick);
#endif
      }
    }
  }
  irq_unlock(key);
  return rc;
}
static int init_resources(void) {
  if (resources)
    return 0;
  if (!device_is_ready(spi) || !nrfx_gpiote_init_check(capture_gpiote()))
    return -ENODEV;
  if (gpio_pin_configure_dt(&chip_select, GPIO_OUTPUT_INACTIVE))
    return -EIO;
  if (gpio_pin_configure_dt(&busy, GPIO_INPUT) ||
      gpio_pin_configure_dt(&dio, GPIO_INPUT))
    return -EIO;
  if (nrfx_gpiote_channel_alloc(capture_gpiote(), &task_channel) != NRFX_SUCCESS)
    return -ENOMEM;
  nrfx_gpiote_output_config_t output = {.drive = NRF_GPIO_PIN_S0S1,
                                        .input_connect =
#ifdef R2_HT1
                                            NRF_GPIO_PIN_INPUT_CONNECT,
#else
                                            NRF_GPIO_PIN_INPUT_DISCONNECT,
#endif
                                        .pull = NRF_GPIO_PIN_NOPULL};
  nrfx_gpiote_task_config_t task = {.task_ch = task_channel,
                                    .polarity = NRF_GPIOTE_POLARITY_TOGGLE,
                                    .init_val = NRF_GPIOTE_INITIAL_VALUE_LOW};
  if (nrfx_gpiote_output_configure(capture_gpiote(), CUTOFF_PIN, &output, &task) !=
      NRFX_SUCCESS)
    return -EIO;
  nrfx_gpiote_out_task_enable(capture_gpiote(), CUTOFF_PIN);
#ifdef R2_HT1
  resource_flags|=HAVE_RESET_TASK;
#endif
  nrfx_gpiote_clr_task_trigger(capture_gpiote(), CUTOFF_PIN);
  if (nrfx_ppi_channel_alloc(&cutoff_channel) != NRFX_SUCCESS)
    return -ENOMEM;
  resource_flags|=HAVE_CUTOFF_CHANNEL;
  if(nrfx_ppi_channel_disable(cutoff_channel)!=NRFX_SUCCESS)return -EIO;
  nrfx_timer_config_t cfg = NRFX_TIMER_DEFAULT_CONFIG(1000000);
  cfg.bit_width = NRF_TIMER_BIT_WIDTH_32;
  cfg.interrupt_priority = 6;
#ifdef __ZEPHYR__
  IRQ_CONNECT(TIMER4_IRQn, 6, nrfx_timer_irq_handler, &cutoff, 0);
#else
  IRQ_CONNECT(TIMER4_IRQn, 6, nrfx_isr, nrfx_timer_4_irq_handler, 0);
#endif
  if (nrfx_timer_init(&cutoff, &cfg, cutoff_irq) != NRFX_SUCCESS)
    return -EIO;
  resource_flags|=HAVE_CUTOFF_TIMER;
  if (nrfx_ppi_channel_assign(
          cutoff_channel, nrfx_timer_compare_event_address_get(&cutoff, 0),
          nrfx_gpiote_clr_task_address_get(capture_gpiote(), CUTOFF_PIN)) != NRFX_SUCCESS)
    return -EIO;
  if (nrfx_ppi_channel_fork_assign(cutoff_channel, 0) != NRFX_SUCCESS)
    return -EIO;
  /* BUSY is a dedicated event, with its IRQ disabled. PPI captures the first
   * falling edge after SetTx commit even while BLE preempts the CPU. */
  if (gpio_pin_interrupt_configure_dt(&busy, GPIO_INT_EDGE_FALLING))
    return -EIO;
  resource_flags|=HAVE_BUSY_TRIGGER;
  nrfx_gpiote_trigger_enable(capture_gpiote(), BUSY_PIN, false);
  gpio_init_callback(&dio_callback, dio_irq, BIT(dio.pin));
  if (gpio_add_callback(dio.port, &dio_callback))
    return -EIO;
  /* Configure allocates a dedicated IN event (never the shared PORT event).
   * Capture attach checks its exact endpoint before enabling the PPI route. */
  if (gpio_pin_interrupt_configure_dt(&dio, GPIO_INT_EDGE_TO_ACTIVE))
    return -EIO;
  if (gpio_pin_interrupt_configure_dt(&dio, GPIO_INT_DISABLE))
    return -EIO;
  if (nrfx_ppi_channel_alloc(&done_channel) != NRFX_SUCCESS)
    return -ENOMEM;
  resource_flags|=HAVE_DONE_CHANNEL;
  if(nrfx_ppi_channel_disable(done_channel)!=NRFX_SUCCESS)return -EIO;
  if (nrfx_ppi_channel_assign(done_channel,
          nrfx_gpiote_in_event_address_get(capture_gpiote(), DIO_PIN),
#ifdef R2_HT1
          nrfx_timer_task_address_get(&cutoff, NRF_TIMER_TASK_STOP))
#else
          nrfx_gpiote_clr_task_address_get(capture_gpiote(), CUTOFF_PIN))
#endif
          != NRFX_SUCCESS)
    return -EIO;
  if (nrfx_ppi_channel_fork_assign(done_channel,
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
          nrfx_timer_task_address_get(&cutoff,NRF_TIMER_TASK_CAPTURE1)
#else
          0
#endif
          ) != NRFX_SUCCESS)
    return -EIO;
  resources = true;
  return 0;
}
int r2_lora_hw_start(uint32_t gen, bool receive) {
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
  atomic_clear(&prepared_budget);
#endif
  stage(R2_LORA_STAGE_START);
  atomic_val_t serial = atomic_get(&stop_serial);
  if (!gen)
    return -EINVAL;
  if (atomic_get(&fault))
    return atomic_get(&fault);
  if (atomic_get(&running) || atomic_get(&dma_inflight) || capture_owned)
    return -EBUSY;
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
  passive_phy=0; /* Explicit retune is required after every new owner. */
#ifdef R2_LORA_HW_CONFIG_LOST
  hf_sync=0;
#endif
#endif
  struct r2_capture current;
  if (!r2_capture_now(&current))
    return -EAGAIN;
  int rc = init_resources();
  if (rc)
    return fail(rc);
  nrfx_gpiote_trigger_enable(capture_gpiote(),BUSY_PIN,false);
  rc = r2_capture_lora_attach(&dio);
  if (rc) {
    /* An allocation/cleanup error may retain a partial capture/group owner.
     * The ordinary stop path must retry actual release before acknowledging
     * common-timer closure. EAGAIN allocates nothing and remains deferrable. */
    if(rc==-EAGAIN)return rc;
    capture_owned=true;return fail(rc);
  }
  capture_owned = true;
  active_epoch = current.epoch;
  receive_mode = receive;
  generation = gen;
  atomic_clear(&latched);
  atomic_clear(&launch_aborted);
  /* Only this protected fence may release reset. stop_begin can preempt any
   * later sleep/SPI; subsequent commands cannot undo its asserted reset. */
  unsigned key = irq_lock();
  if (serial == atomic_get(&stop_serial)) {
    atomic_set(&running, 1);
    atomic_set(&phase, 1);
#ifdef R2_HT1
    nrfx_gpiote_set_task_trigger(capture_gpiote(), CUTOFF_PIN);
    rc = reset_asserted() ? -EIO : 0;
#else
    rc = gpio_pin_set_dt(&power, 1);
    if (!rc)
      rc = gpio_pin_set_dt(&reset, 0);
#endif
  } else
    rc = -ECANCELED;
  irq_unlock(key);
  if (rc)
    return rc == -ECANCELED ? rc : fail(rc);
  k_sleep(K_MSEC(10));
  const uint8_t standby[] = {0}, tcxo[] = {TCXO_VOLTAGE, 0, 1, 64}, cal[] = {0x7f},
                image[] = {0xe1, 0xe9};
  const uint8_t regulator[] = {1}, type[] = {1}, switching[] = {1},
                bases[] = {0, 0};
  const uint8_t pa[] = {4, 7, 0, 1}, drive[] = {TX_CHIP_DBM, 2},
                freq[] = {0x39, 0x30, 0, 0};
  const uint8_t mod[] = {10, 6, 2, 0}, fallback[] = {0x20};
#define CMD(op, a)                                                             \
  do {                                                                         \
    rc = command(op, a, sizeof(a));                                            \
    if (rc)                                                                    \
      return rc == -ECANCELED ? rc : fail(rc);                                 \
  } while (0)
  CMD(0x80, standby);
  CMD(0x97, tcxo);
  CMD(0x89, cal);
  CMD(0x98, image);
  CMD(0x96, regulator);
  CMD(0x8a, type);
  CMD(0x9d, switching);
  CMD(0x8f, bases);
  CMD(0x95, pa);
  CMD(0x8e, drive);
  CMD(0x86, freq);
  CMD(0x8b, mod);
  CMD(0x93, fallback);
#undef CMD
  uint8_t v;
  if (!(rc = reg_write(0x08e7, 0x38)) && !(rc = reg_read(0x08d8, &v)))
    rc = reg_write(0x08d8, v | 0x1e);
  /* SX1262 Table 9-3. Check readback before enabling the RF path. */
  uint8_t gain = RX_GAIN_BOOSTED;
#ifdef R2_T096_TIMING_TRIAL
  if (r2_lora_sr_power_save_gain()) gain = 0x94u;
#endif
  if (!rc)
    rc = reg_write(RX_GAIN_REG, gain);
  if (!rc)
    rc = reg_read(RX_GAIN_REG, &v);
  if (!rc && v != gain)
    rc = -EIO;
  if (!rc && !(rc = reg_read(0x0889, &v)))
    rc = reg_write(0x0889, v & ~4u);
  if (!rc && !(rc = reg_read(0x0736, &v)))
    rc = reg_write(0x0736, v | 4u);
  if (!rc)
    rc = reg_write(0x0740, 0x14);
  if (!rc)
    rc = reg_write(0x0741, 0x24);
  if (!rc)
    rc = reg_read(0x0740, &v);
  if (!rc && v != 0x14)
    rc = -EIO;
  if (!rc)
    rc = reg_read(0x0741, &v);
  if (!rc && v != 0x24)
    rc = -EIO;
  if (rc)
    return rc == -ECANCELED ? rc : fail(rc);
  return receive ? r2_lora_hw_rx_rearm() : 0;
}
static int arm_edge(uint32_t gen, uint8_t new_phase) {
  int rc = gpio_pin_interrupt_configure_dt(&dio, GPIO_INT_DISABLE);
  if (rc)
    return rc;
  /* No inherited high IRQ may be mistaken for a new completed packet, or
   * silently prevent the next rising edge. ClearIrqStatus must really drop
   * DIO1 before binding this operation's generation. */
  rc = gpio_pin_get_dt(&dio);
  if (rc)
    return rc < 0 ? rc : -EIO;
  unsigned key = irq_lock();
  if (!atomic_get(&running))
    rc = -ECANCELED;
  else {
    generation = gen;
    atomic_clear(&latched);
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
    atomic_clear(&rx_done_armed);
#endif
    if (new_phase == 4)
      wd.command_committed = 0;
    atomic_set(&phase, new_phase);
  }
  irq_unlock(key);
  if (!rc)
    rc = gpio_pin_interrupt_configure_dt(&dio, GPIO_INT_EDGE_TO_ACTIVE);
  if (!rc)
    rc = new_phase==4 ? (nrfx_ppi_channel_enable(done_channel)==NRFX_SUCCESS?0:-EIO) :
        (nrfx_ppi_channel_disable(done_channel)==NRFX_SUCCESS?0:-EIO);
  if (!rc && new_phase==2)
    rc = r2_capture_lora_arm(false);
  return rc;
}
int r2_lora_hw_rx_rearm(void) {
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
  atomic_clear(&prepared_budget);
#endif
  stage(R2_LORA_STAGE_REARM);
  if (atomic_get(&phase) != 1)
    return -EBUSY;
  if (!capture_live())
    return fail(-ESTALE);
  receive_mode = true;
  const uint8_t standby[] = {0}, single[] = {0, 0, 0};
  int rc = command(0x80, standby, sizeof(standby));
  if (!rc)
    rc = packet_params(R2_LORA_HW_BYTES);
  if (!rc)
    rc = mask_irq(false);
  if (!rc)
    rc = clear_irq();
  if (!rc)
    rc = arm_edge(generation, 2);
  if (!rc)
    rc = enable_fem(false, 0, 0, NULL);
  if (!rc)
    rc = command(0x82, single, sizeof(single));
  return rc && rc != -ECANCELED ? fail(rc) : rc;
}
int r2_lora_hw_idle(void) {
  if (!atomic_get(&running)) return -ECANCELED;
  if (atomic_get(&fault)) return atomic_get(&fault);
  if (atomic_get(&dma_inflight) || atomic_get(&latched)) return -EAGAIN;
  int rc=0;
  uint8_t state=atomic_get(&phase);
  /* Single RX already returned to STDBY_RC on RxDone. Still isolate
   * DIO and remove the external receive gain before parking. */
  if (state==1) { receive_mode=false; goto isolate; }
  if (state!=2) return -EAGAIN;
  const uint8_t standby[]={0};
  rc=command(0x80,standby,sizeof standby);
  if (rc) return rc==-ECANCELED?rc:fail(rc);
  /* A packet completing during standby still owns its original edge/FIFO. */
  unsigned key=irq_lock();
  int level=gpio_pin_get_dt(&dio);
  if (!atomic_get(&running)) rc=-ECANCELED;
  else if (level<0) rc=level;
  else if (atomic_get(&latched) || level>0) rc=-EAGAIN;
  else { atomic_set(&phase,1);receive_mode=false; }
  irq_unlock(key);
isolate:
  if (!rc) rc=gpio_pin_interrupt_configure_dt(&dio,GPIO_INT_DISABLE);
#ifndef R2_HT1
  if (!rc) { nrfx_gpiote_clr_task_trigger(capture_gpiote(),CUTOFF_PIN);rc=gpio_pin_set_dt(&ctx,0); }
#endif
  return rc && rc!=-EAGAIN && rc!=-ECANCELED?fail(rc):rc;
}
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
int r2_lora_hw_passive_configure(enum r2_lora_passive_phy phy,unsigned channel){
  atomic_clear(&prepared_budget);
#ifdef R2_LORA_FIXED500_EXPERIMENT
  if((phy!=R2_LORA_DTS&&phy!=R2_LORA_FHSS)||channel>=64)return -EINVAL;
#else
  if((phy!=R2_LORA_DTS&&phy!=R2_LORA_FHSS
#ifdef R2_LORA_BW_EXPERIMENT
      &&phy!=R2_LORA_FHSS_BW500&&phy!=R2_LORA_FHSS_BW62_5&&phy!=R2_LORA_FHSS_BW125&&phy!=R2_LORA_FHSS_BW250
#endif
      )||channel>=64||(phy==R2_LORA_DTS&&channel))return -EINVAL;
#endif
  if(!atomic_get(&running)||atomic_get(&fault))return -ECANCELED;
  if(atomic_get(&phase)!=1||atomic_get(&dma_inflight)||atomic_get(&latched))return -EBUSY;
#ifdef R2_LORA_FIXED500_EXPERIMENT
  /* One profile snapshot per tune. Only the fixed PHY can reuse both
   * frequency and modulation across packet types. */
  bool lr=LP_LR62,hop=lr&&phy==R2_LORA_FHSS;
  if(passive_phy&&!lr){passive_phy=(uint8_t)phy;return 0;}
#endif
  /* SX1262 SetRfFrequency units=32MHz/2^25; round nearest. The regional
   * 64-channel raster is902.4MHz+400kHz*i; rendezvous is915MHz. */
  uint64_t hz=
#ifdef R2_LORA_FIXED500_EXPERIMENT
    hop?UINT64_C(902400000)+400000*channel:UINT64_C(922400000);
#else
    phy==R2_LORA_DTS?UINT64_C(915000000):UINT64_C(902400000)+400000*channel;
#endif
  uint32_t word=(uint32_t)((hz*(UINT64_C(1)<<25)+16000000)/32000000);
  uint8_t frequency[]={(uint8_t)(word>>24),(uint8_t)(word>>16),(uint8_t)(word>>8),(uint8_t)word};
  const uint8_t mod[]={
#ifdef R2_LORA_FIXED500_EXPERIMENT
#ifdef R2_LORA_DUAL_PROFILE
    lr&&phy==R2_LORA_DTS?11:LP_SF,
    hop?3:6,
    hop?1:LP_CR,0};
#else
    FIXTURE_MODULATION};
#endif
#else
    phy==R2_LORA_DTS?12:7,
#ifdef R2_LORA_BW_EXPERIMENT
    phy==R2_LORA_FHSS?10:phy==R2_LORA_FHSS_BW62_5?3:phy==R2_LORA_FHSS_BW125?4:phy==R2_LORA_FHSS_BW250?5:6,
#else
    phy==R2_LORA_DTS?6:10,
#endif
    2,0};
#endif
  int rc=command(0x86,frequency,sizeof frequency);
  if(!rc)rc=command(0x8b,mod,sizeof mod);
  if(rc)return rc==-ECANCELED?rc:fail(rc);
  passive_phy=(uint8_t)phy;return 0;
}
#endif
uint32_t r2_lora_hw_budget_us(size_t n) {
  if (!n || n > R2_LORA_HW_BYTES)
    return 0;
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
#ifdef R2_LORA_FIXED500_EXPERIMENT
#ifdef R2_LORA_DUAL_PROFILE
  if(LP_LR62&&((n==112?R2_LORA_DTS:R2_LORA_FHSS)!=passive_phy))return 0;
  return lp_radio_budget(n);
#else
  return fixture_budget(n);
#endif
#endif
  if(passive_phy==R2_LORA_DTS)return n==28?454416:n==112?1142544:0;
  if(passive_phy==R2_LORA_FHSS)return n==24?231951:n==32?268814:0;
#ifdef R2_LORA_BW_EXPERIMENT
  if(passive_phy==R2_LORA_FHSS_BW500)return n==24?28496:n==32?31568:0;
  if(passive_phy==R2_LORA_FHSS_BW62_5)return n==24?157968:n==32?182544:0;
  if(passive_phy==R2_LORA_FHSS_BW125)return n==24?83984:n==32?96272:0;
  if(passive_phy==R2_LORA_FHSS_BW250)return n==24?46992:n==32?53136:0;
#endif
  return 0; /* This image cannot accidentally transmit the old wire/PHY. */
#else
  return n <= 80 ? TIMING_CUTOFF_US : DIAGNOSTIC_CUTOFF_US;
#endif
}
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
static struct r2_lora_hw_rejection rejected;
static bool no_rf_proof;
static uint32_t room_us(uint64_t n){return n>UINT32_MAX?UINT32_MAX:(uint32_t)n;}
static void reject_launch(unsigned reason,unsigned point,uint32_t gen,uint32_t required,
                          uint64_t until,uint64_t finish,bool no_rf){
 struct r2_capture at;bool valid=r2_capture_now(&at)&&at.epoch==active_epoch;
 uint64_t now=now_us();unsigned key=irq_lock();
 rejected.at_us=now;rejected.until_tick=until;rejected.finish_us=finish;
 rejected.available_us=valid&&until>at.tick?room_us((until-at.tick)/16):0;
 rejected.required_us=required;rejected.finish_room_us=finish>now?room_us(finish-now):0;
 rejected.generation=gen;rejected.reason=(uint8_t)reason;rejected.point=(uint8_t)point;rejected.no_rf=no_rf;no_rf_proof=no_rf;
 if(reason==R2_LORA_REJECT_SOURCE)count(&rejected.source_count);else count(&rejected.finish_count);
 irq_unlock(key);
}
void r2_lora_hw_rejection(struct r2_lora_hw_rejection *out){unsigned key=irq_lock();*out=rejected;irq_unlock(key);}
bool r2_lora_hw_no_rf(uint32_t gen){return no_rf_proof&&rejected.generation==gen;}
int r2_lora_hw_source_preflight(uint32_t budget,uint32_t gen,uint64_t finish,
                               uint64_t until,uint64_t epoch,uint64_t earliest){
 no_rf_proof=false;struct r2_capture at;uint64_t now=now_us();
 if(!budget||!until||!epoch||epoch!=active_epoch)return -EINVAL;
 uint64_t lead=earliest>now?earliest-now:0;
 uint64_t required=(uint64_t)budget+R2_LORA_HW_LAUNCH_MARGIN_US+lead;
 if(!r2_capture_now(&at)||at.epoch!=epoch||at.tick>=until||required>(until-at.tick)/16){
  reject_launch(R2_LORA_REJECT_SOURCE,1,gen,room_us(required),until,finish,true);return -EAGAIN;}
 return 0;
}
#endif
static int tx_state_result(int otherwise,atomic_val_t serial){
  /* Preserve actual faults and classify stopped/replaced incarnations as
   * cancellation. Healthy token/phase errors stay diagnostic. EINTR already
   * denotes an inhibited recoverable launch; retain it unless superseded. */
  unsigned key=irq_lock();int rc=atomic_get(&fault);
  if(!rc&&(atomic_get(&stop_serial)!=serial||(!atomic_get(&running)&&otherwise!=-EINTR)))rc=-ECANCELED;
  irq_unlock(key);return rc?rc:otherwise;
}
/* Capture failure is rare. Linearize its terminal decision with stop/fault
 * classification; fail() only captures state and inhibits pins, never SPI or
 * waiting. Healthy packet paths gain no wider interrupt mask. */
static int tx_capture_failure(atomic_val_t serial){
  unsigned key=irq_lock();int rc=atomic_get(&fault);
  if(!rc)rc=(!atomic_get(&running)||atomic_get(&stop_serial)!=serial)?-ECANCELED:fail(-ESTALE);
  irq_unlock(key);return rc;
}
#ifdef R2_LORA_HW_CONFIG_LOST
uint32_t r2_lora_hw_hf_status(void){
  return hf_sync | (nrf_gpio_pin_out_read(NRF_GPIO_PIN_MAP(0,30))<<17) |
    (nrf_gpio_pin_out_read(NRF_GPIO_PIN_MAP(1,9))<<18) |
    (nrf_gpio_pin_out_read(CUTOFF_PIN)<<19);
}
/* TxDone alone cannot detect a detuned radio. Inspect the sync word and
 * front-end power latch and renew the cached PHY before each HF META.
 * All SPI runs in standby, before loading the FIFO or arming the FEM. */
static int hf_refresh(void){
  uint8_t hi,lo;
  hf_sync=0;
  int rc=reg_read(0x0740,&hi);
  if(!rc)rc=reg_read(0x0741,&lo);
  if(rc)return rc;
  hf_sync=(1u<<16)|((uint32_t)hi<<8)|lo;
  if(hi!=0x14||lo!=0x24||!nrf_gpio_pin_out_read(NRF_GPIO_PIN_MAP(0,30)))
    return R2_LORA_HW_CONFIG_LOST;
  const uint8_t switching[]={1};
  rc=command(0x9d,switching,sizeof switching);
  if(rc)return rc;
  passive_phy=0;
  return r2_lora_hw_passive_configure(R2_LORA_FHSS,50);
}
#endif
static int prepare_tx(const uint8_t *bytes,size_t n,uint32_t gen) {
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
  atomic_clear(&prepared_budget);
#endif
  uint32_t budget = r2_lora_hw_budget_us(n);
  if (!bytes || !budget || !gen)
    return -EINVAL;
  atomic_val_t serial=atomic_get(&stop_serial);int state_rc=tx_state_result(0,serial);
  if(state_rc)return state_rc;
  if (atomic_get(&phase) != 1 || atomic_get(&dma_inflight))
    return tx_state_result(-EBUSY,serial);
  if (!capture_live())return tx_capture_failure(serial);
  /* SX1262 SetStandby XOSC starts DIO3 TCXO settling during preparation,
   * outside the command grid. Keep RC fallback and RF cutoff unchanged. */
#if defined(R2_T096_TIMING_TRIAL) && defined(__ZEPHYR__)
  const uint8_t standby[] = {r2_lora_sr_prepare_pair()?1:0};
#else
  const uint8_t standby[] = {0};
#endif
  int rc = command(0x80, standby, sizeof(standby));
#ifdef R2_LORA_HW_CONFIG_LOST
  if(!rc&&n==112&&LP_HF){
    rc=hf_refresh();
    if(rc==R2_LORA_HW_CONFIG_LOST)return tx_state_result(rc,serial);
  }
#endif
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
  /* Semtech TxModulation workaround: BW500 clears bit2; every other LoRa
   * bandwidth sets it. Select for every packet after an idle-only retune. */
  uint8_t modulation;
  if(!rc)rc=reg_read(0x0889,&modulation);
  if(!rc){
#ifdef R2_LORA_FIXED500_EXPERIMENT
    if(LP_LR62&&passive_phy==R2_LORA_FHSS)modulation|=4u;
    else modulation&=(uint8_t)~4u;
#elif defined(R2_LORA_BW_EXPERIMENT)
    if(passive_phy!=R2_LORA_DTS&&passive_phy!=R2_LORA_FHSS_BW500)modulation|=4u;
#else
    if(passive_phy==R2_LORA_FHSS)modulation|=4u;
#endif
#ifndef R2_LORA_FIXED500_EXPERIMENT
    else modulation&=(uint8_t)~4u;
#endif
    rc=reg_write(0x0889,modulation);
  }
#endif
  if (!rc)
    rc = packet_params((uint8_t)n);
  if (!rc)
    rc = mask_irq(true);
  if (!rc)
    rc = clear_irq();
  if (!rc) {
    if (atomic_get(&fault) || atomic_get(&dma_inflight))
      return -EBUSY;
    dma_tx[0] = 0x0e;
    dma_tx[1] = 0;
    memcpy(dma_tx + 2, bytes, n);
    rc = transfer(n + 2);
  }
  if(rc==-EAGAIN)rc=-EIO;
  return rc && rc!=-ECANCELED ? fail(rc) : rc;
}
static int launch_tx(uint32_t gen,uint32_t budget,uint64_t latest_finish,atomic_val_t serial) {
  if(!gen||!budget)return -EINVAL;
  int state_rc=tx_state_result(0,serial);if(state_rc)return state_rc;
  if(atomic_get(&phase)!=1||atomic_get(&dma_inflight))return tx_state_result(-EBUSY,serial);
  if(!capture_live())return tx_capture_failure(serial);
  int rc=arm_edge(gen,4);rc=tx_state_result(rc,serial);
  if (!rc) {
    /* SetTx SPI submission starts the finite precommit budget. RF stays
     * inhibited until the completed bytes commit inside the original slot.
     * BUSY30ms/DMA10ms/owner-stall guards remain independently unchanged. */
    wd.launch_budget = budget;
    wd.launch_finish = latest_finish;
    wd.command_committed = 0;
    uint64_t before = now_us();
    if (latest_finish && (before >= latest_finish ||
        (uint64_t)budget + R2_LORA_HW_LAUNCH_MARGIN_US > latest_finish - before)) {
      #if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
      reject_launch(R2_LORA_REJECT_FINISH,3,gen,budget+R2_LORA_HW_LAUNCH_MARGIN_US,source_until_tick,latest_finish,true);
#endif
      atomic_cas(&phase, 4, 1);
      return -EAGAIN;
    }
  }
  /* SX1262 RTC ticks=15.625us. Timing340ms; diagnostics420ms, within
   * their independent360/450ms hardware FEM cutoffs respectively. */
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
  /* Semtech single-packet TX: zero disables the chip's separate RTC timer.
   * The unchanged MCU compare/PPI FEM cutoff and reset remain the finite
   * bound. Do not race that bound with a shorter, independent RTC timeout. */
  const uint8_t timeout[]={0,0,0};
  const uint32_t launch_margin=2000;
#else
  bool timing=budget==TIMING_CUTOFF_US;
  uint32_t modem_us=timing?340000u:420000u;
  const uint8_t timeout[] = {0, timing ? 0x55 : 0x69, 0};
  const uint32_t launch_margin=budget-modem_us;
#endif
  if (!rc)
    rc = command(0x83, timeout, sizeof(timeout));
  /* Linearize software retirement against the cutoff IRQ. No SPI, waits or
   * peripheral calls inside this short fence. Before it, an aborted attempt
   * returns EINTR; after phase3 commits, a missing DONE is a real TX timeout. */
  unsigned key = irq_lock();
  /* The command-commit upper bound comes from GPIO NSS release, not worker
   * wakeup. A timely command remains timely after BLE preempts this thread.
   * Missing/late commit evidence still aborts; no timer is rearmed here. */
  if(!rc&&!atomic_get(&fault)&&atomic_get(&running)&&
     atomic_get(&phase)==4&&!atomic_get(&latched)&&
     (!wd.command_committed ||
      (uint32_t)(wd.command_commit_us-wd.launch_us)>launch_margin)){
    wd.stage=(R2_LORA_STAGE_LATE_LAUNCH<<8)|0x83u;
    wd.stage_at=wd.launch_ms;
    atomic_set(&launch_aborted,3);count(&counters.launch_aborts);
    note_fault(-EINTR,false);inhibit();
  }
  if((!rc||rc==-ECANCELED)&&atomic_get(&fault))rc=atomic_get(&fault);
  bool aborted = atomic_get(&launch_aborted) && !atomic_get(&fault) &&
                 (!rc || rc == -ECANCELED);
  if (!rc && !aborted)
    atomic_cas(&phase, 4, 3);
  irq_unlock(key);
  if (aborted)
    return -EINTR; /* Reset asserted; mandatory closure, never immediate retry. */
  /* Reserve EAGAIN for a healthy scheduling deferral. A peripheral error
   * with that errno must still enter the fault/closure path. */
  if (rc == -EAGAIN)
    rc = -EIO;
  return rc && rc != -ECANCELED ? fail(rc) : rc;
}
static int tx_before(const uint8_t *bytes,size_t n,uint32_t gen,uint64_t finish){
  atomic_val_t serial=atomic_get(&stop_serial);int rc=prepare_tx(bytes,n,gen);
  return rc?rc:launch_tx(gen,r2_lora_hw_budget_us(n),finish,serial);
}
int r2_lora_hw_tx_before(const uint8_t *bytes,size_t n,uint32_t gen,uint64_t finish){
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
  (void)bytes;(void)n;(void)gen;(void)finish;return -ENOTSUP;
#else
  return tx_before(bytes,n,gen,finish);
#endif
}
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
int r2_lora_hw_prepare(const uint8_t *bytes,size_t n,uint32_t gen){
  no_rf_proof=false;
  atomic_clear(&prepared_budget);
  uint32_t serial=(uint32_t)atomic_get(&stop_serial);
  int rc=prepare_tx(bytes,n,gen);
  rc=tx_state_result(rc,(atomic_val_t)serial);
  unsigned key=irq_lock();
  if(!rc&&(!atomic_get(&running)||atomic_get(&phase)!=1||
     (uint32_t)atomic_get(&stop_serial)!=serial))rc=-ECANCELED;
  if(atomic_get(&fault))rc=atomic_get(&fault);
  if(!rc){prepared_generation=gen;atomic_set(&prepared_budget,r2_lora_hw_budget_us(n));}
  irq_unlock(key);
  return rc;
}
int r2_lora_hw_launch_before_source(uint32_t gen,uint64_t finish,uint64_t until,uint64_t epoch){
  no_rf_proof=false;
  unsigned key=irq_lock();atomic_val_t serial=atomic_get(&stop_serial);
  uint32_t budget=(uint32_t)atomic_get(&prepared_budget);
  bool matching=budget&&gen==prepared_generation;
  atomic_clear(&prepared_budget);irq_unlock(key);
  int rc=tx_state_result(matching?0:-ESTALE,serial);if(rc)return rc;
  rc=r2_lora_hw_source_preflight(budget,gen,finish,until,epoch,now_us());
  rc=tx_state_result(rc,serial);
  if(rc){if(rc==-EAGAIN)rejected.point=2;else no_rf_proof=false;return rc;}
  source_until_tick=until;rc=launch_tx(gen,budget,finish,serial);
  rc=tx_state_result(rc,serial);if(rc!=-EAGAIN)no_rf_proof=false;
  return rc;
}
int r2_lora_hw_tx_before_source(const uint8_t *bytes,size_t n,uint32_t gen,uint64_t finish,
                              uint64_t until,uint64_t epoch){
  int rc=r2_lora_hw_source_preflight(r2_lora_hw_budget_us(n),gen,finish,until,epoch,now_us());
  if(rc){if(rc==-EAGAIN)rejected.point=2;return rc;}
  source_until_tick=until;return tx_before(bytes,n,gen,finish);
}
#endif
int r2_lora_hw_tx(const uint8_t *bytes, size_t n, uint32_t gen) {
  return r2_lora_hw_tx_before(bytes, n, gen, 0);
}
static bool physical_edge(struct r2_lora_hw_edge *out,bool receive) {
  if (!out) return false;
  *out = (struct r2_lora_hw_edge){0};
  unsigned key = irq_lock();
  unsigned state = (unsigned)atomic_get(&phase);
  bool valid = atomic_get(&running) && !atomic_get(&fault) &&
      capture_owned && (receive ? receive_mode && state==2 : !receive_mode && (state==3||state==4));
  struct r2_capture captured = {0};
  uint32_t captured_generation = generation;
  if (valid && atomic_get(&latched)) {
    captured = edge;
    captured_generation = edge_generation;
  } else if (valid) {
    /* PPI has already frozen the physical edge even if its GPIO callback is
     * pending behind this publisher. Do not latch/classify it here. */
    valid = (receive ? gpio_pin_get_dt(&dio) > 0 : wd.command_committed) &&
        r2_capture_lora(&captured);
  }
  valid = valid && captured.tick && captured.epoch == active_epoch;
#ifdef R2_HT1
  valid = valid && !reset_asserted();
#endif
  if (valid) *out = (struct r2_lora_hw_edge){captured.tick,
      captured.epoch, captured_generation};
  irq_unlock(key);
  return valid;
}
bool r2_lora_hw_tx_edge(struct r2_lora_hw_edge *out){return physical_edge(out,false);}
bool r2_lora_hw_rx_edge(struct r2_lora_hw_edge *out){return physical_edge(out,true);}
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
/* Rearm while DIO1 is still high, then clear only HeaderValid. If RxDone
 * races this command, DIO1 can stay high and the second edge is absent. */
static int observe_rx_done(void) {
  if (!edge.tick || r2_capture_lora_arm(false))
    return 0;
  atomic_set(&rx_done_armed, 1);
  const uint8_t header_irq[] = {0, SX1262_IRQ_HEADER_VALID};
  return command(0x02, header_irq, sizeof(header_irq));
}
#endif
int r2_lora_hw_take(struct r2_lora_hw_event *out) {
  if (atomic_get(&fault))
    return atomic_get(&fault);
  if (!atomic_get(&running))
    return -ECANCELED;
#ifdef R2_HT1
  if (reset_asserted()) return fail(-ETIMEDOUT);
#endif
  if (!atomic_get(&latched))
    return atomic_get(&cutoff_expired) ? fail(-ETIMEDOUT) : 0;
  if (!out)
    return -EINVAL;
  const uint8_t dummy[] = {0, 0, 0};
  /* A failed transport must not inherit the preceding IRQ response. Bit22
   * proves this response completed; bit23 identifies chip-status rejection. */
  wd.irq_status=0;
  int rc = command(0x12, dummy, sizeof(dummy));
  uint16_t flags = ((uint16_t)dma_rx[2] << 8) | dma_rx[3];
  if(!rc)wd.irq_status=flags|((uint32_t)dma_rx[1]<<24)|(1u<<22);
  if(!rc&&!status_ok(dma_rx[1]))wd.irq_status|=1u<<23;
  if (!rc && !status_ok(dma_rx[1]))
    rc = -EIO;
  uint8_t state = (uint8_t)atomic_get(&phase);
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
  bool observing_done = atomic_get(&rx_done_armed) != 0;
#else
  const bool observing_done = false;
#endif
  if (!rc) {
    *out = (struct r2_lora_hw_event){.tick = edge.tick,
                                     .capture_epoch = edge.epoch,
                                     .local_us = edge_us,
                                     .generation = edge_generation};
    if (state == 3 && flags == 1) {
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
      out->end_since_enable_us=nrfx_timer_capture_get(&cutoff,NRF_TIMER_CC_CHANNEL1);
      if(!out->end_since_enable_us||out->end_since_enable_us>wd.launch_budget)return fail(-ESTALE);
      uint64_t observed=now_us();uint32_t since=(uint32_t)((uint32_t)observed-wd.launch_us);
#ifdef R2_LORA_FIXED500_EXPERIMENT
      if(since>R2_LORA_FIXED500_TX_OBSERVE_US||since<out->end_since_enable_us||observed<since||
         (uint32_t)((observed-since)/1000)!=wd.launch_ms)return fail(-ESTALE);
#else
      if(since>2000000u||since<out->end_since_enable_us||observed<since)return fail(-ESTALE);
#endif
      out->end_local_us=observed-since+out->end_since_enable_us;
#endif
      out->kind = R2_LORA_HW_TX_DONE;
      count(&counters.tx_done);
    } else if (state == 2 && (flags == SX1262_IRQ_HEADER_VALID || (observing_done && !flags))) {
      /* HeaderValid stays provisional until this receive operation proves
       * CRC/RxDone. A false header has the original bounded wait. */
      struct r2_capture current;
      if (edge.tick && r2_capture_now(&current) && current.epoch==edge.epoch &&
          current.tick>=edge.tick &&
          current.tick-edge.tick <= (uint64_t)
#ifdef R2_LORA_FIXED500_EXPERIMENT
          800000u
#else
          DIAGNOSTIC_CUTOFF_US
#endif
          *R2_CAPTURE_HZ/1000000u) {
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
        rc = observing_done ? 0 : observe_rx_done();
#endif
        if (!rc) return 0;
      } else {
        const uint8_t standby[]={0};
        rc=command(0x80,standby,sizeof standby);
        if(!rc){count(&counters.crc_bad);rc=-EBADMSG;}
      }
    } else if (state == 2 && (
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
#ifdef R2_LORA_FIXED500_EXPERIMENT
                (flags==(SX1262_IRQ_HEADER_VALID|SX1262_IRQ_RX_DONE) ||
                 (observing_done && flags==SX1262_IRQ_RX_DONE))
#else
                (passive_phy==R2_LORA_DTS?flags==2:flags==0x12)
#endif
#else
                flags==0x12
#endif
                )) {
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
      struct r2_capture done;
      if (observing_done && r2_capture_lora(&done) && done.epoch == edge.epoch &&
          done.tick > edge.tick && done.tick - edge.tick < R2_CAPTURE_HZ)
        out->rx_done_after_header_ticks = (uint32_t)(done.tick - edge.tick);
#endif
      rc = command(0x13, dummy, sizeof(dummy));
      if (!rc && !status_ok(dma_rx[1]))
        rc = -EIO;
      uint8_t n = dma_rx[2], offset = dma_rx[3];
      if (!rc && (!n || n > R2_LORA_HW_BYTES))
        rc = -EMSGSIZE;
      if (!rc && n > 256u - offset)
        rc = -EMSGSIZE;
      if (!rc) {
        memset(dma_tx, 0, n + 3);
        dma_tx[0] = 0x1e;
        dma_tx[1] = offset;
        rc = transfer(n + 3);
        if (!rc && !status_ok(dma_rx[2]))
          rc = -EIO;
        if (!rc) {
          out->length = n;
          memcpy(out->frame, dma_rx + 3, n);
          out->kind = R2_LORA_HW_RX_DONE;
          count(&counters.rx_done);
          /* The frozen CRC-valid packet owns these measurements until rearm.
           * Semtech GetPacketStatus: RSSI half-dBm, signed SNR quarter-dB. */
          const uint8_t status_dummy[] = {0, 0, 0, 0};
          rc = command(0x14, status_dummy, sizeof(status_dummy));
          if (!rc && !status_ok(dma_rx[1])) rc = -EIO;
          if (!rc) {
            out->rssi_half_dbm = -(int16_t)dma_rx[2];
            out->snr_quarter_db = (int8_t)dma_rx[3];
            out->packet_status_valid = true;
          }
        }
      }
    } else if (state == 2 && ((flags & 0x260) || (flags & 2))) {
      count(&counters.crc_bad);
      rc = -EBADMSG;
    } else
      rc = -EIO;
  }
  /* Copy packet and physical event BEFORE IRQ clear or FIFO reuse/rearm.
   * Bad RF packets are counted/dropped locally; transport errors are latched.
   */
  if (!rc || rc == -EBADMSG || rc == -EMSGSIZE) {
    int dropped = rc;
    rc = clear_irq();
    if (!rc) {
      atomic_clear(&latched);
      atomic_clear(&cutoff_expired);
      atomic_set(&phase, 1);
    }
    if (!rc) {
      if (dropped) {
        rc = r2_lora_hw_rx_rearm();
        return rc ? rc : 0;
      }
      return 1;
    }
  }
  return rc == -ECANCELED ? rc : fail(rc);
}
void r2_lora_hw_stop_begin(uint64_t original_deadline_us) {
  (void)original_deadline_us;
  unsigned key = irq_lock();
  if(atomic_get(&running))stage(R2_LORA_STAGE_STOP);
  atomic_inc(&stop_serial);
  inhibit();
  irq_unlock(key);
}
void r2_lora_hw_stop_poll(struct r2_lora_hw_ack *out) {
  if (!out)
    return;
  bool retired = !atomic_get(&dma_inflight), released = !capture_owned;
  if (!atomic_get(&running) && retired && capture_owned) {
    int rc = gpio_pin_interrupt_configure_dt(&dio, GPIO_INT_DISABLE);
    if (!rc)
      rc = r2_capture_lora_detach();
    if (rc) {
      note_fault(rc,true);
      atomic_cas(&fault, 0, rc);
    } else {
      capture_owned = false;
      released = true;
    }
  }
  /* Pin output registers establish asserted reset and FEM disable. They do
   * not prove RF power or standby. Retained inert TIMER4/GPIOTE allocations
   * can be reused only after this complete closure, never after a fault. */
#ifdef R2_HT1
  bool radio_reset = reset_asserted();
  bool off = radio_reset; /* No independent FEM exists. */
#else
  bool radio_reset = !nrf_gpio_pin_out_read(16);
  bool off = !nrf_gpio_pin_out_read(CUTOFF_PIN) &&
             !nrf_gpio_pin_out_read(NRF_GPIO_PIN_MAP(1, 9)) &&
             !nrf_gpio_pin_out_read(NRF_GPIO_PIN_MAP(0, 30));
#endif
  *out = (struct r2_lora_hw_ack){.dma_retired = retired,
                                 .radio_quiescent = radio_reset,
                                 .fem_off = off,
                                 .capture_released = released,
                                 .fault = atomic_get(&fault) != 0};
  wd.closure=(uint32_t)out->dma_retired|((uint32_t)out->radio_quiescent<<1)|
    ((uint32_t)out->fem_off<<2)|((uint32_t)out->capture_released<<3)|((uint32_t)out->fault<<4);
}
void r2_lora_hw_watchdog_trip(int error) {
  unsigned key=irq_lock();
  /* A stalled start may be between capture/resource acquisition and its
   * reset-release fence. Cancel that original incarnation before inhibiting;
   * a returning worker must never release reset after the observer's fault. */
  atomic_inc(&stop_serial);
  (void)fail(error);
  irq_unlock(key);
}
void r2_lora_hw_diag(struct r2_lora_hw_diag *out) {
  if (!out)
    return;
  unsigned key = irq_lock();
  *out = counters;
  out->error = atomic_get(&fault);
  out->generation = generation;
  out->capture_epoch = (uint32_t)edge.epoch;
  out->phase = (uint8_t)atomic_get(&phase);
  irq_unlock(key);
}

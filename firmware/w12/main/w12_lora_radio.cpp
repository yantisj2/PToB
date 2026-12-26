// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Jonathan Yantis.
// LR2021 RX-only owner for W12. No SetTx opcode, BLE map update or
// listener transmission. Actual MCPWM DIO1 capture, never an ISR arrival time.
#include "stack_frame.hpp"
#include "native_lora.hpp"
#include "w12_lora.hpp"
#include "lora_core.h"
#ifdef R2_LORA_DUAL_PROFILE
#include "lora_discovery.h"
static bool profile_pinned;
static unsigned next_profile;
static bool retry_fixed;
static bool prefer_selected;
#endif
#include "lora_owner_gate.hpp"
#include "w12_fine_clock.hpp"
#include "w12_lora_board.hpp"
#ifndef PTOB_HV4
#include <modules/LR2021/LR2021.h>
#ifdef R2_LORA_LR62
#include <modules/LR2021/LR2021_registers.h>
#endif
#endif
#include "w12_lora_config.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>
#include <initializer_list>
#include <cstring>
#include <cerrno>
#include <cinttypes>
namespace {
constexpr auto Nss=GPIO_NUM_8,Reset=GPIO_NUM_12,Busy=GPIO_NUM_13,Irq=gpio_num_t(w12::lora_board::IrqGpio);
portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
v12::LoRaOwnerGate owner;v12::LoRaStatus basic,owned;w12_lora_view published,hardware;
w12::LoRaPolicy policy;
spi_device_handle_t spi=nullptr;spi_transaction_t transaction{};
DMA_ATTR uint8_t tx[512]{},rx[512]{};
TaskHandle_t task=nullptr;
uint64_t ble_at=0,stop_at=0,worker_published_us=0;
uint64_t rc9_client_until=0,rc9_source_until=0;
uint64_t rc9_hold_observed_until=0;
uint32_t cancel_serial=0,active_serial=0,core_generation=0,request_serial=0,published_serial=0;
uint64_t raw_capture=0;uint32_t raw_generation=0,raw_serial=0;
uint64_t capture_epoch=0,origin80=0,header_capture=0,header_until=0;
uint32_t header_generation=0,header_serial=0;bool header_pending=false;
bool ble_lock_observed=false;
uint8_t requested_mode=0;bool mode_pending=false,cycle_pending=false,ble_locked=false,allowed=false;
bool resources=false,capture_active=false,inflight=false,latched=false,failed=false,off_intent=false;
bool edge_enabled=false,emergency=false;
uint32_t capture_drops=0,capture_invalid=0;
uint64_t now(){return uint64_t(esp_timer_get_time());}
void inc(uint32_t& v){if(v<UINT32_MAX)++v;}
bool local(uint64_t& tick){return w12_fine_lora_current(&tick)&&tick;}
bool cancelled(){portENTER_CRITICAL(&mux);const bool result=cancel_serial!=active_serial||!allowed;portEXIT_CRITICAL(&mux);return result;}
#ifdef PTOB_HV4
static_assert(HV4_FEM==42||HV4_FEM==43);
constexpr auto FemMode=gpio_num_t(HV4_FEM==42?46:5);
constexpr auto FemEnable=gpio_num_t(2),FemPower=gpio_num_t(7);
void reset_radio(){
 if(resources){
  gpio_set_level(FemEnable,0);gpio_set_level(FemPower,0);gpio_set_level(Reset,0);
 }
}
#else
void reset_radio(){if(resources){gpio_set_level(Reset,0);gpio_set_level(GPIO_NUM_3,0);gpio_set_level(GPIO_NUM_4,0);}}
#endif
// Called with mux held. Repeated OFF observations never renew its generation
// or original200ms drain; a new ON still requires worker retirement of this serial.
bool revoke_locked(uint64_t at,bool permission=true,bool barrier=false){
 const bool fence=barrier||owner.requested||(permission&&allowed);
 if(permission){allowed=false;off_intent=false;}
 mode_pending=cycle_pending=false;
 if(fence){
  if(cancel_serial==UINT32_MAX||!owner.request(false))emergency=true;
  else ++cancel_serial;
 }
 if(!stop_at&&!owner.drained())stop_at=at;
 reset_radio();return !emergency;
}
void fault(int error){reset_radio();if(!failed)hardware.error=error;failed=true;hardware.fault=true;}
#ifndef PTOB_HV4
// Dedicated DMA buffers outlive every queued transaction, including timeout.
class Hal final:public RadioLibHal {
 public:
 // ESP-IDF reads zero from an output-only pad. Keep input readback enabled
 // through both initial GPIO setup and RadioLib's later direction changes.
 Hal():RadioLibHal(GPIO_MODE_INPUT,GPIO_MODE_INPUT_OUTPUT,0,1,GPIO_INTR_POSEDGE,GPIO_INTR_NEGEDGE){}
 bool ready=true;
 void init()override{
  if(resources)return;
  gpio_config_t outputs{};outputs.pin_bit_mask=(1ULL<<Nss)|(1ULL<<Reset)|(1ULL<<3)|(1ULL<<4);outputs.mode=GPIO_MODE_INPUT_OUTPUT;
  if(gpio_set_level(Nss,1)!=ESP_OK||gpio_set_level(Reset,0)!=ESP_OK||gpio_config(&outputs)!=ESP_OK){ready=false;return;}
  gpio_config_t inputs{};inputs.pin_bit_mask=(1ULL<<Busy)|(1ULL<<Irq);inputs.mode=GPIO_MODE_INPUT;
  if(gpio_config(&inputs)!=ESP_OK){ready=false;return;}
  spi_bus_config_t bus{};bus.mosi_io_num=10;bus.miso_io_num=11;bus.sclk_io_num=9;bus.quadwp_io_num=bus.quadhd_io_num=-1;bus.max_transfer_sz=sizeof tx;
  if(spi_bus_initialize(SPI2_HOST,&bus,SPI_DMA_CH_AUTO)!=ESP_OK){ready=false;return;}
  spi_device_interface_config_t device{};device.clock_speed_hz=2000000;device.spics_io_num=-1;device.queue_size=1;
  if(spi_bus_add_device(SPI2_HOST,&device,&spi)!=ESP_OK){ready=false;return;}
  portENTER_CRITICAL(&mux);resources=true;portEXIT_CRITICAL(&mux);
 }
 void term()override{} // Retain owned descriptors; an outstanding DMA never gets freed.
 void pinMode(uint32_t p,uint32_t mode)override{
  if(p==RADIOLIB_NC)return;
  if(p!=Nss&&p!=Reset&&p!=Busy&&p!=Irq){ready=false;return;}
  if(gpio_set_direction(gpio_num_t(p),gpio_mode_t(mode))!=ESP_OK)ready=false;
 }
 void digitalWrite(uint32_t p,uint32_t level)override{
  if(p==RADIOLIB_NC)return;
  if(p==Reset){
   portENTER_CRITICAL(&mux);
   if(!level||(allowed&&cancel_serial==active_serial))if(gpio_set_level(Reset,level)!=ESP_OK)ready=false;
   portEXIT_CRITICAL(&mux);return;
  }
  if(p!=Nss||gpio_set_level(gpio_num_t(p),level)!=ESP_OK)ready=false;
 }
 uint32_t digitalRead(uint32_t p)override{
  if(p==RADIOLIB_NC||(p==Busy&&cancelled()))return 0;
  if(p!=Busy&&p!=Irq&&p!=Reset&&p!=Nss){ready=false;return 0;}
  return gpio_get_level(gpio_num_t(p));
 }
 void attachInterrupt(uint32_t,void(*)(void),uint32_t)override{}
 void detachInterrupt(uint32_t)override{}
 void delay(RadioLibTime_t ms)override{vTaskDelay(pdMS_TO_TICKS(ms));}
 void delayMicroseconds(RadioLibTime_t us)override{const auto deadline=now()+us;while(now()<deadline){};}
 RadioLibTime_t millis()override{return RadioLibTime_t(now()/1000);}
 RadioLibTime_t micros()override{return RadioLibTime_t(now());}
 long pulseIn(uint32_t,uint32_t,RadioLibTime_t)override{return 0;}
 void spiBegin()override{}void spiEnd()override{}void spiBeginTransaction()override{}void spiEndTransaction()override{}
 void spiTransfer(uint8_t* input,size_t size,uint8_t* output)override{
  if(cancelled()){if(output)std::memset(output,0,size);return;}
  if(!ready||!resources||inflight||!size||size>sizeof tx){ready=false;if(output&&size<=sizeof rx)std::memset(output,0,size);return;}
  // LR2021 uses a16bit command. Physically refuse SetTx and TX test commands.
  if(size>=2&&input&&input[0]==2&&(input[1]==0x0d||input[1]==0x0e||input[1]==0x11)){ready=false;return;}
  if(input)std::memcpy(tx,input,size);else std::memset(tx,0,size);
  std::memset(rx,0,size);transaction={};transaction.length=size*8;transaction.tx_buffer=tx;transaction.rx_buffer=rx;
  if(spi_device_queue_trans(spi,&transaction,pdMS_TO_TICKS(5))!=ESP_OK){ready=false;inc(hardware.spi_error);return;}
  inflight=true;spi_transaction_t* completed=nullptr;
  if(spi_device_get_trans_result(spi,&completed,pdMS_TO_TICKS(5))!=ESP_OK||completed!=&transaction){ready=false;inc(hardware.spi_error);return;}
  inflight=false;inc(hardware.spi_ok);if(output)std::memcpy(output,rx,size);
#ifdef R2_LORA_LR62
  // Report the completed LF path command, including after hop retunes.
  if(size==4&&((uint16_t(tx[0])<<8)|tx[1])==RADIOLIB_LR2021_CMD_SET_RX_PATH&&
     tx[2]==RADIOLIB_LR2021_RX_PATH_LF)hardware.rx_boost=tx[3];
#endif
 }
 void yield()override{vTaskDelay(pdMS_TO_TICKS(1));}
};
Hal hal;Module module(&hal,Nss,Irq,Reset,Busy);LR2021 radio(&module);
#endif
bool on_edge(uint64_t tick,uint64_t cookie){
 BaseType_t wake=pdFALSE;portENTER_CRITICAL_ISR(&mux);
 if(!capture_active||!tick||cookie!=capture_epoch)inc(capture_invalid);
 else if(latched)inc(capture_drops);
 else{raw_capture=tick;raw_generation=core_generation;raw_serial=active_serial;latched=true;}
 portEXIT_CRITICAL_ISR(&mux);if(task)vTaskNotifyGiveFromISR(task,&wake);return wake==pdTRUE;
}
int capture_start(){
 if(capture_epoch==UINT64_MAX)return -EOVERFLOW;
 edge_enabled=true; // Claim before enable, including partial failure cleanup.
 portENTER_CRITICAL(&mux);++capture_epoch;latched=false;capture_active=true;portEXIT_CRITICAL(&mux);
 if(!w12_fine_lora_start(on_edge,capture_epoch,origin80)){portENTER_CRITICAL(&mux);capture_active=false;portEXIT_CRITICAL(&mux);return -EIO;}
 return 0;
}
void capture_stop(){
 portENTER_CRITICAL(&mux);capture_active=false;portEXIT_CRITICAL(&mux);
 if(w12_fine_lora_stop())edge_enabled=false;else fault(-EIO);
 header_pending=false;
 portENTER_CRITICAL(&mux);latched=false;portEXIT_CRITICAL(&mux);
}
#ifdef PTOB_HV4
#include "sx1262.inc"
#else
int checked(int16_t rc){if(cancelled())return -ECANCELED;return rc==RADIOLIB_ERR_NONE&&hal.ready?0:(hal.ready?int(rc):-EIO);}
#ifdef R2_LORA_LR62
static unsigned lr_programmed;
static int tune_lr(unsigned target){
 const bool hop=target!=0;
 // Trim only SYNC and FOLLOW. Even a hop on channel 50 has a
 // different center from the 500 kHz discovery transmission.
 const float mhz=w12::lora_board::lr_mhz(target,PTOB_W12_LR_TRIM_HZ);
 int rc=checked(radio.setFrequency(mhz));
 if(!rc)rc=checked(radio.setBandwidth(hop?62.5f:500.f));
 if(!rc)rc=checked(radio.setSpreadingFactor(hop?8:11));
 if(!rc)rc=checked(radio.setCodingRate(hop?5:8));
 // DS.LR20xx rev 2.2 §9.7. Only narrow hops use extended frequency
 // tracking. Restore the ordinary setting on the discovery channel.
 constexpr uint32_t addr=RADIOLIB_LR2021_REG_LORA_EXT_FREQ_ERR_CTRL;
 const uint8_t tracking[]={uint8_t(addr>>16),uint8_t(addr>>8),uint8_t(addr),
                           0,3,0,0,0,uint8_t(hop),0,0};
 if(!rc)rc=checked(module.SPIwriteStream(RADIOLIB_LR2021_CMD_WRITE_REG_MEM_MASK_32,tracking,sizeof tracking));
 if(!rc){lr_programmed=target;esp_lr_tuned(target);}
 return rc;
}
#endif
int rearm(){
 hardware.stage=7;int rc=checked(radio.standby());if(rc)return rc;
#ifdef R2_LORA_LR62
 if(LP_LR62){
  // A CRC or header abort bypasses readData() and its FIFO cleanup.
  rc=checked(module.SPIwriteStream(RADIOLIB_LR2021_CMD_CLEAR_RX_FIFO,nullptr,0));
  if(rc)return rc;
  rc=tune_lr(esp_lr_target(now()));if(rc)return rc;
 }
#endif
 rc=checked(radio.clearIrqFlags(RADIOLIB_LR2021_IRQ_ALL));if(rc)return rc;
 header_pending=false;portENTER_CRITICAL(&mux);latched=false;portEXIT_CRITICAL(&mux);
 if(gpio_get_level(Irq))return -EIO;
#ifdef R2_LORA_LR62
 hardware.rx_boost=UINT8_MAX;
#endif
 return checked(radio.startReceive(RADIOLIB_LR2021_RX_TIMEOUT_INF,RADIOLIB_IRQ_RX_DEFAULT_FLAGS,RADIOLIB_IRQ_RX_DEFAULT_FLAGS));
}
W12_STACK_FRAME int start(){
 hardware.stage=1;hal.init();if(cancelled())return -ECANCELED;if(!hal.ready)return -EIO;
 portENTER_CRITICAL(&mux);const bool permit=allowed&&cancel_serial==active_serial;
 if(permit){gpio_set_level(GPIO_NUM_3,0);gpio_set_level(GPIO_NUM_4,1);}portEXIT_CRITICAL(&mux);
 if(!permit)return -ECANCELED;
 // GC1109 rail settling, with cancellation observed on every10ms interval.
 for(unsigned i=0;i<10;++i){if(cancelled())return -ECANCELED;vTaskDelay(pdMS_TO_TICKS(10));}
 module.spiConfig.timeout=30;radio.irqDioNum=w12::lora_board::IrqDio;
 // Freeze the same setting used by the codec before opening RX.
#ifdef R2_LORA_DUAL_PROFILE
 const uint8_t sf=LP_LR62?11:LP_SF;
#else
 constexpr uint8_t sf=11;
#endif
 int rc=checked(radio.begin(922.4f,500.0f,sf,sf==5?7:8,0x12,10,12,0.0f));
 // RadioLib's table convenience API discards status. Check every DIO command.
 for(const uint8_t dio:w12::lora_board::SwitchDios){
  const uint8_t function[]={dio,uint8_t(RADIOLIB_LR2021_DIO_FUNCTION_RF_SWITCH|(dio==5?RADIOLIB_LR2021_DIO_SLEEP_PULL_UP:RADIOLIB_LR2021_DIO_SLEEP_PULL_AUTO))};
  const uint8_t modes[]={dio,uint8_t(dio==w12::lora_board::RxSwitchDio?1u<<(LR2021::MODE_RX-1):0)};
  if(!rc)rc=checked(module.SPIwriteStream(RADIOLIB_LR2021_CMD_SET_DIO_FUNCTION,function,sizeof function));
  if(!rc)rc=checked(module.SPIwriteStream(RADIOLIB_LR2021_CMD_SET_DIO_RF_SWITCH_CONFIG,modes,sizeof modes));
 }
 if(!rc)rc=checked(radio.setCRC(2));
 if(!rc)rc=checked(radio.explicitHeader());
 if(!rc)rc=capture_start();
 return rc?rc:rearm();
}
W12_STACK_FRAME int receive(){
 uint64_t edge;uint32_t gen,serial;bool have;
 portENTER_CRITICAL(&mux);have=latched;edge=raw_capture;gen=raw_generation;serial=raw_serial;portEXIT_CRITICAL(&mux);
#ifdef R2_LORA_LR62
 if(!have&&!header_pending&&LP_LR62&&esp_lr_target(now())!=lr_programmed)return rearm();
#endif
 if(!have&&!header_pending)return 0;
 if(header_pending&&now()>=header_until){inc(hardware.invalid_capture);return rearm();}
 hardware.stage=5;const uint32_t flags=radio.getIrqFlags();if(!hal.ready)return -EIO;
#ifdef R2_LORA_LR62
 if(flags&RADIOLIB_LR2021_IRQ_LORA_HDR_CRC_ERROR)inc(hardware.header_crc);
#endif
 if(flags&(RADIOLIB_LR2021_IRQ_CRC_ERROR|RADIOLIB_LR2021_IRQ_LORA_HDR_CRC_ERROR)){inc(hardware.crc_bad);return rearm();}
 if(have&&header_pending){inc(hardware.invalid_capture);return rearm();}
 if((flags&RADIOLIB_LR2021_IRQ_LORA_HEADER_VALID)&&!header_pending){
  if(!have){inc(hardware.invalid_capture);return rearm();}
  header_capture=edge;header_generation=gen;header_serial=serial;header_until=now()+1000000;header_pending=true;
 }
 if(!(flags&RADIOLIB_LR2021_IRQ_RX_DONE)){
  if(!(flags&RADIOLIB_LR2021_IRQ_LORA_HEADER_VALID))return -EIO;
  // RadioLib requires the sticky valid-header flag when it reads the FIFO.
  // Keep it asserted and poll completion; only the first edge is a timestamp.
  portENTER_CRITICAL(&mux);latched=false;portEXIT_CRITICAL(&mux);return 0;
 }
 inc(hardware.rx_done);const size_t size=radio.getPacketLength();if(!hal.ready)return -EIO;
 if(size!=112&&size!=24&&size!=32){inc(hardware.malformed);return rearm();}
 if(!header_pending){inc(hardware.invalid_capture);return rearm();}
#ifdef R2_LORA_LR62
 float snr=0,packet=0,signal=0;
 const int status=checked(radio.getLoRaPacketStatus(nullptr,nullptr,nullptr,&snr,&packet,&signal));
 if(status)return status;
#endif
 uint8_t wire[128];int rc=checked(radio.readData(wire,size));
 if(rc==RADIOLIB_ERR_CRC_MISMATCH||rc==RADIOLIB_ERR_LORA_HEADER_DAMAGED){inc(hardware.crc_bad);return rearm();}
 if(rc)return rc;
 uint64_t tick=0;const uint64_t before=now();const bool readable=local(tick);const uint64_t after=now();
 bool paired=false;
 edge=header_capture;gen=header_generation;serial=header_serial;
 if(!readable||!header_pending||tick<edge||tick-edge>20000000||gen!=core_generation||serial!=active_serial||after<before)inc(hardware.invalid_capture);
 else{
  const uint64_t age=(tick-edge+19)/20,mid=before+(after-before)/2;
  if(age>mid||edge>UINT64_MAX/4)inc(hardware.invalid_capture);
  else{hardware.capture_bound_ns=50+uint32_t(std::min<uint64_t>((after-before)*1000,UINT32_MAX-50));
   paired=w12_rc8_receive(wire,size,edge*4/5,capture_epoch,mid-age,after,gen);}
 }
#ifdef R2_LORA_LR62
 if(LP_LR62&&!paired)return rearm();
 hardware.rssi_dbm=int16_t(packet < -127 && signal >= -127 ? signal : packet);
 hardware.snr_quarter_db=int16_t(snr*4);
#else
 (void)paired;
 hardware.rssi_dbm=int16_t(radio.getRSSI());hardware.snr_quarter_db=int16_t(radio.getSNR()*4);
#endif
 if(!hal.ready)return -EIO;
 return rearm();
}
#endif
void publish(){
 w12_lora_view view;w12_rc8_snapshot(&view,now());
 view.origin80=origin80;
#if defined(R2_LORA_LR62) && !defined(PTOB_HV4)
 view.header_crc=hardware.header_crc;
 view.lr_target=lr_programmed;view.rx_boost=hardware.rx_boost;
#endif
 // Worker-owned protocol state and hardware counters are merged outside the
 // short cross-core publication lock. Unknown uncertainty remains unknown.
 view.requested=false;view.active=owned.enabled;view.fault=failed;view.mode=uint8_t(policy.mode());view.transition_remaining_ms=policy.remaining_ms(now());
 view.ble_locked=ble_lock_observed;
 const auto observed_now=now();
 view.rc9_hold_remaining_ms=policy.mode()!=w12::LoRaMode::KeepOff&&observed_now<rc9_hold_observed_until?
  uint32_t((rc9_hold_observed_until-observed_now+999)/1000):0;
 view.rx_done=hardware.rx_done;view.crc_bad=hardware.crc_bad;view.malformed=hardware.malformed;view.spi_ok=hardware.spi_ok;view.spi_error=hardware.spi_error;view.invalid_capture=hardware.invalid_capture;view.capture_overflow=0;view.map_accepted=hardware.map_accepted;view.map_rejected=hardware.map_rejected;view.capture_bound_ns=hardware.capture_bound_ns;view.rssi_dbm=hardware.rssi_dbm;view.snr_quarter_db=hardware.snr_quarter_db;view.error=hardware.error;view.stage=hardware.stage;view.opcode=hardware.opcode;view.work_max_us=hardware.work_max_us;view.heartbeat_ms=uint32_t(now()/1000);view.stack_unused=uxTaskGetStackHighWaterMark(nullptr);
 view.spi_retired=!inflight;view.capture_released=!capture_active&&!edge_enabled;view.reset_asserted=resources&&gpio_get_level(Reset)==0;
 portENTER_CRITICAL(&mux);view.requested=owner.requested;view.invalid_capture+=capture_invalid;view.capture_overflow=capture_drops;view.request_generation=owner.generation;view.off_ack_generation=owner.off_ack;view.off_acknowledged=owner.drained();published=view;published_serial=active_serial;worker_published_us=observed_now;owned.failed=failed;owned.initialized=resources;owned.packets=hardware.rx_done;owned.crc_errors=hardware.crc_bad;owned.malformed=hardware.malformed;owned.status=int16_t(hardware.error);owned.radio_errors=hardware.spi_error;owned.work_max_us=hardware.work_max_us;basic=owned;portEXIT_CRITICAL(&mux);
}
void retire_capture(){
 reset_radio();owned.enabled=false;
 if(capture_active||edge_enabled)capture_stop();
 if(core_generation){(void)w12_rc8_switch(false);portENTER_CRITICAL(&mux);core_generation=0;portEXIT_CRITICAL(&mux);}
}
void finish_worker(uint32_t generation,uint64_t begin){
 portENTER_CRITICAL(&mux);
 if(!owner.requested&&!stop_at&&!owner.drained())stop_at=begin;
 const auto at=now();const bool timely=!stop_at||(at>=stop_at&&at-stop_at<200000);
 if(!timely&&!failed){failed=true;hardware.error=-ETIMEDOUT;}
#ifdef PTOB_HV4
 const bool rails_off=!resources||(!gpio_get_level(FemEnable)&&!gpio_get_level(FemPower));
 if(!owned.enabled&&!rails_off){failed=true;hardware.error=-EIO;}
#else
 constexpr bool rails_off=true;
#endif
 owner.finish(generation,rails_off&&timely&&!owned.enabled&&!capture_active&&!edge_enabled&&(!resources||gpio_get_level(Reset)==0),!inflight);
 if(owner.drained())stop_at=0;
 portEXIT_CRITICAL(&mux);
}
bool configured_receiver(){
#ifdef R2_LORA_DUAL_PROFILE
 unsigned schedule=ptob_node.lora_profile?ptob_node.lora_profile:8;
#if defined(PTOB_MR_OBSERVER) && !defined(PTOB_W12_SHADOW_SCAN)
 if(!ptob_node.lora)schedule=9;
#endif
 if(schedule<8||schedule>11)return false;
#if defined(PTOB_MR_OBSERVER) && !defined(PTOB_W12_SHADOW_SCAN)
 profile_pinned=true;
#else
 profile_pinned=false;
#endif
 next_profile=0;
 sx1262_select(profile_pinned||ptob_node.lora==3?schedule:11);
 if(ptob_node.lora==3){off_intent=true;policy.set(w12::LoRaMode::KeepOff);}
 else if(ptob_node.lora==1)policy.set(w12::LoRaMode::KeepOn);
#endif
 return PTOB_W12_LORA_ENABLED&&w12_rc8_init(PTOB_W12_FACTORY_ID,PTOB_W12_LORA_TX_FACTORY,PTOB_W12_GROUP_ID,PTOB_W12_KEY_EPOCH,PTOB_W12_GROUP_KEY);}
W12_STACK_FRAME void worker_step(bool configured){
  const auto begin=now();bool permit,locked,cycle,change,held,rc9_current;uint8_t mode;uint32_t generation,serial;bool tripped;
  portENTER_CRITICAL(&mux);permit=allowed;serial=cancel_serial;tripped=emergency;locked=ble_locked&&begin>=ble_at&&begin-ble_at<250000;cycle=cycle_pending&&permit&&request_serial==serial;change=mode_pending&&permit&&request_serial==serial;mode=requested_mode;cycle_pending=mode_pending=false;portEXIT_CRITICAL(&mux);
  portENTER_CRITICAL(&mux);rc9_hold_observed_until=permit?rc9_client_until:0;held=begin<rc9_hold_observed_until;rc9_current=begin<rc9_source_until;portEXIT_CRITICAL(&mux);
  // Main may revoke and restore permission before this worker wakes. The
  // cancelled incarnation must retire before any new physical capture/model.
  if(active_serial!=serial){
   portENTER_CRITICAL(&mux);generation=owner.generation;portEXIT_CRITICAL(&mux);
   retire_capture();finish_worker(generation,begin);
  }
  if(tripped)fault(-ETIMEDOUT);
  if(w12_fine_fault())fault(-EIO);
  ble_lock_observed=locked;policy.update(locked||rc9_current,begin,held);if(cycle)policy.toggle();if(change)policy.set(w12::LoRaMode(mode));
  bool want=configured&&permit&&!failed&&policy.requested();
  portENTER_CRITICAL(&mux);want=want&&allowed&&serial==cancel_serial&&!owner.stuck&&!inflight;
  if(want!=owner.requested&&!owner.request(want)){failed=true;hardware.error=-EOVERFLOW;want=false;}
  generation=(want||owned.enabled||capture_active||inflight)?owner.begin():owner.generation;active_serial=serial;portEXIT_CRITICAL(&mux);
#ifdef R2_LORA_DUAL_PROFILE
  if(!want){next_profile=0;retry_fixed=false;}
  // Close before processing another frame at the deadline. The normal
  // retirement path fences capture, clock, pending pair and publication.
  // Recheck OFF and ownership on the next pass before opening the new PHY.
  if(want&&owned.enabled&&!profile_pinned){
   next_profile=esp_scan_step(begin,&retry_fixed);
   if(next_profile)want=false;
  }
#endif
  if(want&&!owned.enabled){
#ifdef R2_LORA_DUAL_PROFILE
   // A drained selection already programmed the codec. Honor it once.
   if(!profile_pinned&&!prefer_selected)sx1262_select(next_profile?next_profile:11);
   prefer_selected=false;
   next_profile=0;
#endif
   const auto next=w12_rc8_switch(true);portENTER_CRITICAL(&mux);core_generation=next;portEXIT_CRITICAL(&mux);const int rc=next?start():-EOVERFLOW;
   if(rc&&rc!=-ECANCELED)fault(rc);
   owned.enabled=rc==0;
#ifdef R2_LORA_DUAL_PROFILE
   if(owned.enabled&&!profile_pinned)(void)esp_scan_next(now());
#endif
  }
  if(owned.enabled&&!want){reset_radio();owned.enabled=false;}
  // Extend CH1's independent counter even during packet silence/wraps. A lost
  // counter cannot fall back to BLE coordinates or invent a capture timestamp.
  if(owned.enabled){uint64_t tick=0;const bool readable=local(tick)&&tick<=UINT64_MAX/4;if(readable)w12_rc8_clock(tick*4/5,capture_epoch,now());const int rc=readable?receive():-EIO;if(rc){if(rc!=-ECANCELED)fault(rc);reset_radio();owned.enabled=false;}}
  if(!owned.enabled)retire_capture();
#ifdef R2_LORA_DUAL_PROFILE
  if(next_profile&&(inflight||gpio_get_level(Reset)!=0))fault(-EIO);
#endif
  finish_worker(generation,begin);
  hardware.work_max_us=std::max(hardware.work_max_us,uint32_t(now()-begin));publish();
 }
void worker(void*){const bool configured=configured_receiver();for(;;){worker_step(configured);ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(2));}}
}
namespace v12 {
bool lora_start_worker(){return xTaskCreatePinnedToCore(worker,"w12_lora",8192,nullptr,1,&task,1)==pdPASS;}
bool lora_request(bool enable,uint32_t){
 if(enable)return false; // Receiver control uses explicit AUTO/ON/OFF only.
 portENTER_CRITICAL(&mux);const bool ok=revoke_locked(now());portEXIT_CRITICAL(&mux);if(task)xTaskNotifyGive(task);return ok;
}
LoRaStatus lora_status(){portENTER_CRITICAL(&mux);auto result=basic;result.failed|=emergency;result.requested=owner.requested;result.worker_busy=owner.busy;result.request_generation=owner.generation;result.off_ack_generation=owner.off_ack;result.off_acknowledged=owner.drained();portEXIT_CRITICAL(&mux);return result;}
}
void w12_lora_control(bool locked,uint64_t sampled,bool permit,uint64_t client_until,uint64_t source_until){
 portENTER_CRITICAL(&mux);ble_locked=locked;ble_at=sampled;
 // Retain only original bounded leases/source deadlines, never a poll-based
 // extension. Explicit OFF/maintenance and faults still override radio hold.
 rc9_client_until=permit&&client_until>sampled&&client_until-sampled<=360000000?client_until:0;
 rc9_source_until=permit&&source_until>sampled&&source_until-sampled<=12000000?source_until:0;
 if(allowed&&!permit)(void)revoke_locked(sampled);
 allowed=permit&&!emergency&&!basic.failed;
 if(!emergency&&published.active&&sampled>=worker_published_us&&sampled-worker_published_us>=30000000){emergency=true;(void)revoke_locked(sampled);}
 portEXIT_CRITICAL(&mux);
}
namespace {
W12_STACK_FRAME bool queue_mode(w12::LoRaMode mode,bool cycle){
 if(!PTOB_W12_LORA_ENABLED||uint8_t(mode)>2)return false;
 portENTER_CRITICAL(&mux);
 bool ok=allowed&&!basic.failed&&!emergency&&(!cycle||(!cycle_pending&&!mode_pending));
 if(ok&&!cycle&&mode==w12::LoRaMode::KeepOff)ok=revoke_locked(now(),false,!off_intent);
 if(ok){
  off_intent=!cycle&&mode==w12::LoRaMode::KeepOff;
  if(!cycle)requested_mode=uint8_t(mode);
  mode_pending=!cycle;cycle_pending=cycle;request_serial=cancel_serial;
 }
 portEXIT_CRITICAL(&mux);
 if(ok&&task)xTaskNotifyGive(task);
 return ok;
}
}
bool w12_lora_mode(w12::LoRaMode mode){return queue_mode(mode,false);}
#ifdef R2_LORA_DUAL_PROFILE
bool w12_lora_profile(unsigned schedule,bool scan){
#if defined(PTOB_MR_OBSERVER) && !defined(PTOB_W12_SHADOW_SCAN)
 if(scan)return false;
#endif
 if(scan&&schedule!=8)return false;
#if (defined(PTOB_HV4) || defined(PTOB_ESP_P1)) && (!defined(PTOB_MR_OBSERVER) || defined(PTOB_W12_SHADOW_SCAN))
 // Even a legacy USB profile choice must recover after source loss.
 scan=true;
#endif
 if(schedule<8||schedule>11)return false;
 portENTER_CRITICAL(&mux);
 const bool ok=allowed&&off_intent&&!mode_pending&&!cycle_pending&&owner.drained()&&
   !core_generation&&!emergency&&!basic.failed&&published.off_acknowledged&&!published.active;
 if(ok){profile_pinned=!scan;prefer_selected=scan;sx1262_select(schedule);}
 portEXIT_CRITICAL(&mux);
 return ok;
}
#endif
bool w12_lora_cycle(){return queue_mode(w12::LoRaMode::Auto,true);}
void w12_lora_snapshot(w12_lora_view& out){portENTER_CRITICAL(&mux);out=published;out.requested=owner.requested&&allowed;out.request_generation=owner.generation;out.off_ack_generation=owner.off_ack;out.off_acknowledged=owner.drained();if(!out.requested||published_serial!=cancel_serial){out.utc_us=out.until_us=0;out.state=0;}if(emergency){out.fault=true;out.active=false;out.until_us=0;out.error=-ETIMEDOUT;out.spi_retired=out.capture_released=out.off_acknowledged=false;}portEXIT_CRITICAL(&mux);}

#!/usr/bin/env python3
"""Add bounded GM7 contexts and passive capture to already pinned generators.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import hashlib,json,sys
from pathlib import Path
def replace(s,a,b,count=1):
 assert s.count(a)==count,(a,s.count(a),count)
 return s.replace(a,b)
def generate(ull,scan,aux,sync,out,hci=None,*,mhat41=False):
 out.mkdir(parents=True,exist_ok=True);manifest={}
 target=Path(__file__).resolve().parents[1]
 if mhat41:
  target=target.parent/'mhat/zephyr-4.1'
 pins=json.loads((target/"cmake/gm7-controller.json").read_text())["inputs"]
 for path in [ull,scan,aux,sync]+([hci] if hci is not None else []):
  s=path.read_text();before=hashlib.sha256(s.encode()).hexdigest()
  assert before in pins[path.name],("Unpinned GM7 controller input",path.name,before)
  if path.name=='hci_driver.c':
   (out/'hci_driver.input').write_text(s)
   s=replace(s,'#include "hci_internal.h"','#include "hci/hci_internal.h"')
   s=replace(s,'#include <zephyr/kernel.h>','#include <zephyr/kernel.h>\n#include "gm7_controller.h"')
   s=replace(s,'\tevt = hci_cmd_handle(buf, (void **) &node_rx);',
     '\tr2_gm7_thread_lock();\n\tevt = hci_cmd_handle(buf, (void **) &node_rx);\n\tr2_gm7_thread_unlock();')
   # ACL enqueue may cancel peripheral latency through the same THREAD ticker user.
   # Host event delivery stays outside the controller producer lock.
   s=replace(s,'\terr = hci_acl_handle(buf, &evt);',
     '\tr2_gm7_thread_lock();\n\terr = hci_acl_handle(buf, &evt);\n\tr2_gm7_thread_unlock();')
  elif path.name=='ull.c':
   s=replace(s,'#include <zephyr/kernel.h>','#include <zephyr/kernel.h>\n#include "gm7_controller.h"')
   s += '''
/* Native GM calls and HCI share ticker THREAD queue/completion and disable
 * mayfly state. Preserve the controller's single thread-caller contract.
 * Interrupt controller jobs run normally while the caller waits. */
K_MUTEX_DEFINE(gm7_thread_api);
void r2_gm7_thread_lock(void) { k_mutex_lock(&gm7_thread_api, K_FOREVER); }
void r2_gm7_thread_unlock(void) { k_mutex_unlock(&gm7_thread_api); }
'''
   if not mhat41:
    # ll_reset has joined the radio owners. A one-shot scan timeout or
    # preemption may still be queued when the LLL turns off the ticker IRQ.
    # Stop only controller transients, never application or flash tickers.
    s=replace(s,'\tll_reset();\n\n\terr = lll_deinit();',"""
	ll_reset();

#if defined(CONFIG_BT_OBSERVER)
	/* Complete the THREAD operations while the ticker IRQ can still run.
	 * Already expired/absent one-shots report failure. ticker_deinit
	 * remains the final empty-list check, with its assertion intact. */
#if defined(CONFIG_BT_CTLR_ADV_EXT) && !defined(CONFIG_BT_CTLR_SCAN_AUX_USE_CHAINS)
	BUILD_ASSERT(CONFIG_BT_CTLR_SCAN_AUX_SET == 1);
#endif
	static const uint8_t transient[] = {
		TICKER_ID_LLL_PREEMPT, TICKER_ID_SCAN_STOP,
#if defined(CONFIG_BT_CTLR_ADV_EXT) && defined(CONFIG_BT_CTLR_SCAN_AUX_USE_CHAINS)
		TICKER_ID_SCAN_AUX,
#elif defined(CONFIG_BT_CTLR_ADV_EXT)
		TICKER_ID_SCAN_AUX_BASE,
#endif
	};
	for (size_t i = 0; i < ARRAY_SIZE(transient); i++) {
		volatile uint32_t done = TICKER_STATUS_BUSY;
		uint32_t ret = ticker_stop(TICKER_INSTANCE_ID_CTLR, TICKER_USER_ID_THREAD,
					   transient[i], ull_ticker_status_give, (void *)&done);
		(void)ull_ticker_status_take(ret, &done);
	}
#endif

	err = lll_deinit();""")
   s=replace(s,'#define USER_TICKER_NODES         0','#define USER_TICKER_NODES         4 /* GM7 complete events and cold survey */')
   s=replace(s,'#define TICKER_USER_THREAD_VENDOR_OPS 0','#define TICKER_USER_THREAD_VENDOR_OPS 3 /* bounded GM7 submissions/drain */')
   if mhat41:
    # Zephyr 4.1 separates the no-coded-PHY observer branch.
    s=replace(s,'#define EVENT_DONE_MAX 5\n','#define EVENT_DONE_MAX 7 /* GM7 overlap */\n')
   else:
    s=replace(s,'#define EVENT_DONE_MAX (5U + EVENT_DEFER_MAX)',
     '#define EVENT_DONE_MAX (7U + EVENT_DEFER_MAX) /* stock plus GM7 overlap */')
  elif path.name=='ull_adv_sync.c':
   alloc='\t\t\tull_chan_map_get(lll_sync->chm[chm_last].data_chan_map);'
   s=replace(s,alloc,alloc+'\n#ifdef R2_GM7_SURVEY\n'
     '\t\tlll_sync->chm[chm_last].data_chan_count = r2_gm7_train_channels(\n'
     '\t\t\tlll_sync->chm[chm_last].data_chan_map, lll_sync->chm[chm_last].data_chan_count);\n#endif')
   s=replace(s,'int r2_precision_phase_step(uint8_t handle, int step)',
     'static int gm7_precision_phase_step(uint8_t handle, int step)')
   s += '''
int r2_precision_phase_step(uint8_t handle, int step)
{
    r2_gm7_thread_lock();
    int rc = gm7_precision_phase_step(handle, step);
    r2_gm7_thread_unlock();
    return rc;
}
'''
   s=replace(s,'#include <zephyr/kernel.h>','#include <zephyr/kernel.h>\n#include "gm7_controller.h"')
   s=replace(s,'\tinterval_us = (uint32_t)sync->interval * PERIODIC_INT_UNIT_US;',
     '\tinterval_us = (uint32_t)sync->interval * PERIODIC_INT_UNIT_US;\n'
     '\tif (!r2_gm7_precision_anchor(ull_adv_handle_get(adv), &sync->ull, &ticks_anchor, interval_us)) return TICKER_STATUS_FAILURE;')
  elif path.name=='lll_scan.c':
   s=replace(s,'#include <stdint.h>','#include <stdint.h>\n#include "gm7_controller.h"')
   needle='lll_chan_set(37 + lll->chan);'
   # A live initiator never changes its channel policy. Passive GM discovery
   # pins37 throughout the enabled S1 GM owner, independent of phase.
   # Ordinary RC and live initiators keep their original channel policy.
   s=replace(s,needle,'lll_chan_set((!lll->conn && r2_gm7_controller_scan37()) ? 37 : 37 + lll->chan);\n'
     '#ifdef R2_GM7_SURVEY\n\tr2_gm7_primary_owner(!lll->conn && r2_gm7_controller_scan37() ? lll : NULL);\n#endif',2)
   # An LLL-scheduled AUX still belongs to the primary scanner. Its active
   # preemption/duration-expiry path never enters lll_scan_aux.isr_done.
   # Release the exact current PACKETPTR capture before scanner cleanup;
   # queued aborts must not touch the radio's current capture owner.
   s=replace(s,'static void isr_done_cleanup(void *param)\n{',
     'static void isr_done_cleanup(void *param)\n{\n'
     '\tr2_gm7_capture_abort((void *)(uintptr_t)NRF_RADIO->PACKETPTR);')

  else:
   s=replace(s,'#include <stdint.h>','#include <stdint.h>\n#include "gm7_controller.h"')
   # Both immediate LLL AUX follow and ULL-prepared AUX follow keep capture
   # armed through END. Physical RX owns PACKETPTR; queued aborts cannot
   # disarm another current event by a reused controller-context pointer.
   assert s.count('\tradio_pkt_rx_set(node_rx->pdu);')==(2 if mhat41 else 3)
   s=s.replace('\tradio_pkt_rx_set(node_rx->pdu);','\tradio_pkt_rx_set(node_rx->pdu);\n'
    '\tif (phy_aux == 2) r2_gm7_capture_receive_arm(node_rx->pdu);',1)
   # prepare_cb has lll_aux->phy rather than the fast path's phy_aux variable.
   marker='\tradio_pkt_rx_set(node_rx->pdu);'
   begin=s.index('static int prepare_cb(struct lll_prepare_param *p)\n{')
   i=s.index(marker,begin)+len(marker)
   s=s[:i]+'\n\tif (lll_aux->phy == 2) r2_gm7_capture_receive_arm(node_rx->pdu);'+s[i:]
   begin=s.index('static void isr_rx(struct lll_scan *lll, struct lll_scan_aux *lll_aux,\n\t\t   uint8_t phy_aux)\n{')
   i=s.index('\t/* Clear radio rx status and events */',begin)
   s=s[:i]+'\tr2_gm7_capture_done((void *)(uintptr_t)NRF_RADIO->PACKETPTR, trx_done, crc_ok,\n\t\t(void *)(uintptr_t)NRF_RADIO->PACKETPTR);\n'+s[i:]
   s=replace(s,'static void isr_done(void *param)\n{','static void isr_done(void *param)\n{\n\tr2_gm7_capture_abort((void *)(uintptr_t)NRF_RADIO->PACKETPTR);')
   # Abort cleanup is common to pending and current events: only current
   # radio cleanup has an armed PACKETPTR; the done hook retires it.
  dest=out/path.name;dest.write_text(s)
  manifest[path.name]={'input_sha256':before,'output_sha256':hashlib.sha256(s.encode()).hexdigest()}
 (out/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
 return manifest
if __name__=='__main__':
 mhat41=sys.argv[1:2]==['--mhat41']
 generate(*map(Path,sys.argv[2 if mhat41 else 1:]),mhat41=mhat41)

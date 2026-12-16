#!/usr/bin/env python3
"""Generate capture hooks and explicit timing-first arbitration for pinned Zephyr."""
from pathlib import Path
import hashlib,json,sys
PIN={
 'lll_adv_sync.c':'a8c542930d9dff2bfa1eda7e66b722a483d1c07e760fd8e565a43455a394ddbb',
 'lll_sync.c':'016e8ffa972b4a3d83c1353bc691c843c88f49d8128839f2405b778a5a7b1d28',
 'lll_scan.c':'a022d50b264664789b28fed473c9d67966707336d932d91c02d350767fe11e69',
 'lll_scan_aux.c':'82290e3fd4a77361bf2f1ec9b4290fa74efeab3654f7064b0e78b2344905b80b'}
def change(s,old,new,count=1):
 assert s.count(old)==count,(old,s.count(old),count)
 return s.replace(old,new)

def aux_conn_rx_observe(source):
 """Observe the upstream reservation and release paths."""
 source = change(source, '\t\tlll_aux_to_use->node_conn_rx = rx;',
                 '\t\tlll_aux_to_use->node_conn_rx = rx;\n'
                 '\t\tr2_init_diag_aux_edge(R2_INIT_AUX_RESERVED);')
 source = change(source, '\tlll_aux->node_conn_rx = NULL;\n\n#if defined(CONFIG_BT_CTLR_PRIVACY)',
                 '\tlll_aux->node_conn_rx = NULL;\n'
                 '\tr2_init_diag_aux_edge(R2_INIT_AUX_RESPONSE);\n\n#if defined(CONFIG_BT_CTLR_PRIVACY)')
 source = change(source, '\t\t\tlll_aux->node_conn_rx = NULL;',
                 '\t\t\tlll_aux->node_conn_rx = NULL;\n'
                 '\t\t\tr2_init_diag_aux_edge(R2_INIT_AUX_RELEASED_ON_ABORT);')
 return change(source, '\tnode_rx = ull_pdu_rx_alloc_peek(3);\n\tif (!node_rx) {\n\t\terr = -ENOBUFS;',
               '\tnode_rx = ull_pdu_rx_alloc_peek(3);\n\tif (!node_rx) {\n'
               '#if defined(CONFIG_BT_CENTRAL)\n'
               '\t\tif (lll->conn && !lll->conn->central.cancelled) {\n'
               '\t\t\tr2_init_diag_aux_edge(R2_INIT_AUX_BELOW_MATCH);\n'
               '\t\t}\n'
               '#endif /* CONFIG_BT_CENTRAL */\n'
               '\t\terr = -ENOBUFS;')

def generate(zephyr,out):
 out.mkdir(parents=True,exist_ok=True);manifest={}
 for name,digest in PIN.items():
  source=zephyr/'subsys/bluetooth/controller/ll_sw/nordic/lll'/name
  s=source.read_text();assert hashlib.sha256(s.encode()).hexdigest()==digest,name
  if name=='lll_scan_aux.c':
   s=change(s,'#include <stdint.h>','#include <stdint.h>\n#include "initiator_diag.h"')
   s=change(s,'\t\tstruct lll_scan_aux *lll_aux_to_use;',
    '\t\tr2_init_diag_count(R2_INIT_MATCH);\n\t\tstruct lll_scan_aux *lll_aux_to_use;')
   s=change(s,'\t\tif (!lll_aux_to_use) {',
    '\t\tif (!lll_aux_to_use) {\n\t\t\tr2_init_diag_count(R2_INIT_AUX_NO_CONTEXT);')
   s=change(s,'\t\trx = ull_pdu_rx_alloc_peek(4);\n\t\tif (!rx) {\n\t\t\treturn -ENOBUFS;\n\t\t}\n\n\t\tpdu_end_us = radio_tmr_end_get();',
    '\t\trx = ull_pdu_rx_alloc_peek(4);\n\t\tif (!rx) {\n'
    '\t\t\tr2_init_diag_starved(ull_pdu_rx_alloc_peek(3) ? 3 :\n'
    '\t\t\t\tull_pdu_rx_alloc_peek(2) ? 2 : ull_pdu_rx_alloc_peek(1) ? 1 : 0, 4);\n'
    '\t\t\treturn -ENOBUFS;\n\t\t}\n\n\t\tpdu_end_us = radio_tmr_end_get();')
   s=change(s,'\t\t\treturn -ETIME;',
    '\t\t\tr2_init_diag_count(R2_INIT_WINDOW);\n\t\t\treturn -ETIME;')
   s=change(s,'\t\tlll_scan_prepare_connect_req(lll, pdu_tx, phy_aux,',
    '\t\tr2_init_diag_count(R2_INIT_REQUEST);\n'
    '\t\tlll_scan_prepare_connect_req(lll, pdu_tx, phy_aux,')
   # Preserve raw DONE/CRC before the production response checker normalizes
   # trx_done. No hook changes acceptance, ownership or an ISR return value.
   begin=s.index('static void isr_rx_connect_rsp(void *param)\n{');end=s.index('\nstatic bool isr_rx_connect_rsp_check(',begin)
   body=s[begin:end]
   body=change(body,'\t/* Clear radio rx status and events */',
    '\tconst uint8_t r2_done = trx_done, r2_crc = crc_ok;\n\t/* Clear radio rx status and events */')
   body=change(body,'\t/* No Rx or invalid PDU received */',
    '\tr2_init_diag_aux_rsp(r2_done, r2_crc, trx_done);\n\t/* No Rx or invalid PDU received */')
   s=s[:begin]+body+s[end:]
   s=change(s,'static void abort_cb(struct lll_prepare_param *prepare_param, void *param)\n{',
    'static void abort_cb(struct lll_prepare_param *prepare_param, void *param)\n{\n'
    '\tuint8_t r2_scan = 0;\n\tstruct lll_scan *r2_parent = param ? ull_scan_aux_lll_parent_get(param, &r2_scan) : NULL;\n'
    '\tif (r2_scan && r2_parent && r2_parent->conn && !r2_parent->conn->central.cancelled) r2_init_diag_count(R2_INIT_ABORT);')
   s=aux_conn_rx_observe(s)
   dest=out/name
   if not dest.is_file() or dest.read_text()!=s:dest.write_text(s)
   manifest[name]={'original':digest,'generated':hashlib.sha256(s.encode()).hexdigest()}
   continue
  if name=='lll_scan.c':
   s=change(s,'#include <stdint.h>','#include <stdint.h>\n#include "initiator_diag.h"')
   s=change(s,'\t\t\t\tlll->lll_aux->node_conn_rx = NULL;',
    '\t\t\t\tlll->lll_aux->node_conn_rx = NULL;\n'
    '\t\t\t\tr2_init_diag_aux_edge(R2_INIT_AUX_RELEASED_ON_ABORT);')
   s=change(s,'\t/* Initialize scanning state */',
    '\tif (lll->conn && !lll->conn->central.cancelled) {\n'
    '\t\tr2_init_diag_target(lll->adv_addr, lll->adv_addr_type, lll->chan);\n\t}\n'
    '\t/* Initialize scanning state */')
   s=change(s,'\tbool dir_report = false;\n\n\tif (0) {',
    '\tbool dir_report = false;\n'
    '\tif (lll->conn && !lll->conn->central.cancelled) {\n'
    '\t\tr2_init_diag_count(R2_INIT_RX);\n'
    '\t\tif (pdu_adv_rx->type != PDU_ADV_TYPE_EXT_IND &&\n'
    '\t\t    isr_scan_init_check(lll, pdu_adv_rx, rl_idx)) {\n'
    '\t\t\tr2_init_diag_count(R2_INIT_MATCH);\n\t\t}\n\t}\n\n\tif (0) {')
   s=change(s,'\t\tif (!rx) {\n\t\t\treturn -ENOBUFS;\n\t\t}',
    '\t\tif (!rx) {\n'
    '\t\t\tr2_init_diag_starved(ull_pdu_rx_alloc_peek(3) ? 3 :\n'
    '\t\t\t\tull_pdu_rx_alloc_peek(2) ? 2 :\n'
    '\t\t\t\tull_pdu_rx_alloc_peek(1) ? 1 : 0,\n'
    '\t\t\t\tIS_ENABLED(CONFIG_BT_CTLR_CHAN_SEL_2) ? 4 : 3);\n'
    '\t\t\treturn -ENOBUFS;\n\t\t}')
   s=change(s,'\t\t\treturn -ETIME;',
    '\t\t\tr2_init_diag_count(R2_INIT_WINDOW);\n\t\t\treturn -ETIME;',count=2)
   s=change(s,'\t\tradio_switch_complete_and_disable();\n\n\t\t/* Acquire the connection context */',
    '\t\tr2_init_diag_count(R2_INIT_REQUEST);\n\t\tradio_switch_complete_and_disable();\n\n\t\t/* Acquire the connection context */')
   s=change(s,'static void isr_abort(void *param)\n{',
    'static void isr_abort(void *param)\n{\n'
    '\tstruct lll_scan *diag = param;\n'
    '\tif (diag->conn && !diag->conn->central.cancelled) r2_init_diag_count(R2_INIT_ABORT);')
   dest=out/name
   if not dest.is_file() or dest.read_text()!=s:dest.write_text(s)
   manifest[name]={'original':digest,'generated':hashlib.sha256(s.encode()).hexdigest()}
   continue
  s=change(s,'#include <stdint.h>','#include <stdint.h>\n#include "radio_capture.h"\n#include "precision_schedule.h"')
  s=change(s,'\tif (!prepare_param) {','\tif (!prepare_param) {\n\t\tr2_radio_capture_abort_site(param, R2_CAPTURE_ABORT_ACTIVE_CANCEL);')
  s=change(s,'\t\tLL_ASSERT_OVERHEAD(overhead);','\t\tr2_radio_capture_abort_site(lll, R2_CAPTURE_ABORT_PREPARE_OVERHEAD);\n\t\tLL_ASSERT_OVERHEAD(overhead);')
  if name=='lll_adv_sync.c':
   s=change(s,'void lll_adv_sync_prepare(void *param)',
    'static int r2_tx_is_abort(void *next, void *curr, lll_prepare_cb_t *resume)\n'
    '{\n\tif (next && !r2_precision_radio(next)) return 0;\n'
    '\treturn lll_is_abort_cb(next, curr, resume);\n}\n\n'
    'void lll_adv_sync_prepare(void *param)')
   s=change(s,'lll_prepare(lll_is_abort_cb, abort_cb, prepare_cb, 0, param)',
    'lll_prepare(r2_tx_is_abort, abort_cb, prepare_cb, 0, param)')
   s=change(s,'\tstart_us = radio_tmr_start(1, ticks_at_start, remainder);',
    '\tr2_radio_capture_arm(lll, pdu, event_counter, data_chan_use, phy_s, true);\n'
    '\tr2_radio_capture_metadata(lll, HAL_TICKER_TICKS_TO_US(ull->ticks_slot),\n'
    '\t\tHAL_TICKER_TICKS_TO_US(lll_event_offset_get(ull)), 0U, 0U);\n'
    '\tstart_us = radio_tmr_start(1, ticks_at_start, remainder);')
   s=change(s,'static void isr_done(void *param)\n{','static void isr_done(void *param)\n{\n\tr2_radio_capture_complete(param, radio_is_done(), true);')
   # A chained packet is not accepted; release capture before controller starts its next PDU.
   s=change(s,'static void isr_tx(void *param)\n{','static void isr_tx(void *param)\n{\n\tr2_radio_capture_abort_site(param, R2_CAPTURE_ABORT_TX_CHAIN);')
  else:
   s=change(s,'static int is_abort_cb(void *next, void *curr, lll_prepare_cb_t *resume_cb)\n{',
    'static int is_abort_cb(void *next, void *curr, lll_prepare_cb_t *resume_cb)\n{\n'
    '\tif (next && next != curr && !r2_precision_radio(next)) return 0;')
   s=change(s,'\tlll = p->param;\n\n\t/* Calculate the current event latency */',
    '\tlll = p->param;\n\tr2_radio_capture_schedule(lll, lll->event_counter, p->lazy, lll->skip_prepare, false);\n\n\t/* Calculate the current event latency */',count=2)
   s=change(s,'\tlll = prepare_param->param;\n\n\t/* Accumulate the latency as event is aborted while being in pipeline */',
    '\tlll = prepare_param->param;\n\tr2_radio_capture_schedule(lll, lll->event_counter, prepare_param->lazy, lll->skip_prepare, true);\n\n\t/* Accumulate the latency as event is aborted while being in pipeline */')
   # Both caller paths advance the current event counter immediately before common prepare.
   s=change(s,'\tremainder_us = radio_tmr_start(0, ticks_at_start, remainder);',
    '\tr2_radio_capture_arm(lll, node_rx->pdu, (uint16_t)(lll->event_counter - 1U), chan_idx, lll->phy, false);\n'
    '#ifdef R2_GM7_SURVEY\n\tr2_radio_capture_chm(lll, lll->chm[lll->chm_first].data_chan_map);\n#endif\n'
    '\tr2_radio_capture_metadata(lll, HAL_TICKER_TICKS_TO_US(ull->ticks_slot),\n'
    '\t\tHAL_TICKER_TICKS_TO_US(lll_event_offset_get(ull)),\n'
    '\t\tlll->window_widening_event_us, lll->window_size_event_us +\n'
    '\t\t((EVENT_JITTER_US + EVENT_TICKER_RES_MARGIN_US + lll->window_widening_event_us) << 1));\n'
    '\tremainder_us = radio_tmr_start(0, ticks_at_start, remainder);')
   for function in ['isr_rx_adv_sync_estab','isr_rx_adv_sync']:
    begin=s.index('static void '+function+'(void *param)\n{');end=s.index('\nstatic ',begin+1)
    body=change(s[begin:end],'\t/* Clear radio rx status and events */\n\tlll_isr_rx_status_reset();',
     '\t/* Preserve the exact completed packet before controller resets/reuses it. */\n\tr2_radio_capture_complete(lll, trx_done, crc_ok);\n\t/* Clear radio rx status and events */\n\tlll_isr_rx_status_reset();')
    s=s[:begin]+body+s[end:]
   s=change(s,'static void isr_done(void *param)\n{','static void isr_done(void *param)\n{\n\tr2_radio_capture_abort_site(param, R2_CAPTURE_ABORT_RX_DONE);')
  dest=out/name
  if not dest.is_file() or dest.read_text()!=s:dest.write_text(s)
  manifest[name]={'original':digest,'generated':hashlib.sha256(s.encode()).hexdigest()}
 (out/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
 return manifest
if __name__=='__main__':generate(Path(sys.argv[1]),Path(sys.argv[2]))

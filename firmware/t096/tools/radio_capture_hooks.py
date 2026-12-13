#!/usr/bin/env python3
"""Generate capture hooks and explicit timing-first arbitration for pinned Zephyr."""
from pathlib import Path
import hashlib,json,sys
PIN={
 'lll_adv_sync.c':'195711e5410a569935a69106aacc9dc5ec23a00d800bc8482ed634ec796c8c26',
 'lll_sync.c':'8fc7817863f64db4bf741aae54103003af719f4b0694a20d65cbecdf6c69049d',
 'lll_scan.c':'0a75dc0e5f9a6e78767b2c8a8b65d85b220b87c5106b36014cefb80a5ef9a35b',
 'lll_scan_aux.c':'38a13a2d8122ae6d9e5f469cb40f25a53ddab56115dee81aef89fc5e82e13c4b'}
def change(s,old,new,count=1):
 assert s.count(old)==count,(old,s.count(old),count)
 return s.replace(old,new)

def aux_conn_rx_cleanup(source):
 """Patch the Nordic LLL ownership edges, leaving RX reserve and scheduling intact."""
 release = r'''#if defined(CONFIG_BT_CENTRAL)
/* Return both nodes through the native LLL-to-ULL release path. The
 * controller replenishes the RX FIFO and link quota when it consumes them.
 */
static struct node_rx_pdu *aux_conn_rx_release(struct node_rx_pdu *rx)
{
	struct node_rx_pdu *extra = rx->rx_ftr.extra;

	rx->hdr.type = NODE_RX_TYPE_RELEASE;
	extra->hdr.type = NODE_RX_TYPE_RELEASE;
	ull_rx_put(rx->hdr.link, rx);

	return extra;
}

/* Called only by the actual radio completion, after disable. A queued
 * prepare abort has no ownership of the response ISR or its reservation.
 */
void lll_scan_aux_cancel_conn_rx(struct lll_scan *scan, struct lll_scan_aux *aux)
{
	struct node_rx_pdu *rx = aux->node_conn_rx;

	if (!rx || rx->rx_ftr.param != scan) {
		return;
	}

	aux->node_conn_rx = NULL;
	r2_init_diag_aux_edge(R2_INIT_AUX_RELEASED_ON_ABORT);
	if (scan->conn) {
		scan->conn->central.initiated = 0U;
		/* Leave a cancelled scan stopped until native teardown completes. */
		if (!scan->conn->central.cancelled) {
			scan->is_stop = 0U;
		}
	}

	rx = aux_conn_rx_release(rx);
	ull_rx_put_sched(rx->hdr.link, rx);
}
#endif /* CONFIG_BT_CENTRAL */

'''
 source = change(source, 'static void isr_done(void *param)\n{',
                 release + 'static void isr_done(void *param)\n{')
 begin = source.index('static void isr_done(void *param)\n{')
 end = source.index('\nstatic void ', begin+1)
 done = change(source[begin:end],
               '\t/* Check if this aux scan is for periodic advertising train */',
               '#if defined(CONFIG_BT_CENTRAL)\n'
               '\tif (lll && is_lll_scan) {\n'
               '\t\tlll_scan_aux_cancel_conn_rx((void *)lll, param);\n'
               '\t}\n'
               '#endif /* CONFIG_BT_CENTRAL */\n\n'
               '\t/* Check if this aux scan is for periodic advertising train */')
 source = source[:begin]+done+source[end:]
 source = change(source, '\t\tlll_aux_to_use->node_conn_rx = rx;',
                 '\t\tLL_ASSERT(!lll_aux_to_use->node_conn_rx);\n'
                 '\t\tlll_aux_to_use->node_conn_rx = rx;\n'
                 '\t\tr2_init_diag_aux_edge(R2_INIT_AUX_RESERVED);')
 source = change(source, '\tlll_aux->node_conn_rx = NULL;\n\n#if defined(CONFIG_BT_CTLR_PRIVACY)',
                 '\tlll_aux->node_conn_rx = NULL;\n'
                 '\tr2_init_diag_aux_edge(R2_INIT_AUX_RESPONSE);\n\n#if defined(CONFIG_BT_CTLR_PRIVACY)')
 source = change(source, '\tnode_rx = ull_pdu_rx_alloc_peek(3);\n\tif (!node_rx) {\n\t\terr = -ENOBUFS;',
                 '\tnode_rx = ull_pdu_rx_alloc_peek(3);\n\tif (!node_rx) {\n'
                 '#if defined(CONFIG_BT_CENTRAL)\n'
                 '\t\tif (lll->conn && !lll->conn->central.cancelled) {\n'
                 '\t\t\tr2_init_diag_aux_edge(R2_INIT_AUX_BELOW_MATCH);\n'
                 '\t\t}\n'
                 '#endif /* CONFIG_BT_CENTRAL */\n'
                 '\t\terr = -ENOBUFS;')
 source = change(source, 'if (unlikely(!trx_done)) {\n\t\tstruct node_rx_ftr *ftr;\n\n'
                 '\t\t/* Try again with connection initiation */',
                 'if (unlikely(!trx_done)) {\n\t\t/* Try again with connection initiation */')
 return change(source, '\t\tftr = &(rx->rx_ftr);\n\n'
               '\t\trx->hdr.type = NODE_RX_TYPE_RELEASE;\n'
               '\t\tull_rx_put(rx->hdr.link, rx);\n\n'
               '\t\trx = ftr->extra;\n'
               '\t\trx->hdr.type = NODE_RX_TYPE_RELEASE;',
               '\t\trx = aux_conn_rx_release(rx);')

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
   s=aux_conn_rx_cleanup(s)
   dest=out/name
   if not dest.is_file() or dest.read_text()!=s:dest.write_text(s)
   manifest[name]={'original':digest,'generated':hashlib.sha256(s.encode()).hexdigest()}
   continue
  if name=='lll_scan.c':
   s=change(s,'#include <stdint.h>','#include <stdint.h>\n#include "initiator_diag.h"')
   s=change(s,'static void isr_done_cleanup(void *param);',
    '#if defined(CONFIG_BT_CENTRAL) && defined(CONFIG_BT_CTLR_ADV_EXT)\n'
    'void lll_scan_aux_cancel_conn_rx(struct lll_scan *scan, struct lll_scan_aux *aux);\n'
    '#endif\n'
    'static void isr_done_cleanup(void *param);')
   s=change(s,'\t\tlll->is_aux_sched = 0U;\n\n\t\tnode_rx2 = ull_pdu_rx_alloc();',
    '#if defined(CONFIG_BT_CENTRAL)\n'
    '\t\tif (lll->lll_aux) {\n'
    '\t\t\tlll_scan_aux_cancel_conn_rx(lll, lll->lll_aux);\n'
    '\t\t}\n'
    '#endif\n'
    '\t\tlll->is_aux_sched = 0U;\n\n\t\tnode_rx2 = ull_pdu_rx_alloc();')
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
    '\t\t\tr2_init_diag_count(R2_INIT_WINDOW);\n\t\t\treturn -ETIME;')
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
    '\t\tHAL_TICKER_TICKS_TO_US(MAX(ull->ticks_active_to_start, ull->ticks_prepare_to_start)), 0U, 0U);\n'
    '\tstart_us = radio_tmr_start(1, ticks_at_start, remainder);')
   s=change(s,'static void isr_done(void *param)\n{','static void isr_done(void *param)\n{\n\tr2_radio_capture_complete(param, radio_is_done(), true);')
   # A chained packet is not accepted; release capture before controller starts its next PDU.
   s=change(s,'static void isr_tx(void *param)\n{','static void isr_tx(void *param)\n{\n\tr2_radio_capture_abort_site(param, R2_CAPTURE_ABORT_TX_CHAIN);')
  else:
   s=change(s,'static int is_abort_cb(void *next, void *curr, lll_prepare_cb_t *resume_cb)\n{',
    'static int is_abort_cb(void *next, void *curr, lll_prepare_cb_t *resume_cb)\n{\n'
    '\tif (next && next != curr && !r2_precision_radio(next)) return 0;')
   s=change(s,'\tlll = p->param;\n\n\t/* Calculate the current event latency */',
    '\tlll = p->param;\n\tr2_radio_capture_schedule(lll, lll->event_counter, lll->lazy_prepare, lll->skip_prepare, false);\n\n\t/* Calculate the current event latency */',count=2)
   s=change(s,'\tlll = prepare_param->param;\n\tlll->skip_prepare +=',
    '\tlll = prepare_param->param;\n\tr2_radio_capture_schedule(lll, lll->event_counter, lll->lazy_prepare, lll->skip_prepare, true);\n\tlll->skip_prepare +=')
   # Both caller paths advance the current event counter immediately before common prepare.
   s=change(s,'\tremainder_us = radio_tmr_start(0, ticks_at_start, remainder);',
    '\tr2_radio_capture_arm(lll, node_rx->pdu, (uint16_t)(lll->event_counter - 1U), chan_idx, lll->phy, false);\n'
    '\tr2_radio_capture_metadata(lll, HAL_TICKER_TICKS_TO_US(ull->ticks_slot),\n'
    '\t\tHAL_TICKER_TICKS_TO_US(MAX(ull->ticks_active_to_start, ull->ticks_prepare_to_start)),\n'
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

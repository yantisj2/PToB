#!/usr/bin/env python3
"""Pinned production AUX connection reservation, response and abort; no RF.
Copyright (c)2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse,hashlib,json,os,re,subprocess
from pathlib import Path
from radio_capture_hooks import generate
p=argparse.ArgumentParser();p.add_argument('--deps',type=Path,required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--legacy-hooks',action='store_true');a=p.parse_args()
app=Path(__file__).resolve().parents[1];out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
generate(a.deps/'zephyr',out/'lll')
stock=a.deps/'zephyr/subsys/bluetooth/controller/ll_sw/nordic/lll/lll_scan_aux.c'
source=stock if a.legacy_hooks else out/'lll/lll_scan_aux.c';body=source.read_text()
def function(name, source_body=body):
 m=re.search(r'^(?:static )?(?:(?:void|int|bool) |struct node_rx_pdu \*)'+name+
             r'\([^;]*?\)\s*\{',source_body,re.M);assert m,name
 end=m.end();depth=1
 while depth:depth+=(source_body[end]=='{')-(source_body[end]=='}');end+=1
 return source_body[m.start():end]
# Include the complete initiating branch and terminal ISR. The passive scanner
# below it uses other PDU layouts and is covered by scan_aux_context_tests.py.
m=re.search(r'^static int isr_rx_pdu\([^;]*?\)\s*\{',body,re.M);assert m
prefix=body[m.start():body.index('\t/* Active scanner */',m.end())]
prefix+='\t}\n#endif\n\treturn -EINVAL;\n}\n'
scan=source.with_name('lll_scan.c')
scan_body=scan.read_text()
functions=['is_abort_cb','abort_cb','isr_done','isr_rx_connect_rsp_check',
           'isr_rx_connect_rsp','isr_tx_connect_req']
if not a.legacy_hooks:
 functions[:0]=['aux_conn_rx_release','lll_scan_aux_cancel_conn_rx']
(out/'aux_under_test.h').write_text(prefix+'\n'+'\n'.join(map(function,functions))+
    '\n'+function('isr_done_cleanup',scan_body)+
    '\n'+function('abort_cb',scan_body).replace('static void abort_cb(', 'static void primary_abort_cb(', 1))
units=[app/'tests/initiator_aux_test.c',app/'src/initiator_diag.c']
cmd=[os.environ.get('CC','clang'),'-std=c11','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-unused-variable','-Wno-unused-but-set-variable','-fsanitize=address,undefined','-fno-sanitize-recover=all','-I'+str(out),'-I'+str(app/'include'),*map(str,units),'-o',str(out/'test')]
passed=False
try:
 with (out/'test.log').open('x')as log:
  subprocess.run(cmd,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=30)
  subprocess.run([str(out/'test')],stdout=log,stderr=subprocess.STDOUT,check=True,timeout=20)
 passed=True
finally:
 (out/'receipt.json').write_text(json.dumps({'passed':passed,'hardware':False,'legacy_hooks':a.legacy_hooks,'scope':'PINNED_PRODUCTION_AUX_RESERVATION_RESPONSE_AND_ABORT_FAKE_RX_POOL','command':cmd,'sources':{str(f):hashlib.sha256(f.read_bytes()).hexdigest()for f in [source,scan,Path(__file__).resolve(),app/'tools/radio_capture_hooks.py',*units]}},indent=2)+'\n')
print((out/'test.log').read_text())

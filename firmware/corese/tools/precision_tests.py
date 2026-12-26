#!/usr/bin/env python3
"""Exercise the pinned CoreSE receiver with deterministic NimBLE/counter fakes.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
import json
import os
from pathlib import Path
import subprocess

from live_build import APP, REPO, P1_TIMING_REF, RECEIVER, RECEIVER_REF, archive_shared, freeze_shared, module


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--address-sanitizer', action='store_true')
    parser.add_argument('--p1-timing', action='store_true')
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    os.environ['IDF_PATH'] = str(args.sdk.resolve())
    root = out / 'source'
    freeze_shared(root, p1_timing=args.p1_timing)
    archive_shared(root, RECEIVER_REF, [
        'firmware/w12/tests', 'firmware/w12/tools/rc7_permission_e2e.py',
        'firmware/twatch/tests/standby_native.inc',
    ])
    w12 = root / 'firmware/w12'
    runner = module('_corese_receiver_fixture', w12 / 'tools/rc7_permission_e2e.py')
    runner.native_fixture(out)
    native = (out / 'native.cpp').read_text().split('void rc_discovery(){')[0]
    native = native.replace('p->passive==1&&p->window==32&&p->itvl==32',
                            'p->passive==1&&((p->itvl==32&&(p->window==8||p->window==32))||(p->itvl==80&&p->window==80))')
    native = native.replace('v12::provision.group', 'v12::corese_group')
    native = native.replace('v12::discoveries.push(d);step(21);assert(v12::peer.connecting);',
                            'for(unsigned i=0;i<4000&&!v12::peer.connecting;++i){'
                            'd.at=fake_now;v12::discoveries.push(d);step();}assert(v12::peer.connecting);')
    # Only the inspection adapter is needed by the standby cases. The
    # historical scheduler's injection helper emits retired G1 timing.
    support = (w12 / 'tests/precision_priority_fixture.inc').read_text()
    support = support[:support.index('bool priority_inject=')]
    support = support.replace('v12::provision.group', 'v12::corese_group')
    standby = (root / 'firmware/twatch/tests/standby_native.inc').read_text()
    start = standby.index(' if(name=="watch-standby-parent-release")')
    stop = standby.index(' const bool scheduled=', start)
    standby = standby[:start] + standby[stop:]
    start = standby.index(' if(name=="watch-standby-off-race"')
    stop = standby.index(' assert(!watch_standby_gap(&event,cookie)', start)
    standby = standby[:start] + standby[stop:]
    # The T-Watch power-off API has its own suite. Here the fixtures run the
    # receive owner under the instrument's mesh-discovery and fine-clock build.
    standby = standby.replace('&provision.group', '&corese_group')
    (out / 'corese_native.cpp').write_text(native + """
bool n30_fine_backend_selected(){return false;}
int n30_fine_backend_receive(v12::periodic_rx::Stamp&){return -1;}
namespace corese::owner {
void source_lost(uint64_t){}
void advertisement(const uint8_t*,unsigned,uint8_t,const uint8_t*,mesh::Scope,const r2_group_config&,uint64_t,uint64_t,bool){}
void capabilities(uint64_t,uint64_t,uint8_t,uint64_t,uint64_t){}
void scan_state(bool,uint64_t,uint32_t,uint64_t,uint32_t,uint32_t,uint32_t,uint64_t){}
}
""" + support + standby + """
int main(int argc,char** argv){
 assert(argc==2);
 const uint8_t mac[]={2,3,4,5,6,7};
 assert(v12::r2_init(44,mac)&&v12::r2_host_init()&&v12::r2_host_sync());
 step(8);v12::stop_scan();fake_now=100000000;
 const std::string which=argv[1];
 if(which!="corese-mesh"&&which!="corese-relay-mesh"){
   v12::corese_group=v12::provision.group;
   if(which=="corese-depths"){
     assert(v12::Rc7Client::MaxDepth==4);
     rc7_path path{};
     path.source_epoch=2;path.node[0]={501,601,3,2,0,0};
     for(unsigned depth=1;depth<=4;++depth){
       path.depth=depth;
       path.node[depth]={700+depth,800+depth,depth+5,depth+2,uint8_t(1+(depth-1)%3),1};
       assert(rc7_path_valid(&path)&&v12::rc_client.path_usable(path,v12::provision.identity));
       auto& client=v12::rc_client;
       rc7_control cap{};
       cap.type=RC7_CAPABILITY;cap.sender=path.node[depth].id;cap.sender_boot=path.node[depth].boot;
       cap.next_challenge=99;cap.path=path;
       assert(client.make_request(cap,v12::provision.identity,v12::boot_id,100+depth,fake_now,false));
       const auto& request=client.request;
       rc7_control answer=request;
       answer.type=RC7_RESPONSE;answer.ready=true;answer.next_challenge=100;
       answer.sender=cap.sender;answer.sender_boot=cap.sender_boot;
       answer.target=request.sender;answer.target_boot=request.sender_boot;
       answer.publication_floor=1;answer.root_lo_ns=fake_now*1000-100000;
       answer.root_hi_ns=fake_now*1000+100000;answer.source_expires_ns=fake_now*1000+1500000000;
       uint8_t wire[RC_DYNAMIC_CONTROL_BYTES];
       rc7_control decoded{};
       assert(!rc7_control_encode(wire,&answer,&v12::corese_group));
       assert(!rc7_control_decode_scoped_tz(&decoded,wire,sizeof wire,&request.path,&v12::corese_group));
       auto wrong=decoded;++wrong.nonce;
       assert(!client.bind(wrong,fake_now,fake_now*20));
       auto withdrawn=client;
       withdrawn.terminal_path=path;
       assert(!withdrawn.bind(decoded,fake_now,fake_now*20));
       assert(client.bind(decoded,fake_now,fake_now*20));
       assert(rc7_path_same(&client.receiver.path,&path)&&!client.utc_known);
     }
     return 0;
   }
   watch_standby_case(which);return 0;
 }
""" + (APP / 'tests/mesh_discovery_owner.inc').read_text().split('if(which=="corese-rc-tz")')[0] + """
 return 1;
}
""")
    cc = os.environ.get('CC', 'clang')
    cxx = os.environ.get('CXX', cc + '++')
    w = w12 / 'main'
    crypto = args.sdk.resolve() / 'components/bt/host/nimble/nimble/ext/tinycrypt'
    sanitizer = 'address,undefined' if args.address_sanitizer else 'undefined'
    flags = ['-O1','-g','-Wall','-Wextra','-Werror','-Wno-misleading-indentation',
             '-Wno-missing-field-initializers','-fsanitize=' + sanitizer,
             '-fno-sanitize-recover=all','-DR2_TZ_WIRE=1']
    for path in (out, APP/'tests/stubs', APP/'main', APP/'protocol', w,
                 w/'r2/r2-g1', w/'r2/rc7/include', crypto/'include',
                 w12/'tests/r2_fakes', w12/'tests/console_fakes',
                 root/'firmware/n30/main', w12/'legacy/reference'):
        flags.append('-I' + str(path))

    def run(command, label):
        with (out / (label + '.log')).open('w') as log:
            subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=60)

    files = [w/'r2/r2-g1'/(name+'.c') for name in
             ('group_auth','group_join','group_precision','precision_codec','relay_codec')]
    files += [w/'r2/rc7/protocol/rc_dynamic.c', w/'r2/rc7/src/rc_boundary.c',
              w/'r2/rc7/src/rc_slots.c', w/'g1_hmac.c', APP/'protocol/gm7_codec.c',
              crypto/'src/sha256.c', crypto/'src/utils.c']
    objects = []
    for file in files:
        obj = out / (file.stem + '.o')
        run([cc, '-std=c11', *flags, '-c', file, '-o', obj], file.stem + '-compile')
        objects.append(obj)
    run([cxx, '-std=c++20', *flags, '-DPTOB_CORESE=1','-DPTOB_N30=1',
         '-DPTOB_GM_SUCCESSOR=1','-DV12_G1_FAILED_PARENT_RETRY_US=60000000',
         '-DV12_R2_ENABLED=1','-DV12_R2_FIELD_CLIENT=1','-DV12_R2_CONFIG=13',
         '-DV12_UNIT="CORESE"','-DV12_R2_G1_LISTENING_PERCENT=100',
         '-DCONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE=8192',
         out/'corese_native.cpp', *objects, '-o', out/'native'], 'native-compile')
    cases = ('corese-mesh','corese-relay-mesh','corese-depths','watch-standby-gm','watch-standby-relay',
             'watch-standby-cancel-race','watch-standby-drain','watch-standby-recovery',
             'watch-standby-promote','watch-standby-healthy-gm','watch-standby-stale-accept',
             'watch-standby-healthy-direct','watch-standby-multiple-relays','watch-standby-old-drain')
    for case in cases:
        run([out/'native', case], case)
    if args.p1_timing:
        archive_shared(root, P1_TIMING_REF, ['firmware/w12/tests/rc7_permission_test.cpp'])
        for source in (w12/'tests/rc7_permission_test.cpp', APP/'tests/p1_parent.cpp'):
            name = source.stem
            run([cxx, '-std=c++20', *flags, '-DPTOB_CORESE=1','-DPTOB_N30=1',
                 source, *objects, '-o', out/name], name+'-compile')
            run([out/name], name)
            cases += (name,)
    (out/'receipt.json').write_text(json.dumps({'status':'PASS','receiver':RECEIVER_REF,
                                               'receiver_sources':RECEIVER,'p1_timing':P1_TIMING_REF if args.p1_timing else None,
                                               'cases':cases,'hardware_access':False}, indent=2)+'\n')
    print(f'PASS {len(cases)} CoreSE mesh and standby receiver cases')


if __name__ == '__main__':
    main()

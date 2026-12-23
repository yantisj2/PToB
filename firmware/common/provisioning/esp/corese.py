# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Build the public P1 overlay on the CoreSE receiver's pinned source set."""
import json
import shutil
import subprocess
import sys


def prepare_common(root, out, deps):
    app = root/'firmware/corese'
    sys.path.insert(0, str(app/'tools'))
    import live_build
    lock = json.loads((app/'dependencies.lock.json').read_text())
    for name in ('M5GFX', 'M5Unified'):
        if (subprocess.check_output(['git','rev-parse','HEAD'], cwd=deps/name, text=True).strip() != lock[name]['revision']
                or subprocess.check_output(['git','status','--porcelain'], cwd=deps/name)):
            raise ValueError('Expected clean pinned dependency '+name)
    live_build.verify_gm7(root)
    source = out/'source'
    for name in live_build.sources():
        dest = source/name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(root/name, dest)
    live_build.freeze_shared(source, p1_timing=True)
    runtime = out/'runtime'
    live_build.prepare(runtime, source, standard_ble=True)

    def insert(path, old, new):
        text = path.read_text()
        if text.count(old) != 1:
            raise ValueError('Unexpected CoreSE P1 overlay anchor in '+str(path))
        path.write_text(text.replace(old, new))

    # Preserve the reviewed receiver, mesh owner, display and clock sources.
    # Only the device adapter and the point at which credentials load change.
    receiver = source/'firmware/w12/main'
    shutil.copyfile(root/'firmware/w12/main/native_device_binding.hpp',
                    receiver/'native_device_binding.hpp')
    shutil.copyfile(root/'firmware/w12/legacy/w12_device_profile.hpp',
                    source/'firmware/w12/legacy/w12_device_profile.hpp')
    insert(receiver/'native_g1.cpp', '  const auto device=native_device_binding();',
           '  load_p1_group();corese_group=provision.group;\n  const auto device=native_device_binding();')
    main = runtime/'native_main.cpp'
    insert(main, '  if(!n30_console::init()){v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=CONSOLE_DRIVER\\n");return;}', '')
    insert(main, 'extern "C" void app_main(){',
           'extern "C" void app_main(){\n  if(!n30_console::init() || !ptob_boot(V12_BUILD_ID))return;')
    insert(main, 'CORESE_TARGET version=0.1.36', 'CORESE_TARGET version=0.1.38')
    insert(main, '    last_command={nonce,admitted,ok,"PREPARE_UPDATE"',
           '    if(ok)ptob_setup_prepared();\n    last_command={nonce,admitted,ok,"PREPARE_UPDATE"')
    insert(main, '  }else if(update_gate.latched()){last_command.reason=',
           '''  }else if(!std::strcmp(action,"enter_setup")){
    const bool ok=ptob_setup_request(nonce,admitted,update_gate.stage==v12::UpdateStage::Ready);
    last_command={nonce,admitted,ok,"ENTER_SETUP",ok?"P4_REBOOT":"PREPARE_UPDATE_READY_REQUIRED"};
  }else if(update_gate.latched()){last_command.reason=''')
    insert(main, '    poll_update_drain(now);',
           '    poll_update_drain(now);\n    ptob_setup_poll(micros(),update_gate.stage==v12::UpdateStage::Ready);')
    log = runtime/'bounded_log.cpp'
    insert(log, 'if(ending&&end_offset==end_length){',
           'if(ending&&end_offset==end_length){ptob_setup_frame(current_frame.nonce,current_frame.request_us);')
    log.write_text('#include "boot.h"\n'+log.read_text())
    with (runtime/'live.cmake').open('a') as cmake:
        cmake.write('\ninclude("${PTOB_P1_DIR}/common.cmake")\n')

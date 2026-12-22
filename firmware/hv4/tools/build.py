#!/usr/bin/env python3
"""Heltec V4 RC and GM7 participation. Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import subprocess
import sys

APP = Path(__file__).resolve().parents[1]
REPO = APP.parents[1]
CORE = APP.parent / 'w12'
sys.path[:0] = [str(CORE / 'tools'), str(REPO / 'tools')]
import importlib.util

spec = importlib.util.spec_from_file_location('w12_builder', CORE / 'tools/build.py')
w12 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(w12)
from firmware_artifacts import run_builder

BOARD = 'heltec_wifi_lora_32_v4_s3r2'
GPS = 'l76k_rx39_pps41_en34'
ROUTES = {GPS: 39, 'l76k_rx38_pps41_en34': 38}
ZERO = '0' * 16
FEM = {'v4.2': 42, 'v4.3': 43}
BLE = w12.phase_offsets()
# Read the same policy the controller puts in STATUS and ANNOUNCE.
_priority, = re.findall(r'constexpr uint8_t PrimaryPriority = (\d+);',
                        (APP / 'main/gm7_monitor.hpp').read_text())
PRIMARY_PRIORITY = int(_priority)
if not 128 < PRIMARY_PRIORITY < 254:
    raise ValueError('HV4 must rank after native GNSS and before M-HAT')
LORA_DELAY_NS = 99328000


def validate(device, enrollment, registry, fine, sx1262=None):
    fields = {'board', 'factory_mac', 'device_id', 'label', 'legacy_wire_id'}
    if sx1262:
        fields.add('sx1262')
        if not fine or sx1262 not in FEM or device.get('sx1262') != sx1262:
            raise ValueError('Explicit SX1262 board revision and fine capture required')
    if fine:
        fields.add('fine_rx_gpio')
        if type(device.get('fine_rx_gpio')) is not int or device['fine_rx_gpio'] != 16:
            raise ValueError('Fine capture requires explicit free GPIO16')
    if 'gnss_profile' in device:
        fields.add('gnss_profile')
        if device['gnss_profile'] not in ROUTES:
            raise ValueError('Unknown GNSS route')
    if 'battery' in device:
        fields.add('battery')
        if type(device['battery']) is not bool:
            raise ValueError('Expected boolean battery selection')
    if set(device) != fields or device['board'] != BOARD:
        raise ValueError('Expected HV4 S3R2 device configuration')
    if registry['devices'].get(device['device_id'], {}).get('target') != 'hv4':
        raise ValueError('Missing exact HV4 registry binding')
    return w12.validate_binding(enrollment, device, BOARD)


def sources():
    files = [CORE / name for name in ('dependencies.lock.json', 'tools/build.py',
             'sdkconfig.defaults', 'sdkconfig.g1.defaults', 'sdkconfig.rc7-server.defaults')]
    files.extend([REPO / 'registry/registry.py', REPO / 'tools/firmware_artifacts.py'])
    files.extend(REPO / 'firmware/t096' / name for name in w12.T096_LORA_FILES)
    files.extend(REPO / 'firmware/t096/protocol' / name for name in (
        'gm7_owner.c', 'gm7_owner.h', 'gm7_codec.c', 'gm7_codec.h',
        'gm7_control.c', 'gm7_control.h', 'group_auth.h', 'time_zone.h', 'wire_bytes.h'))
    files.extend([APP / 'CMakeLists.txt', APP / 'sdkconfig.primary.defaults', APP / 'tools/build.py'])
    for folder in (APP / 'main', CORE / 'main', CORE / 'legacy'):
        files.extend(p for p in folder.rglob('*') if p.is_file() and
                     '__pycache__' not in p.parts and p.suffix not in ('.md', '.pyc'))
    return {str(p.relative_to(REPO)): w12.sha(p) for p in files}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('idf', 'out', 'device-config', 'enrollment', 'registry'):
        parser.add_argument('--' + name, type=Path, required=name in ('idf', 'out'))
    parser.add_argument('--commissioning-mac', help='Prepare a candidate for this verified factory MAC')
    parser.add_argument('--offline', choices=['base', 'l76k'])
    parser.add_argument('--listening-percent', type=int, choices=[50, 100], default=100)
    parser.add_argument('--profile', choices=('RC', 'GM'), default='RC')
    parser.add_argument('--estimated-relay', action='store_true')
    parser.add_argument('--fine-clock', action='store_true')
    parser.add_argument('--sx1262', choices=FEM, help='RX only, requires --fine-clock and explicit PCB revision')
    parser.add_argument('--fault-journal', action='store_true',
                        help='Opt in to guarded boot-only fault append on the reviewed coredump partition')
    parser.add_argument('--experimental-primary', action='store_true')
    parser.add_argument('--gm-tx-residual-ns', type=int,
                        help='Replace the experimental GM ADDRESS residual on this commissioned device')
    args = parser.parse_args()
    if args.fault_journal and not (args.experimental_primary and args.commissioning_mac):
        parser.error('Fault append requires an exact commissioning candidate with GM primary enabled')
    if args.experimental_primary and (args.profile != 'GM' or not args.estimated_relay):
        parser.error('Experimental primary needs GM and estimated TX')
    if args.gm_tx_residual_ns is not None and (
            not args.experimental_primary or not args.commissioning_mac or
            not 0 <= args.gm_tx_residual_ns <= 10000):
        parser.error('GM TX residual requires a commissioned primary and 0..10000 ns')
    gm_tx = (BLE['relay_residual_ns'] if args.gm_tx_residual_ns is None
             else args.gm_tx_residual_ns) if args.experimental_primary else None
    gm = args.profile == 'GM'
    if gm and (not args.fine_clock or args.listening_percent != 100):
        parser.error('GM requires BLE100, fine capture')
    if args.sx1262 and not args.fine_clock:
        parser.error('SX1262 RX requires --fine-clock')
    if args.listening_percent == 50 and (args.estimated_relay or args.fine_clock):
        parser.error('BLE50 is client-only, with the default counter')
    os.umask(0o077)
    out, sdk = args.out.resolve(), args.idf.resolve()
    if (out.exists() or REPO / 'artifacts' not in out.parents or
            subprocess.run(['git', '-C', str(REPO), 'check-ignore', '-q', str(out)]).returncode):
        parser.error('Use fresh output under artifacts/')
    private = [args.device_config, args.enrollment, args.registry]
    if args.offline:
        if any(private) or args.commissioning_mac is not None:
            parser.error('Offline builds refuse private inputs')
        device = dict(board=BOARD, device_id=ZERO, factory_mac='00:00:00:00:00:00',
                      legacy_wire_id=1, label='OFFLINE')
        if args.offline == 'l76k':
            device['gnss_profile'] = GPS
            device['battery'] = True
        if args.sx1262:
            device['sx1262'] = args.sx1262
        enrollment = dict(group_id=secrets.token_hex(8), psk=secrets.token_hex(32), key_epoch=1)
        key = bytes.fromhex(enrollment['psk'])
        registry = dict(schema=1, devices={})
    else:
        if not all(private) or any(REPO / 'artifacts' not in p.resolve().parents or
                subprocess.run(['git', '-C', str(REPO), 'check-ignore', '-q', str(p.resolve())]).returncode
                for p in private):
            parser.error('Supply all three ignored inputs under artifacts/')
        device, enrollment = [json.loads(p.read_text()) for p in private[:2]]
        registry = w12.load_registry(args.registry)
        key = validate(device, enrollment, registry, args.fine_clock, args.sx1262)
        if args.commissioning_mac is not None and args.commissioning_mac != device['factory_mac']:
            parser.error('Commissioning MAC must match the enrolled hardware')
    gnss = 'gnss_profile' in device
    if gm and not gnss:
        parser.error('GM requires an explicit GNSS route')
    rx = ROUTES.get(device.get('gnss_profile'), 39)
    battery = device.get('battery', False)
    lock = json.loads((CORE / 'dependencies.lock.json').read_text())
    w12.verify_sdk(sdk, lock)
    local, target = out / 'local', out / 'target'
    local.mkdir(parents=True)
    snapshot = sources()
    for name in snapshot:
        dest = out / 'source' / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(REPO / name, dest)
    for name, data in [('device', device), ('registry', registry), ('enrollment', enrollment)]:
        w12.dump(local / (name + '.json'), data)
    (local / 'ptob_device.h').write_text(w12.device_header(device) +
        (f'#define HV4_GM_TX_RESIDUAL_NS {gm_tx}\n' if gm_tx is not None else '') +
        f'#define HV4_BATTERY {int(battery)}\n' +
        f'#define HV4_FAULT_JOURNAL {int(args.fault_journal)}\n' +
        '#define HV4_OFFLINE ' + str(int(bool(args.offline))) + '\n')
    (local / 'ptob_registry.h').write_text(w12.registry_header(registry))
    (local / 'w12_fine_config.h').write_text(w12.fine_header(device, args.fine_clock))
    (local / 'w12_lora_config.h').write_text(w12.lora_header(device, enrollment, ZERO, bool(args.sx1262)))
    digest = hashlib.sha256(json.dumps([args.profile, args.experimental_primary, gm_tx, args.fault_journal, snapshot, device, registry, args.fine_clock,
        args.estimated_relay, args.listening_percent], sort_keys=True).encode()).hexdigest()
    (local / 'r2-enrollment.h').write_text(
        '/* HV4 ' + digest + ' */\nstatic const r2_group_enrollment provision={{{' +
        ','.join(map(str, key)) + '},UINT64_C(0x' + (enrollment['group_id'] if gm else '0000000000000000') + '),' +
        str(enrollment['key_epoch']) + '},UINT64_C(0x' + device['device_id'] + '),' +
        json.dumps(device['label']) + ',40000};\n')
    revision = w12.git(REPO, 'rev-parse', 'HEAD')
    receipt = dict(schema=1, artifact_class='PTOB_HV4_' + args.profile, profile=args.profile,
        fault_journal=args.fault_journal, gm7_observer=gm, gm7_status=gm, runtime_profiles=["GM", "RC"] if gm else ["RC"], gm7_serving=args.experimental_primary,
        gm7_tx='PROGRAMMED_1M_ADDRESS_ESTIMATE' if args.experimental_primary else 'OFF',
        gm7_priority=PRIMARY_PRIORITY if args.experimental_primary else None, sources=snapshot,
        clock_backend=w12.fine_backend(args.fine_clock), battery=battery, gnss_rx=rx if gnss else None,
        public_commit=revision, source_dirty=bool(w12.git(REPO, 'status', '--porcelain', '--',
        'firmware/hv4', 'firmware/w12', 'registry/registry.py', 'tools/firmware_artifacts.py')),
        binding='OFFLINE_BOOT_BLOCKED' if args.offline else 'FACTORY_MAC',
        device_config_sha256=w12.sha(local / 'device.json'), listening_percent=args.listening_percent,
        estimated_relay=args.estimated_relay, fine_clock=args.fine_clock, installed=False,
        precision='UNQUALIFIED', status='INCOMPLETE',
        phase_offsets_ns=[BLE['receive_ns'], BLE['relay_residual_ns']],
        gm_tx_residual_ns=gm_tx,
        gm_tx_override=args.gm_tx_residual_ns is not None,
        phase_source='W12_PROVISIONAL_RX_AND_RELAY', sx1262=args.sx1262,
        lora_rx=bool(args.sx1262), lora_event_delay_ns=LORA_DELAY_NS if args.sx1262 else None,
        lora_calibration='N30_FIXED500_HEADER_VALID_UNMEASURED_HV4' if args.sx1262 else None,
        watchdog_policy='ALL_MIN5S_STALL5S_FAULT120S_NOTIME720S_RETAIN_V3')
    flags = dict(HV4_PRIMARY=int(args.experimental_primary), HV4_GM=int(gm), HV4_FEM=FEM.get(args.sx1262, 0), HV4_RX=rx, SDKCONFIG=target / 'sdkconfig', V12_SOURCE_REVISION=revision,
        V12_R2_ENROLLMENT_HEADER=local / 'r2-enrollment.h', PTOB_DEVICE_HEADER=local / 'ptob_device.h',
        PTOB_REGISTRY_HEADER=local / 'ptob_registry.h', PTOB_FINE_HEADER=local / 'w12_fine_config.h',
        PTOB_LORA_HEADER=local / 'w12_lora_config.h', V12_R2_G1_LISTENING_PERCENT=args.listening_percent,
        PTOB_W12_FINE_CLOCK=int(args.fine_clock), PTOB_W12_GNSS_INDICATORS=int(gnss),
        V12_R2_RC7_TX_ESTIMATE_LAB=int(args.estimated_relay))
    command = [sys.executable, str(sdk / 'tools/idf.py'), '-C', str(APP), '-B', str(target),
               '-G', 'Ninja' if shutil.which('ninja') else 'Unix Makefiles']
    for name, value in flags.items():
        command.extend(['-D', f'{name}={value}'])
    env = dict(os.environ, IDF_PATH=str(sdk), IDF_COMPONENT_MANAGER='0', IDF_CCACHE_ENABLE='0')
    for k in ('CFLAGS', 'CXXFLAGS', 'CPPFLAGS', 'LDFLAGS', 'EXTRA_COMPONENT_DIRS', 'SDKCONFIG_DEFAULTS'):
        env.pop(k, None)
    try:
        with (out / 'build.log').open('w') as log:
            subprocess.run(command + ['build'], env=env, stdout=log, stderr=subprocess.STDOUT,
                           check=True, timeout=900)
        image = target / 'ptob_hv4.bin'
        w12.verify_sdk(sdk, lock)
        if not 0 < image.stat().st_size <= lock['application_max_bytes'] or snapshot != sources():
            raise ValueError('Application size or source stability check failed')
        config = (target / 'sdkconfig').read_text()
        w12.validate_watchdog_config(receipt, config)
        if 'CONFIG_BT_NIMBLE_NVS_PERSIST=y' in config or 'CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE=y' in config:
            raise ValueError('Unexpected storage configuration')
        commands = json.loads((target / 'compile_commands.json').read_text())
        w12.validate_fine_compilation(receipt, device, commands)
        units = ['native_main.cpp', 'native_g1.cpp', 'display.cpp', 'gnss_pps.cpp', 'power_off.cpp']
        if gm:
            units.extend(['gm7_monitor.cpp', 'gm7_owner.c', 'gm7_control.c', 'gm7_codec.c'])
        if args.sx1262:
            units.extend(['w12_lora_radio.cpp', 'dual_timing.cpp', 'lora_passive_core.c'])
        for unit in units:
            row, = [r for r in commands if r['file'].endswith('/' + unit)]
            tokens = row['command'].split()
            required = ['PTOB_HV4=1', 'W12_COPY_BOARD_PROFILE=4', 'W12_GNSS_W12_POWER=0',
                        f'W12_GNSS_RX_PIN={rx}', 'W12_GNSS_PPS_PIN=41', 'PTOB_W12_SYNC_WATCHDOG=1',
                        'PTOB_W12_BLE_RECOVERY=1', f'W12_GNSS_VERIFIED_INPUTS={int(gnss)}',
                        f'V12_R2_G1_LISTENING_PERCENT={args.listening_percent}']
            if args.sx1262:
                required.extend(['PTOB_W12_LORA_RX=1', 'R2_LORA_FIXED500_EXPERIMENT=1',
                                 f'HV4_FEM={FEM[args.sx1262]}', f'R2_LORA_FIXED500_EVENT_DELAY_NS={LORA_DELAY_NS}'])
            else:
                required.append('V12_LORA_FORCED_OFF=1')
            if any('-D' + f not in tokens for f in required) or any(
                    ('-D' + name + '=1' in tokens) != enabled for name, enabled in
                    [('PTOB_HV4_PRIMARY', args.experimental_primary), ('PTOB_HV4_GM', gm), ('V12_R2_RC7_TX_ESTIMATE_LAB', args.estimated_relay), ('PTOB_W12_FINE_CLOCK', args.fine_clock)]):
                raise ValueError('Incorrect HV4 profile in ' + unit)
        receipt.update(application='target/ptob_hv4.bin', application_sha256=w12.sha(image),
            application_bytes=image.stat().st_size, build_id=(target / 'build_id.txt').read_text().strip(),
            artifacts={str(p.relative_to(out)): w12.sha(p) for p in [*local.iterdir(),
                target / 'sdkconfig', target / 'build_id.txt', target / 'compile_commands.json',
                *target.rglob('*.su'), *target.rglob('*.bin'), target / 'ptob_hv4.elf', target / 'ptob_hv4.map']},
            status='OFFLINE_NOT_FLASHABLE' if args.offline else (
                'COMMISSIONING_CANDIDATE_PHYSICAL_UNKNOWN' if args.commissioning_mac else 'DEVELOPMENT_NOT_FLASHABLE'))
        print(out, receipt['status'], receipt['application_bytes'])
    except BaseException:
        receipt['status'] = 'FAILED'
        raise
    finally:
        w12.dump(out / 'receipt.json', receipt)


if __name__ == '__main__':
    run_builder(main, REPO)

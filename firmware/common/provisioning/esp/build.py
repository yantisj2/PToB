#!/usr/bin/env python3
"""Offline common image for the proposed ESP P1 layout. Never opens a port."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import hashlib
import json
import os
import re
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
sys.path.insert(0, str(ROOT / 'tools'))
import firmware_artifacts as storage
from ptobctl.esp_migration import configuration_start
sys.path.insert(0, str(HERE.parent))
from codec import projection


LARGE = ('ss3', 'corese', 'twatch')


def source_digest():
    paths = ['firmware/' + part for part in (
        'n30', 'w12', 'hv4', 'ss3', 'corese', 'twatch', 'common/provisioning', 't096/include', 't096/src', 't096/protocol')]
    names = subprocess.check_output(['git', 'ls-files', '--cached', '--others',
                                     '--exclude-standard', '-z', '--', *paths], cwd=ROOT)
    files = {os.fsdecode(n): storage.digest(ROOT/os.fsdecode(n))
             for n in sorted(names.split(b'\0')) if n and (ROOT/os.fsdecode(n)).is_file()
             and not n.endswith(b'.md')}
    return hashlib.sha256(json.dumps(files, sort_keys=True).encode()).hexdigest()


def inspect(out, board, app, table, source, dual=False):
    size = (out/app).stat().st_size
    capacity = 0x200000 if board in LARGE else 0x140000 if dual else 0x100000
    if not 0 < size <= capacity or source_digest() != source:
        raise ValueError('Application exceeds partition or source changed during build')
    cfg = (out/'target/sdkconfig').read_text().splitlines()
    for key in ('PARTITION_TABLE_CUSTOM', 'LIBC_STDIN_LINE_ENDING_LF', 'LIBC_STDOUT_LINE_ENDING_LF'):
        if f'CONFIG_{key}=y' not in cfg:
            raise ValueError('Unexpected effective configuration for '+key)
    row = dict(board=board, layout='TWATCH_OTA_P1' if board == 'twatch' else 'HV4_OTA_P1' if board == 'hv4' else 'N30_OTA_P1' if board=='n30' else board.upper()+'_FACTORY_P1', file=app, sha256=storage.digest(out/app),
               size_bytes=size, load_address=0x10000, application_end_exclusive=0x10000+capacity,
               required_partition_table_sha256=storage.digest(out/table), runtime_modes=['GM', 'RC'] if dual else ['RC'])
    row.update(slot='factory' if board in ('w12', 'ss3', 'corese') else 'app0', preserve_partition_table=True,
               configuration_address=configuration_start(board),
               configuration_bytes=0x6000, full_erase_allowed=False)
    table_bytes = (out/table).read_bytes()
    if len(table_bytes) != 3072:
        raise ValueError('Unexpected partition table length')
    row['required_partition_sector_sha256'] = hashlib.sha256(table_bytes.ljust(4096, b'\xff')).hexdigest()
    identity = ((out/'target/build_id.txt').read_text().strip() if board == 'hv4' else
                json.loads((out/'target/v12_build_identity.json').read_text())['build_id'])
    if not re.fullmatch('[0-9a-f]{64}', identity) or identity.encode() not in (out/app).read_bytes():
        raise ValueError('Missing P4 build identity in application')
    binary = (out/app).read_bytes()
    if not all(marker in binary for marker in (b'enter_setup', b'P4_REBOOT', b'prepare_update',
                                                b'W12_R2_STATUS', b' client_identity=', b' rx_fault=')):
        raise ValueError('Missing V3 setup or status capability')
    row.update(build_id=identity, setup_entry='enter_setup', version=json.loads((out/'target/project_description.json').read_text())['project_version'])
    manifest = dict(format=1, setup='P4', provisioning='P1', status='development-not-flashable',
                    release_approved=False, supported_upgrades=[], supported_downgrades=[],
                    source_sha256=source, images=[row])
    (out/'manifest.json').write_text(json.dumps(manifest, indent=2)+'\n')


def bind_upgrade(out, board, current, registry, revision):
    """Scope a commissioning build to a verified P1 predecessor. No migration."""
    catalog = json.loads(current.read_text())
    proof = json.loads(Path(catalog['installation_receipt']).read_text())
    cfg = catalog['configuration']
    mac = catalog['factory_mac']
    factory = int(mac.replace(':', ''), 16)
    manifest = json.loads((out/'manifest.json').read_text())
    image, = manifest['images']
    table = (out/'target/partition_table/partition-table.bin').read_bytes()
    sector = hashlib.sha256(table.ljust(4096, b'\xff')).hexdigest()
    if (len(table) != 3072 or sector != catalog['partition_table_sha256']
            or proof['table_sha256'] != sector or proof['factory'] != mac
            or proof['configuration_address'] != image['configuration_address']
            or cfg != proof['configuration'] or cfg['target'] != board
            or cfg['silicon'] != f'{factory:016x}' or cfg['storage'] != 3 or cfg['map_state'] != 3
            or (board == 'n30' and cfg['prefs_state'] != 3)
            or catalog['alias'] != projection(registry).get(factory)
            or proof['alias'] != catalog['alias']):
        raise ValueError('Expected same device, current registry and installed P1 layout')
    if (not all(proof[k] is True for k in ('bytes_verified', 'application_readback_performed',
                                          'configuration_preserved', 'closed', 'released'))
            or catalog['installed'] is not True or catalog['resources_released'] is not True
            or proof['protected_before_sha256'] != proof['protected_after_sha256']
            or storage.digest(Path(catalog['application'])) != catalog['sha256']
            or proof['actual_application_sha256'] != catalog['sha256']
            or storage.digest(Path(catalog['recovery_image'])) != proof['recovery_sha256']
            or catalog['recovery_image_sha256'] != proof['recovery_sha256']):
        raise ValueError('Missing readback or recovery evidence')
    if (subprocess.check_output(['git','status','--porcelain'], cwd=ROOT)
            or subprocess.check_output(['git','rev-parse','HEAD'], cwd=ROOT, text=True).strip() != revision):
        raise ValueError('Commissioning requires an unchanged clean revision')
    manifest.update(status='commissioning-candidate', supported_upgrades=[catalog['sha256']],
                    registry_sha256=storage.digest(registry), factory_mac=mac,
                    configuration_sha256=proof['configuration_sha256'],
                    recovery_sha256=proof['recovery_sha256'], predecessor_build=catalog['build_id'])
    (out/'manifest.json').write_text(json.dumps(manifest, indent=2)+'\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('board', choices=['n30', 'w12', 'hv4', *LARGE])
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--radiolib', type=Path)
    parser.add_argument('--standard-ble', action='store_true',
                        help='BLE100 RC receiver without RC9, estimated TX or LoRa')
    parser.add_argument('--name-map', type=Path, help='Registry snapshot for unified setup')
    parser.add_argument('--p1-upgrade-from', type=Path,
                        help='Verified installed P1 catalog for exact-device lab commissioning')
    parser.add_argument('--public-review', action='store_true',
                        help='Build a clean common RC application with no device or registry inputs')
    parser.add_argument('--hv4-gm-v43', action='store_true',
                        help='Dual-role S3R2, L76K RX39, battery, V4.3 SX1262 and fault journal')
    parser.add_argument('--corese-deps', type=Path, help='Pinned M5GFX and M5Unified parent')
    parser.add_argument('--mr-observer', action='store_true',
                        help='Bench only. Park BLE at boot and default an unspecified receiver to MR')
    parser.add_argument('--hv4-mr-delay-ns', type=int,
                        help='Frozen HTV4 TX-to-HeaderValid delay for an isolated MR observer')
    parser.add_argument('--hv4-sr-delay-ns', type=int,
                        help='Measured SR delay for the isolated HTV4 observer')
    parser.add_argument('--w12-l76k', action='store_true',
                        help='W12 MR observer only, verified L76K RX39 and PPS41')
    parser.add_argument('--w12-mr-delay-ns', type=int,
                        help='Frozen PPS fit and recent-rate trial for the L76K MR observer')
    parser.add_argument('--w12-auto-scan', action='store_true',
                        help='Keep automatic LoRa discovery on the W12 L76K bench observer')
    parser.add_argument('--w12-hf-delay-ns', type=int,
                        help='Frozen HF PPS fit for an auto-scanning W12 observer')
    args = parser.parse_args()
    hf_delay = args.w12_hf_delay_ns
    if hf_delay is not None and (not args.w12_auto_scan or not 1 <= hf_delay < (1 << 30) - 1_000_000_002):
        parser.error('--w12-hf-delay-ns requires --w12-auto-scan and 1..73741821 ns')
    if args.w12_auto_scan and not args.w12_l76k:
        parser.error('--w12-auto-scan requires --w12-l76k')
    pinned = args.mr_observer and not args.w12_auto_scan
    w12_delay = args.w12_mr_delay_ns
    if w12_delay is not None and (not args.w12_l76k or not 1 <= w12_delay < 500000000):
        parser.error('--w12-mr-delay-ns requires --w12-l76k and 1..499999999 ns')
    if args.w12_l76k and (args.board != 'w12' or not args.mr_observer):
        parser.error('--w12-l76k requires a W12 MR observer')
    sr_delay = args.hv4_sr_delay_ns
    if sr_delay is not None and (not args.hv4_gm_v43 or not args.mr_observer or not 1 <= sr_delay <= 1000000000):
        parser.error('--hv4-sr-delay-ns requires --hv4-gm-v43 --mr-observer and 1..1000000000 ns')
    delay = args.hv4_mr_delay_ns
    if delay is not None and (not args.hv4_gm_v43 or not args.mr_observer or not 1 <= delay <= 1000000000):
        parser.error('--hv4-mr-delay-ns requires --hv4-gm-v43 --mr-observer and 1..1000000000 ns')
    profiles = args.hv4_gm_v43 or args.board == 'twatch' or (
        args.board in ('n30', 'w12') and not args.standard_ble)
    if args.mr_observer and (not profiles or args.board == 'twatch' or args.public_review):
        parser.error('MR observer requires a private W12 dual, N30 dual or HV4 V4.3 build')
    large = args.board in LARGE
    if large and any((args.standard_ble, args.name_map, args.radiolib, args.p1_upgrade_from)):
        parser.error('Use the common board profile without individual device or radio options')
    if bool(args.corese_deps) != (args.board == 'corese'):
        parser.error('--corese-deps is required only for CoreS3-SE')
    dual = args.hv4_gm_v43
    if dual and (args.board != 'hv4' or args.standard_ble or args.radiolib or args.name_map or args.p1_upgrade_from):
        parser.error('HV4 dual role requires the common V4.3 profile without other inputs')
    if args.public_review and (args.name_map or args.p1_upgrade_from):
        parser.error('Public review excludes registry and device inputs')
    if args.public_review and subprocess.check_output(['git','status','--porcelain'], cwd=ROOT):
        parser.error('Public review requires a clean revision')
    if args.p1_upgrade_from and (not args.standard_ble or
            subprocess.check_output(['git','status','--porcelain'], cwd=ROOT)):
        parser.error('P1 upgrades require a clean Standard BLE build')
    standard = args.standard_ble
    if args.board == 'hv4' and not (standard or dual):
        parser.error('HV4 common images require Standard BLE RC')
    if standard and not (args.name_map or args.public_review):
        parser.error('Standard BLE requires --name-map')
    if args.name_map:
        registry = args.name_map.read_bytes()
        map_rows = projection(args.name_map)
        if not map_rows:
            parser.error('Empty deployment registry')
    if standard and args.radiolib:
        parser.error('Standard BLE excludes RadioLib')
    out = args.out.resolve()
    board = args.board
    target = out / 'target'
    table_csv = HERE / ('partitions.csv' if board == 'w12' else board+'.csv')
    sdk = Path(os.environ['IDF_PATH']).resolve()
    if ROOT / 'artifacts' / 'local' not in out.parents:
        parser.error('Use a fresh directory under artifacts/local/')
    if board != 'w12' and args.radiolib:
        parser.error('RadioLib applies only to W12')
    if board == 'w12' and not standard and not args.radiolib:
        parser.error('W12 requires --radiolib pointing to RadioLib 7.8.1')
    lock = json.loads((ROOT/'firmware'/('w12' if board in ('hv4', 'corese', 'twatch') else board)/'dependencies.lock.json').read_text())
    for path, key in [(sdk, 'esp_idf')] + ([(args.radiolib, 'radiolib')] if args.radiolib else []):
        if (subprocess.check_output(['git','rev-parse','HEAD'], cwd=path, text=True).strip() != lock[key]['commit']
                or subprocess.check_output(['git','status','--porcelain'], cwd=path)):
            parser.error('The build requires a clean pinned '+key+' checkout')
    source = source_digest()
    revision = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip()
    options = dict(SDKCONFIG=target/'sdkconfig', PTOB_ESP_P1='ON', V12_SOURCE_REVISION=revision,
                   V12_R2_ENROLLMENT_HEADER=HERE/'enrollment.h', PTOB_DEVICE_HEADER=HERE/'device.h',
                   PTOB_REGISTRY_HEADER=HERE/'registry.h', PTOB_FINE_HEADER=HERE/'fine.h',
                   PTOB_LORA_HEADER=HERE/'lora.h', V12_R2_RC7_TX_ESTIMATE_LAB='ON',
                   V12_R2_G1_LISTENING_PERCENT='100', CCACHE_ENABLE='OFF')
    if dual and not args.mr_observer:
        # Common V4.3 RX corrections are unqualified bench estimates.
        delay, sr_delay = 51364102, 12815984
        options.update(PTOB_HV4_MR_DELAY_NS=delay, PTOB_HV4_SR_DELAY_NS=sr_delay)
    if args.mr_observer:
        options.update(PTOB_MR_OBSERVER='ON')
        if delay is not None:
            options.update(PTOB_HV4_MR_DELAY_NS=delay)
        if sr_delay is not None:
            options.update(PTOB_HV4_SR_DELAY_NS=sr_delay)
    if board == 'hv4':
        options.update(HV4_RX=39, HV4_GM='OFF', HV4_PRIMARY='OFF', HV4_FEM=0,
                       PTOB_W12_GNSS_INDICATORS='OFF')
    if large:
        options.update(V12_R2_RC7_TX_ESTIMATE_LAB='OFF')
        if board == 'twatch':
            options.update(PTOB_DUAL_CLOCK_HEADER=HERE/'watch_clock.h')
    elif dual:
        options.update(HV4_GM='ON', HV4_PRIMARY='ON', HV4_FEM=43,
                       PTOB_W12_GNSS_INDICATORS='ON', PTOB_W12_FINE_CLOCK='ON', PTOB_RC9='OFF')
    elif standard:
        options.update(V12_R2_RC7_TX_ESTIMATE_LAB='OFF')
        if board == 'n30':
            options.update(PTOB_N30_STANDARD_BLE='ON', PTOB_N30_DEFERRED_FOLLOWUPS='OFF',
                           PTOB_N30_CARRIER_TRACE='off')
        else:
            options.update(PTOB_W12_FINE_CLOCK='ON', PTOB_W12_LORA_RX='OFF', PTOB_RC9='OFF')
    elif board == 'n30':
        options.update(PTOB_N30_DEFERRED_FOLLOWUPS='ON', PTOB_N30_CARRIER_TRACE='rx')
    else:
        options.update(PTOB_W12_FINE_CLOCK='ON', PTOB_W12_LORA_RX='ON', PTOB_RC9='ON',
                       PTOB_RADIOLIB=args.radiolib.resolve())
    if args.w12_l76k:
        options.update(PTOB_W12_GNSS_INDICATORS='ON', PTOB_RC9='OFF', V12_R2_RC7_TX_ESTIMATE_LAB='OFF')
    if args.w12_auto_scan:
        options.update(PTOB_W12_SHADOW_SCAN='ON')
    if hf_delay:
        options.update(PTOB_W12_HF_DELAY_NS=hf_delay)
    if w12_delay:
        options.update(PTOB_W12_MR_DELAY_NS=w12_delay)
    # Independently check the CMake defaults against every profile unit.
    if board == 'w12' and profiles:
        w12_delay = w12_delay or 50424581
        hf_delay = hf_delay or 1704274
    project = ROOT/'firmware'/board
    if board == 'corese':
        project = out/'source/firmware/corese'
        options.update(CORESE_LIVE='ON', CORESE_DEPENDENCIES=args.corese_deps.resolve(),
                       PTOB_P1_DIR=HERE, CORESE_SOURCE_SHA=source, CORESE_RUNTIME=out/'runtime')
    command = [sys.executable, str(sdk/'tools/idf.py'), '-C', str(project),
               '-B', str(target), '-G', 'Unix Makefiles']
    for key, value in options.items():
        command.extend(['-D', f'{key}={value}'])
    env = dict(os.environ, IDF_COMPONENT_MANAGER='0', IDF_CCACHE_ENABLE='0')
    for key in ('CFLAGS','CXXFLAGS','CPPFLAGS','LDFLAGS','EXTRA_COMPONENT_DIRS','SDKCONFIG_DEFAULTS'):
        env.pop(key, None)
    out.mkdir(parents=True)
    receipt = dict(artifact_class=f'PTOB_{board.upper()}_RC', common_image=True, profile='RC',
                   public_review=args.public_review, runtime_modes=['RC'], enrollment_mode='RUNTIME_STORAGE_V1', source_dirty=bool(subprocess.check_output(['git','status','--porcelain'], cwd=ROOT)),
                   public_commit=revision, source_sha256=source, estimated_relay=not standard,
                   fine_clock=True, rc9=not standard, lora_rx=not standard, standard_ble=standard,
                   listening_percent=100, status='FAILED')
    if args.w12_l76k:
        receipt.update(gnss_rx=39, gnss_pps=41, rc9=False, estimated_relay=False)
    if profiles:
        sr_fit = 12810398 if board == 'twatch' else None
        w12_sr = 12580494 if board == 'w12' else None
        lr_delay = 100678680 if board == 'w12' else 102500000
        lr_trim = 20000 if board == 'w12' else 0
        receipt.update(lora_schedules=[12, 9, 10, 11], lora_profiles=dict(
                           wire=3, default='configured' if pinned else 'AUTO',
                           scan=[] if pinned else ['HF', 'SR', 'MR', 'LR'],
                           LR=dict(schedule=12, sf=8, cr=5, bw_hz=62500, pair_s=30, meta_s=180,
                                    meta_bw_hz=500000, meta_sf=11, meta_cr=8, rx_delay_ns=lr_delay,
                                    hop_trim_hz=lr_trim,
                                    calibration=('LR2021_PPS_FIT_UNQUALIFIED' if lr_trim else
                                                 'HEADER_PRIOR_UNQUALIFIED')),
                           MR=dict(schedule=9, sf=10, pair_s=15, meta_s=360),
                           HF=dict(schedule=11, sf=5, cr=7, pair_s=1, meta_s=60,
                                   rx_delay_ns=1763830 if board in ('hv4', 'twatch') else hf_delay or 1680000,
                                   calibration=('HV4_PRIOR_UNQUALIFIED' if board=='twatch' else
                                                'SX1262_PPS_FIT_UNQUALIFIED' if board=='hv4' else
                                                'LR2021_PPS_FIT_UNQUALIFIED' if hf_delay else 'SYMBOL_PRIOR_UNQUALIFIED')),
                           SR=dict(schedule=10, sf=8, pair_s=5, meta_s=180)),
                       sr_delay_ns=w12_sr or sr_fit or sr_delay or 12416000,
                       sr_calibration=('PPS_FIT_UNQUALIFIED' if w12_sr else
                                       'BLE_FIT_UNQUALIFIED' if sr_fit else
                                       'PPS_FIT_UNQUALIFIED' if sr_delay else 'ENGINEERING_UNVERIFIED'),
                       lora_tx=False, mr_observer=args.mr_observer,
                       ble_parked_at_boot=args.mr_observer, mr_delay_ns=delay or w12_delay or 49664000,
                       mr_calibration='PPS_FIT_UNQUALIFIED' if delay or w12_delay else 'ENGINEERING_UNVERIFIED')
        if w12_delay:
            receipt.update(mr_estimator='W12_MR_CHIP_TRIAL',
                           sr_estimator='W12_SR_QUADRATIC_7',
                           lr_estimator='W12_LR_CHIP_QUADRATIC_6',
                           direct_rate_schedules=[9, 10, 11, 12])
            receipt['lora_profiles']['SR'].update(rx_delay_ns=w12_sr,
                                                  calibration='LR2021_PPS_FIT_UNQUALIFIED')
            receipt['lora_profiles']['MR'].update(rx_delay_ns=w12_delay,
                                                  calibration='LR2021_PPS_FIT_UNQUALIFIED')
    if dual:
        receipt.update(artifact_class='PTOB_HV4_GM', profile='GM', runtime_modes=['GM', 'RC'],
                       boot_mode='P1_ENROLLMENT', rc9=False, gm7_serving=True, gm_tx_residual_ns=4090,
                       gnss_rx=39, battery=True, sx1262='v4.3', fault_journal=True)
    if large:
        receipt.update(estimated_relay=False, rc9=board == 'twatch', lora_rx=board == 'twatch',
                       fine_clock=board == 'corese', common_board_profile=True)
        if board == 'corese':
            receipt['artifact_class'] = 'CORESE_LIVE_CLIENT'
    try:
        if board == 'corese':
            from corese import prepare_common
            prepare_common(ROOT, out, args.corese_deps.resolve())
        target.mkdir()
        (target/'sdkconfig').write_text('CONFIG_PARTITION_TABLE_CUSTOM=y\n'
            f'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="{table_csv}"\n'
            'CONFIG_LIBC_STDOUT_LINE_ENDING_LF=y\nCONFIG_LIBC_STDIN_LINE_ENDING_LF=y\n')
        with (out/'build.log').open('w') as log:
            subprocess.run(command+['build'], env=env, stdout=log, stderr=subprocess.STDOUT, check=True)
        app = f'target/ptob_{board}.bin'
        table = 'target/partition_table/partition-table.bin'
        subprocess.run([sys.executable, sdk/'components/partition_table/gen_esp32part.py',
                        table_csv, out/'expected.bin'], check=True)
        if (out/table).read_bytes() != (out/'expected.bin').read_bytes():
            raise ValueError('Unexpected partition table')
        inspect(out, board, app, table, source, dual)
        if profiles:
            rows = json.loads((target/'compile_commands.json').read_text())
            for unit in ('native_main.cpp', 'native_g1.cpp', 'lora_passive.c', 'lora_passive_core.c',
                         'lora_core.c', 'store.c', 'w12_lora_radio.cpp' if dual or board == 'w12' else 'native_lora.cpp'):
                selected = [r for r in rows if Path(r['file']).name == unit]
                if len(selected) != 1:
                    raise ValueError('Missing LoRa profile source '+unit)
                flags = selected[0]['command'].split()
                if board == 'w12' and not args.w12_l76k and not all(f in flags for f in (
                        '-DW12_GNSS_VERIFIED_INPUTS=0', '-DW12_COPY_BOARD_PROFILE=2',
                        '-DPTOB_RC9=1', '-DV12_R2_RC7_TX_ESTIMATE_LAB=1')):
                    raise ValueError('Unexpected W12 base hardware or service configuration for '+unit)
                if args.w12_l76k and not all(f in flags for f in (
                        '-DW12_GNSS_VERIFIED_INPUTS=1', '-DW12_GNSS_RX_PIN=39',
                        '-DW12_GNSS_PPS_PIN=41', '-DW12_COPY_BOARD_PROFILE=12')):
                    raise ValueError('Missing W12 L76K route for '+unit)
                if ('-DPTOB_W12_SHADOW_SCAN=1' in flags) != args.w12_auto_scan:
                    raise ValueError('Incorrect observer discovery policy for '+unit)
                hf_flags = [f for f in flags if f.startswith('-DPTOB_W12_HF_DELAY_NS=')]
                if hf_flags != ([f'-DPTOB_W12_HF_DELAY_NS={hf_delay}'] if hf_delay else []):
                    raise ValueError('Incorrect W12 HF delay for '+unit)
                mr_flags = [f for f in flags if f.startswith('-DPTOB_W12_MR_DELAY_NS=')]
                if mr_flags != ([f'-DPTOB_W12_MR_DELAY_NS={w12_delay}'] if w12_delay else []):
                    raise ValueError('Incorrect W12 MR delay for '+unit)
                sr_flags = [f for f in flags if f.startswith('-DPTOB_W12_SR_DELAY_NS=')]
                if sr_flags != ([f'-DPTOB_W12_SR_DELAY_NS={w12_sr}'] if w12_sr else []):
                    raise ValueError('Incorrect W12 SR delay for '+unit)
                actual_fit = [flag for flag in flags if flag.startswith('-DPTOB_SR_BLE_FIT_NS=')]
                if actual_fit != ([f'-DPTOB_SR_BLE_FIT_NS={sr_fit}'] if sr_fit else []):
                    raise ValueError('Incorrect SR receiver fit for '+unit)
                for name, value in (('MR', delay), ('SR', sr_delay)):
                    prefix = f'-DPTOB_HV4_{name}_DELAY_NS='
                    delays = [f for f in flags if f.startswith(prefix)]
                    if delays != ([prefix+str(value)] if value else []):
                        raise ValueError(f'Incorrect HTV4 {name} delay for '+unit)
                if ('-DR2_LORA_LR62=1' not in flags or
                        [f for f in flags if f.startswith('-DR2_LORA_FIXED500_EVENT_DELAY_NS=')]
                        != [f'-DR2_LORA_FIXED500_EVENT_DELAY_NS={lr_delay}'] or
                        [f for f in flags if f.startswith('-DPTOB_W12_LR_TRIM_HZ=')]
                        != ([f'-DPTOB_W12_LR_TRIM_HZ={lr_trim}'] if lr_trim else [])):
                    raise ValueError('Incorrect LR receiver profile for '+unit)
                if ('-DR2_LORA_DUAL_PROFILE=1' not in flags or '-DPTOB_ESP_LORA_PROFILES=1' not in flags
                        or ('-DPTOB_MR_OBSERVER=1' in flags) != args.mr_observer):
                    raise ValueError('Incorrect LoRa profile configuration for '+unit)
        if dual:
            rows = json.loads((target/'compile_commands.json').read_text())
            for unit in ('native_main.cpp', 'native_g1.cpp', 'boot.c', 'store.c', 'gm7_monitor.cpp'):
                selected = [r for r in rows if Path(r['file']).name == unit]
                if len(selected) != 1 or not all('-D'+f in selected[0]['command'].split() for f in (
                        'PTOB_ESP_P1=1', 'PTOB_HV4_GM=1', 'PTOB_HV4_PRIMARY=1', 'HV4_FEM=43',
                        'W12_GNSS_VERIFIED_INPUTS=1', 'PTOB_W12_FINE_CLOCK=1',
                        'V12_R2_RC7_TX_ESTIMATE_LAB=1', 'V12_R2_G1_LISTENING_PERCENT=100')):
                    raise ValueError('Missing dual role configuration for '+unit)
        if large:
            rows = json.loads((target/'compile_commands.json').read_text())
            for unit in ('native_main.cpp','native_g1.cpp','boot.c','esp_store.c'):
                selected = [r for r in rows if Path(r['file']).name == unit]
                if len(selected) != 1 or not all(flag in selected[0]['command'].split()
                        for flag in ('-DPTOB_ESP_P1=1', '-DPTOB_'+board.upper()+'=1')):
                    raise ValueError('Missing P1 boot integration for '+unit)
        if standard:
            rows = json.loads((target/'compile_commands.json').read_text())
            for row in rows:
                unit = Path(row['file']).name
                # W12 native_lora.cpp is the forced-off implementation only.
                if unit == 'native_lora.cpp' and (board == 'n30' or
                        '-DV12_LORA_FORCED_OFF=1' not in row['command'].split()):
                    raise ValueError('Unexpected LoRa worker')
                if unit in ('rc9.cpp', 'w12_lora_radio.cpp', 'lora_core.c', 'lora_passive.c'):
                    raise ValueError('Excluded radio source in Standard BLE')
                if any('-D'+flag in row['command'] for flag in (
                        'PTOB_HV4_GM', 'PTOB_HV4_PRIMARY', 'W12_GNSS_VERIFIED_INPUTS=1',
                        'PTOB_RC9', 'PTOB_N30_RC9_SERVER', 'V12_R2_RC7_TX_ESTIMATE_LAB',
                        'PTOB_W12_LORA_RX', 'PTOB_N30_LORA_RX_ONLY')):
                    raise ValueError('Excluded radio flag in Standard BLE')
            for unit in ('native_main.cpp', 'native_g1.cpp'):
                selected = [r for r in rows if Path(r['file']).name == unit]
                if len(selected) != 1 or not all(f in selected[0]['command'].split() for f in (
                        '-DPTOB_ESP_P1=1', '-DV12_LORA_FORCED_OFF=1',
                        '-DV12_R2_G1_LISTENING_PERCENT=100')):
                    raise ValueError('Missing Standard BLE configuration for '+unit)
                if board == 'hv4' and not all(f in selected[0]['command'].split() for f in (
                        '-DPTOB_HV4=1', '-DW12_GNSS_VERIFIED_INPUTS=0', '-DPTOB_W12_FINE_CLOCK=1')):
                    raise ValueError('Missing HV4 RC configuration for '+unit)
        names = [app, table, 'target/compile_commands.json', 'manifest.json', 'target/sdkconfig', 'target/build_id.txt' if board == 'hv4' else 'target/v12_build_identity.json',
                 f'target/ptob_{board}.elf', 'build.log']
        if args.name_map:
            snapshot = out/'registry.json'
            snapshot.write_bytes(registry)
            if args.name_map.read_bytes() != registry or projection(snapshot) != map_rows:
                raise ValueError('Registry changed during build')
            receipt.update(registry_sha256=storage.digest(snapshot), registry_entries=len(map_rows))
            names.append('registry.json')
        if args.p1_upgrade_from:
            bind_upgrade(out, board, args.p1_upgrade_from, snapshot, revision)
            receipt['commissioning'] = True
        status = 'BUILD_COMPLETE_PHYSICAL_UNKNOWN' if args.p1_upgrade_from else 'DEVELOPMENT_NOT_FLASHABLE'
        if args.public_review:
            if (receipt['source_dirty'] or subprocess.check_output(['git','status','--porcelain'], cwd=ROOT)
                    or subprocess.check_output(['git','rev-parse','HEAD'], cwd=ROOT, text=True).strip() != revision):
                raise ValueError('Public review requires an unchanged clean revision')
            path = out/'manifest.json'
            manifest = json.loads(path.read_text())
            manifest.update(status='public-review-only', public_commit=revision)
            path.write_text(json.dumps(manifest, indent=2)+'\n')
            status = 'PUBLIC_REVIEW_ONLY'
        receipt.update(application=app, artifacts={n:storage.digest(out/n) for n in names},
                       status=status)
    finally:
        (out/'receipt.json').write_text(json.dumps(receipt, indent=2)+'\n')


if __name__ == '__main__':
    storage.run_builder(main, ROOT)

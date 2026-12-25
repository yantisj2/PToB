#!/usr/bin/env python3
"""Build RC7 (GM/RC), DC GNSS/USB or PC awake-only images without hardware access.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

APP = Path(__file__).resolve().parents[1]
REPO = APP.parents[1]
sys.path.insert(0, str(REPO/'registry'))
sys.path.insert(0, str(APP/'tools'))
from registry import load as load_registry, header as registry_header
import ht1_inputs
from fixed500 import event_delay_ns, profiles as radio_profiles
from ble_channels import channel_map
import ht1_map_asset
import pack_time_zone

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def git(path, *args):
    return subprocess.check_output(['git', '-C', str(path), *args], text=True).strip()

def write(path, value):
    path.write_text(json.dumps(value, indent=2, sort_keys=True) + '\n')

def source_files():
    return sorted(p for p in APP.rglob('*') if p.is_file() and
                  '__pycache__' not in p.parts and p.suffix != '.pyc')

def lora_binding(value, profile, registry, target="t096"):
    """Explicit configuration grants TX; display aliases never grant it."""
    if value is None:
        return '0000000000000000'
    if profile not in ('GM', 'RC'):
        raise ValueError('LoRa binding is only supported by normal GM/RC images')
    if not re.fullmatch('[0-9a-f]{16}', value) or not int(value, 16):
        raise ValueError('LoRa transmitter requires a canonical nonzero 64-bit factory ID')
    entry = registry['devices'].get(value)
    allowed_targets = ('ht1', 't096') if target == 'ht1' else ('t096',)
    if entry is None or entry['target'] not in allowed_targets:
        raise ValueError('Configured LoRa transmitter must have explicit board metadata')
    return value

def private_binding(enrollment_sha, transmitter):
    if transmitter == '0000000000000000':
        return enrollment_sha
    return hashlib.sha256((enrollment_sha+':lora-tx:'+transmitter).encode()).hexdigest()

def time_zone_config(mode, zone, offset, gm7):
    if not gm7:
        if any(v is not None for v in (mode,zone,offset)):
            raise ValueError('TZ configuration requires the normal GM7/RC image')
        return None
    mode = mode or 'auto'
    if mode == 'auto' and (zone is not None or offset is not None):
        raise ValueError('Automatic TZ does not take manual values')
    if mode == 'manual-zone' and (zone is None or offset is not None):
        raise ValueError('Manual zone requires only --tz-id')
    if mode == 'manual-offset' and (zone is None or offset is None):
        raise ValueError('Manual offset requires both --tz-id and --tz-offset-min')
    if zone is not None and not 1 <= zone <= 65535:
        raise ValueError('Invalid nonzero public TZ ID')
    if offset is not None and (not -840 <= offset <= 840 or (zone == 1 and offset != 0)):
        raise ValueError('Invalid TZ offset')
    manifest = json.loads((APP/'data/manifest.json').read_text())
    if mode == 'manual-zone' and zone not in {r['id'] for r in manifest['zones']}:
        raise ValueError('Manual zone ID is absent from the selected database')
    return dict(mode=mode,mode_number={'manual-offset':0,'manual-zone':1,'auto':2}[mode],
                id=zone or 2,offset_min=offset if offset is not None else -300,
                database_version=manifest['sources']['tzdb'], **pack_time_zone.generate())

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--target', choices=['t096', 'ht1'], default='t096')
    parser.add_argument('--ht1-compass-offset', type=int, nargs=3)
    parser.add_argument('--ht1-minimap', type=Path, help='Offline HT1 map asset')
    parser.add_argument('--ble-tx-dbm', type=int, choices=(0, 4, 8),
                        help='Optional controller TX setting in dBm for BLE link tests')
    parser.add_argument('--rc-diversity', action='store_true',
                        help='Isolated RC cohort with 32 Hz relay trains on SID 15')
    parser.add_argument('--ble-channel-map', type=channel_map, help='Optional five-byte BLE host classification in HCI order')
    parser.add_argument('--ht1-saver-trial', action='store_true', help='Use shortened HT1 screensaver timers')
    parser.add_argument('--timing-checkpoint', action='store_true', help='Enable the commissioned T096 diagnostic flash page')
    parser.add_argument('--deps', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--enrollment', type=Path)
    parser.add_argument('--device-config', type=Path)
    parser.add_argument('--profile', choices=['GM', 'RC', 'DC', 'PC'])
    parser.add_argument('--prefer-rc1', action='store_true', help='Prefer locally discovered RC1 when choosing among relay parents')
    parser.add_argument('--pc-parent', help='Exact direct-GM identity, or auto for authenticated direct-GM discovery')
    parser.add_argument('--registry', type=Path)
    parser.add_argument('--lora-boot-tx', action='store_true', help='Explicit GM passive-slow local TX boot default; preserves mesh priority and source admission')
    parser.add_argument('--lora-boot-rx', action='store_true', help='Boot passive slow in RX even on designated TX; manual TX remains available')
    parser.add_argument('--lora-transmitter-factory', help='Explicit normal-image sole LoRa TX factory ID; absent disables LoRa')
    parser.add_argument('--lora-passive-fast', action='store_true', help='Default-off RAM_LAB_4_12 image; explicit per-boot console selection required')
    parser.add_argument('--lora-tx-diagnostic', action='store_true', help='Finite default-off non-timing PHY TX test; requires GM passive-fast and own exact factory')
    parser.add_argument('--lora-bw-experiment', action='store_true', help='Finite default-off SF7 bandwidth ABBA characterization; select one passive schedule')
    parser.add_argument('--lora-fixed500-experiment', action='store_true', help='Standard LoRa LR/MR/SR at 922.4 MHz, BW500, CR4/8')
    parser.add_argument('--lora-fixed500-event-delay-ns', type=int, help='Override board Fixed500 RX correction for calibration (0 disables)')
    parser.add_argument('--lora-passive-slow', action='store_true', help='Production30/120/300 schedule; normal GM/RC boot with RX on')
    parser.add_argument('--lora-backup-transmitter-factory', help='Explicit first own-GNSS backup emitter')
    parser.add_argument('--controller-diagnostics', action='store_true', help='Opt-in normal GM/RC prepare FIFO diagnostic canary')
    parser.add_argument('--usb-awake-control', action='store_true', help='Diagnostic normal GM/RC image: keep USB PHY awake while still reporting bus suspend')
    parser.add_argument('--development', action='store_true')
    parser.add_argument('--gm7', action='store_true', help='Explicit normal GM7 selection (already the GM/RC default)')

    parser.add_argument('--tz-mode', choices=['auto','manual-zone','manual-offset'], help='Normal GM mode; default auto from own GNSS')
    parser.add_argument('--tz-id', type=int, help='Explicit public zone ID for a manual mode')
    parser.add_argument('--tz-offset-min', type=int, help='Manual effective minutes east of UTC')
    parser.add_argument('--provisioning-fit', action='store_true',
                        help='Offline GM/RC link test only, no storage driver or hardware approval')
    parser.add_argument('--common-image', action='store_true',
                        help='Fixed500 GM/RC image using runtime enrollment only')
    parser.add_argument('--usb-minimap', action='store_true', help='HT1 offline two-bank sizing prototype')
    args = parser.parse_args()
    if args.usb_minimap and not (args.common_image and args.development and args.target == 'ht1'):
        parser.error('--usb-minimap requires HT1 --common-image --development')
    common = args.common_image
    if common:
        allowed = {'--usb-minimap','--target','--deps','--out','--common-image','--development'}
        if any(a.split('=',1)[0] not in allowed for a in sys.argv[1:] if a.startswith('-')):
            parser.error('Common images reject all per-unit, profile and experimental options')
        # Both owners, including the RC receive refinement, in the same binary.
        args.profile = 'MESH'
        args.lora_passive_slow = args.lora_boot_rx = args.lora_fixed500_experiment = True
        args.prefer_rc1 = args.target == 'ht1'
    else:
        if not args.device_config or not args.profile:
            parser.error('Bound builds require --device-config and --profile')
        if args.registry is None:
            args.registry = REPO/'registry/example.json'
    if args.provisioning_fit and (not args.development or args.profile not in ('GM','RC')
                                  or args.timing_checkpoint):
        parser.error('Provisioning fit requires --development and normal GM7 GM/RC')
    ht1 = args.target == 'ht1'
    if args.ht1_compass_offset and (not ht1 or any(abs(v)>32767 for v in args.ht1_compass_offset)):
        parser.error('Compass offsets require HT1 and three signed sensor counts in -32767..32767')
    if args.ht1_saver_trial and not ht1:
        parser.error('The screensaver trial requires the HT1 target')
    if args.timing_checkpoint and (ht1 or args.profile not in ('GM', 'RC') or not args.lora_passive_slow):
        parser.error('Timing checkpoints require the commissioned T096 passive-slow layout')
    map_asset = None
    if args.ht1_minimap:
        if not ht1:
            parser.error('A minimap asset requires the HT1 target')
        try:
            map_asset = args.ht1_minimap.read_bytes()
            map_header = ht1_map_asset.header(map_asset)
        except (OSError, ValueError, TypeError) as error:
            parser.error(str(error))
    if ht1 and not common and (not args.development or args.profile not in ('GM', 'RC') or
                not args.lora_passive_slow or not args.lora_boot_rx or
                args.lora_bw_experiment or (args.lora_fixed500_experiment and args.profile != 'RC')):
        parser.error('HT1 requires a GM/RC development build with LoRa RX boot; Fixed500 requires RC')
    os.umask(0o077)
    deps, out = args.deps.resolve(), args.out.resolve()
    if out.exists() or REPO / 'artifacts' not in out.parents:
        parser.error('Use a fresh output directory below repository artifacts/')
    dirty = bool(git(REPO, 'status', '--porcelain', '--untracked-files=all'))
    if dirty and not args.development:
        parser.error('Commit reviewed public inputs before a release-candidate build')
    if args.lora_passive_fast and args.lora_passive_slow:
        parser.error('Select one passive schedule')
    if args.lora_backup_transmitter_factory and not args.lora_passive_slow:
        parser.error('Backup binding requires production slow')
    if (args.lora_passive_fast or args.lora_passive_slow) and (args.profile not in ('GM','RC','MESH') or (not common and not args.lora_transmitter_factory)):
        parser.error('Passive fast requires normal GM/RC and an exact transmitter binding')
    if args.lora_tx_diagnostic and (not args.lora_passive_fast or args.lora_passive_slow or args.profile!='GM'):
        parser.error('Diagnostic TX requires GM passive-fast only')
    if args.lora_bw_experiment and (not (args.lora_passive_fast or args.lora_passive_slow) or args.lora_tx_diagnostic):
        parser.error('Bandwidth experiment requires one passive schedule without diagnostic TX')
    if args.lora_fixed500_experiment and (not args.lora_passive_slow or args.lora_passive_fast or args.lora_bw_experiment or args.lora_tx_diagnostic):
        parser.error('Fixed500 requires slow normal GM/RC without another experiment')
    if args.lora_fixed500_experiment:
        try:
            args.lora_fixed500_event_delay_ns = 0 if common else event_delay_ns(args.target, args.lora_fixed500_event_delay_ns)
        except ValueError as error:
            parser.error(str(error))
    elif args.lora_fixed500_event_delay_ns is None:
        args.lora_fixed500_event_delay_ns = 0
    if abs(args.lora_fixed500_event_delay_ns)>1000000000 or (args.lora_fixed500_event_delay_ns and not args.lora_fixed500_experiment):
        parser.error('Event correction requires fixed500 and magnitude at most one second')
    if args.controller_diagnostics and args.profile not in ('GM','RC'):
        parser.error('Controller diagnostics require normal GM/RC')
    dc = args.profile == 'DC'
    pc = args.profile == 'PC'
    if (dc or pc) and args.gm7:
        parser.error('GM7 applies only to normal GM/RC builds')
    args.gm7 = not (dc or pc)
    if args.ble_tx_dbm is not None and not args.gm7:
        parser.error('BLE transmit power requires a normal GM/RC image')
    if args.rc_diversity and (args.profile != 'RC' or not args.gm7):
        parser.error('RC diversity requires a normal RC image')
    if args.ble_channel_map and not args.gm7:
        parser.error('BLE channel classification requires a normal GM/RC image')
    if args.usb_awake_control and not args.gm7:
        parser.error('USB awake control requires a normal GM/RC image')
    if args.prefer_rc1 and (args.profile not in ('RC','MESH') or not args.gm7):
        parser.error('RC1 preference requires a normal RC boot image')
    if args.lora_boot_tx and (args.lora_boot_rx or not args.lora_passive_slow or args.profile!='GM' or not args.gm7 or args.lora_bw_experiment or args.lora_tx_diagnostic):
        parser.error('TX boot override requires ordinary passive slow GM without RX override')
    try:
        tz = time_zone_config(args.tz_mode,args.tz_id,args.tz_offset_min,args.gm7)
    except ValueError as error:
        parser.error(str(error))
    pc_auto = pc and args.pc_parent == 'auto'
    if pc:
        if not pc_auto and (not args.pc_parent or not re.fullmatch('[0-9a-f]{16}',args.pc_parent) or not int(args.pc_parent,16)):
            parser.error('PC requires --pc-parent with one exact direct-GM identity or auto')
    elif args.pc_parent:
        parser.error('--pc-parent is only valid for PC')
    if dc and args.enrollment:
        parser.error('DC has no group enrollment; omit --enrollment')
    if not common and not dc and not args.enrollment:
        parser.error('GM/RC/PC require --enrollment')
    local_inputs = [args.enrollment, args.device_config] + ([args.registry] if ht1 else [])
    for path in [p for p in local_inputs if p]:
        if subprocess.run(['git','-C',str(REPO),'check-ignore','--quiet',str(path.resolve())]).returncode:
            parser.error('Local enrollment, device and HT1 registry inputs must be ignored by Git')
    lock = json.loads((APP/'dependencies.lock.json').read_text())
    def check_deps():
        for dependency in [lock['zephyr'], *lock['modules']]:
            p = deps/dependency['path']
            if git(p,'rev-parse','HEAD') != dependency['commit'] or git(p,'status','--porcelain'):
                raise ValueError('Dependency pin/cleanliness mismatch: '+dependency['path'])
    check_deps()
    sdk = deps/lock['sdk']['path']
    for name, key in [('sdk-minimal.tar.xz','minimal_sha256'),('sdk-arm.tar.xz','arm_sha256')]:
        if sha(deps/name) != lock['sdk'][key]:
            raise ValueError('SDK archive hash mismatch')
    if (sdk/'sdk_version').read_text().strip() != lock['sdk']['release']:
        raise ValueError('SDK version mismatch')
    enrollment = json.loads(args.enrollment.read_text()) if not (dc or common) else None
    device = None if common else json.loads(args.device_config.read_text())
    registry = None if common else load_registry(args.registry)
    if args.lora_boot_rx and (not args.lora_passive_slow or args.profile not in ('GM','RC','MESH') or args.lora_bw_experiment or args.lora_tx_diagnostic):
        raise ValueError('RX boot override requires ordinary passive slow GM/RC')
    transmitter = lora_binding(args.lora_transmitter_factory, args.profile, registry, args.target)
    backup = lora_binding(args.lora_backup_transmitter_factory, args.profile, registry)
    if int(backup,16):raise ValueError('RAM profile has one designated emitter; automatic backup TX disabled')
    if int(backup,16) and backup==transmitter:
        parser.error('Primary and backup factories must differ')
    if common:
        ht1_mode = 'RUNTIME_STORAGE_V1'
    else:
        if not dc:
            key = bytes.fromhex(enrollment['psk'])
            group = enrollment['group_id']; epoch = enrollment['key_epoch']
            if not (len(key)==32 and any(key) and re.fullmatch('[0-9a-f]{16}',group)
                    and int(group,16) and type(epoch) is int and 0 < epoch < 2**32):
                raise ValueError('Invalid local group enrollment')
        identity,label,battery = device['device_id'],device['label'],device['battery']
        if args.lora_tx_diagnostic and identity!=transmitter:
            parser.error('Diagnostic TX requires the exact own factory binding')
        if pc and args.pc_parent==identity:
            parser.error('PC parent must differ from the device identity')
        if not (re.fullmatch('[0-9a-f]{16}',identity) and int(identity,16) and
                re.fullmatch('[A-Za-z0-9_-]{5}',label) and type(battery) is int and battery in (-1,0,1)
                and device['board']==(ht1_inputs.BOARD if ht1 else 'heltec_t096_ht_n5262g')):
            raise ValueError('Invalid explicit supported board/device configuration')
        ht1_mode = ht1_inputs.enrollment_mode(device, enrollment, registry, transmitter) if ht1 else None
    out.mkdir(parents=True); (out/'target').mkdir()
    def source_inputs():
        paths = {str(p.relative_to(APP)): p for p in source_files()}
        if args.provisioning_fit or common:
            for name in ('store.c', 'store.h', 'runtime.h'):
                paths['shared_provisioning/'+name] = APP.parent/'common/provisioning'/name
        return paths
    inputs = source_inputs()
    source = {name: sha(p) for name, p in inputs.items()}
    source_hash = hashlib.sha256(json.dumps(source,sort_keys=True,separators=(',',':')).encode()).hexdigest()
    version=re.search(r'^project\(ptob_t096 VERSION ([0-9]+\.[0-9]+\.[0-9]+)\)',
                      (APP/'CMakeLists.txt').read_text(),re.M)
    if not version:raise ValueError('Missing canonical CMake application version')
    receipt = {'schema':1,'artifact_class':'PTOB_HT1_GMRC' if ht1 else 'PTOB_T096_DC1' if dc else 'PTOB_T096_PC1' if pc else 'PTOB_T096_RC7','version':version[1],
               'status':'INCOMPLETE','public_commit':git(REPO,'rev-parse','HEAD'),
               'child_commit':git(REPO,'rev-parse','HEAD'),'source_dirty':dirty,'sources':source,'source_sha256':source_hash,
               'profile':args.profile,'gm7_native':args.gm7,'controller_diagnostics':args.controller_diagnostics,'usb_source_stream':True,'dependencies':lock,
               'installed':False,'precision':'UNQUALIFIED','hardware_tests':[],
               'enrollment_mode':'NONE_DC_LOCAL_GNSS' if dc else 'LOCAL_BUILD_TIME_P1_NOT_IMPLEMENTED',
               'registry_sha256':None if common else sha(args.registry),
               'registry_generator_sha256':sha(REPO/'registry/registry.py'),
               'device_config_sha256':None if common else sha(args.device_config),
               'lora_transmitter_factory':transmitter,'lora_boot_rx':args.lora_boot_rx,'lora_boot_tx':args.lora_boot_tx,
               'lora_backup_transmitter_factory':backup,'lora_passive_slow':args.lora_passive_slow,
               'lora_tx_diagnostic':args.lora_tx_diagnostic,
               'lora_bw_experiment':args.lora_bw_experiment,
               'lora_fixed500_experiment':args.lora_fixed500_experiment,
               'runtime_state':'RAM_ONLY','passive_wire_version':3,
               'secondary_lora_class':'RAM_FIXED500_30_360' if args.lora_fixed500_experiment else ('RAM_BW_SWEEP_30' if args.lora_passive_slow else 'RAM_BW_AB_4_12') if args.lora_bw_experiment else 'RAM_DIAG_4_12' if args.lora_tx_diagnostic else 'RAM_30_120_300' if args.lora_passive_slow else 'RAM_LAB_4_12' if args.lora_passive_fast else 'RC8' if int(transmitter,16) else 'DISABLED',
               'lora_passive_fast':args.lora_passive_fast}
    if ht1:
        receipt.update(application='target/zephyr/zephyr.bin', board='ht1',
                       enrollment_mode=ht1_mode, flash_layout='PENDING_DELIVERED_BOARD',
                       ht1_saver_trial=args.ht1_saver_trial,
                       ht1_compass_offset=args.ht1_compass_offset or [0,0,0])
    if map_asset is not None:
        receipt['ht1_minimap_sha256'] = hashlib.sha256(map_asset).hexdigest()
        (out/'ht1_minimap.json').write_bytes(map_asset)
        (out/'target/ht1_map_data.h').write_text(map_header)
    if args.gm7:receipt['rc_check_site_encoding']='RC_CHECK_LINE12_EIO_V1'
    receipt['usb_awake_control'] = args.usb_awake_control
    if args.ble_channel_map:
        receipt['ble_channel_map'] = args.ble_channel_map
    if args.ble_tx_dbm is not None:
        receipt['ble_tx_dbm'] = args.ble_tx_dbm
    if args.provisioning_fit:
        if ht1 and ht1_mode != ht1_inputs.FIXTURE_MODE:
            parser.error('HT1 provisioning fit accepts synthetic fixtures only')
        receipt['provisioning_fit'] = True
    if common:
        receipt.update(common_image=True, runtime_modes=['GM','RC'],
                       enrollment_mode='RUNTIME_STORAGE_V1', storage_access='USB_SETUP_V1',
                       flash_layout='HT1_CHART_TEST' if args.usb_minimap else 'HT1_COMBINED' if ht1 else 'T096_SPLIT')
    receipt['timing_checkpoint'] = args.timing_checkpoint
    if args.rc_diversity:
        receipt['rc_diversity'] = True
    receipt['rc1_preferred'] = args.prefer_rc1
    receipt['usb_power_policy'] = 'PHY_AWAKE_DIAGNOSTIC_BUS_SUSPEND_PRESERVED' if args.usb_awake_control else 'NORMAL_SUSPEND'
    receipt['time_zone'] = tz
    receipt['lora_rx_gain'] = ('SX1262_BOOSTED_08AC_96_READBACK_DIO2_RF_SWITCH' if ht1 else
                               'SX1262_BOOSTED_08AC_96_READBACK_KCT8103L_RX_LNA_V1')
    if args.lora_bw_experiment:
        receipt['bandwidth_experiment'] = dict(schedule=7 if args.lora_passive_slow else 5,arm_us=600000000 if args.lora_passive_slow else 240000000,one_arm_per_boot=True,common_grid_phase_us=400000,
            default_on=False,precision_sf=7,precision_bandwidth_hz=[41667,500000],
            assignment='ABBA_CURSOR_DIV2',control='SF12_BW500',hopping='UNCHANGED_64',
            accounting='CONSERVATIVE_NARROW_BOTH_ARMS',purpose='RAW_ENDPOINT_CHARACTERIZATION_ONLY')
    if args.lora_bw_experiment and args.lora_passive_slow:
        receipt['bandwidth_experiment'].update(precision_bandwidth_hz=[41667,62500,125000,250000,500000],assignment='FWD_REV_CURSOR_DIV2',hopping='FIXED_2_ACTUAL_ACCOUNTING',precision_channels=[16,48],arm_phy=[2,4,5,6,3],precision_us=30000000,sync_offset_us=7000000,follow_offset_us=2500000,follow_latest_us=4500000,frame_us=15000000,source_hold_us=5000000)
    if args.lora_passive_slow:
        receipt['passive_schedule'] = dict(id=7 if args.lora_bw_experiment else 3,precision_us=30000000,discovery_us=120000000,
                                         metadata_us=300000000,rolling_hour_cap_us=108000000)
    if args.lora_fixed500_experiment:
        receipt['passive_schedule'].update(id=8,discovery_us=0,metadata_us=360000000,rolling_hour_cap_us=90000000)
        receipt['lora_profiles'] = radio_profiles(args.target, common)
        if common:
            receipt['secondary_lora_class'] = 'RAM_LR62_30_180'
            receipt['passive_schedule'].update(id=12, metadata_us=180000000)
        receipt['fixed500_experiment'] = dict(frequency_hz=922400000,sf=11,bandwidth_hz=500000,
            coding_rate='4/8',preamble=12,explicit_header=True,crc=True,source_hold_us=5000000,
            rx='META_HEADER_VALID_HOPPED_PAIR' if common else 'CONTINUOUS_HEADER_VALID_CRC_CONFIRMED',event_delay_ns=args.lora_fixed500_event_delay_ns,default_on=not common)
        receipt['fixed500_runtime'] = dict(ble_return_dwell_us=30000000,rc_ble_return_dwell_us=0,deferred_fault_ms=300000,
            precharge_lead_us=4000000,meta_launch_late_us=1000000 if common else 3000000,operator_rearm=True,
            source_gap='EXACT_AUTHENTICATED_SCOPE_FUTURE_PRECISION',normal_export_authority=False)
        receipt['fixed500_runtime'].update(context_change='FRESH_TRAIN_META_AFTER_QUIESCENCE',
            unannounced_context_retry=True,train_indicator='COMPLETED_FOLLOW_CADENCE')
        receipt['fixed500_runtime'].update(restart_hold_us=30000000,display_source_freshness='ORIGINAL_CAPTURE_INTERVAL')
        receipt['fixed500_runtime'].update(ble_source_gate='FRESH_AUTHENTICATED_DELIVERED_ACQUISITION',
            ble_source_quality_ns=1000,ble_source_phase_ns=1000,train_permission_indicator=True)
        receipt['fixed500_runtime'].update(receiver_watch='BOOT_CONTEXT_CACHE_PHYSICAL_PAIR_OBSERVER_V1',
            early_time_pairs=1,causal_error_pairs=2,observer_export_authority=False)
    receipt['gm7_controller'] = None if not args.gm7 else {
        'manifest_sha256':sha(APP/'cmake/gm7-controller.json'),
        'generator_sha256':sha(APP/'tools/gm7_controller_hooks.py')}
    receipt['flash_thread_guard'] = None if not args.gm7 else {'generator_sha256':sha(APP/'tools/flash_thread_guard.py')}
    receipt['controller_fault_diagnostics'] = None if dc or pc else {
        'manifest_sha256':sha(APP/'cmake/controller-fault-diag.json'),
        'patch_sha256':sha(APP/'cmake/controller-fault-diag.patch')}
    receipt['controller_radio_fixes'] = None  # Supplied upstream.
    receipt['scan_aux_context'] = None if dc or pc else {
        'manifest_sha256':sha(APP/'cmake/scan-aux-context.json'),
        'generator_sha256':sha(APP/'tools/scan_aux_context.py'),
        'patch_sha256':sha(APP/'cmake/scan-aux-context.patch')}
    receipt['usb_cdc_recovery'] = None if dc or pc else {
        'manifest_sha256':sha(APP/'cmake/usb-cdc-recovery.json'),
        'generator_sha256':sha(APP/'tools/usb_cdc_recovery.py'),
        'patch_sha256':sha(APP/'cmake/usb-cdc-recovery.patch')}
    receipt['controller_prepare_capture'] = None if dc or pc else {
        'mode':'verbose' if args.controller_diagnostics else 'failure-only',
        'manifest_sha256':sha(APP/'cmake/controller-prepare-diag.json'),
        'patch_sha256':sha(APP/'cmake/controller-prepare-fault.patch'),
        'generator_sha256':sha(APP/'tools/controller_diag_hooks.py'),
        'lll_context':None if args.controller_diagnostics else {
            'manifest_sha256':sha(APP/'cmake/controller-prepare-context.json'),
            'generator_sha256':sha(APP/'tools/controller_prepare_context.py')}}
    write(out/'receipt.json',receipt)
    for name in source:
        dst=out/'source'/name;dst.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(inputs[name],dst)
    if not common:
        (out/'target/ptob_registry.h').write_text(registry_header(registry))
        shutil.copyfile(args.registry,out/'registry.json')
        shutil.copyfile(args.device_config,out/'device.json')
        shutil.copyfile(REPO/'registry/registry.py',out/'registry_generator.py')
    secret=out/'r2_enrollment.h'
    if common:
        secret.write_text('/* Runtime-only enrollment. No embedded group. */\n')
        (out/'target/ptob_registry.h').write_text('#include "mesh_boot.h"\n')
    elif dc:
        # Identity binding, not a credential. No group key is read or generated.
        secret.write_text('/* DC: no group enrollment. device-config-sha256: '+sha(args.device_config)+' */\n')
        receipt.update(ble_enabled=False,profile_toggleable=False,relay_hops=0,
                       dc_gnss_bridge=True,gnss_rtk='CORRECTION_AND_RAW_TRANSPORT_RECEIVER_FIRMWARE_UNVERIFIED',
                       timing_chain='LOCAL_GNSS_PPS_TIMER3_USB_SOF_MACOS',
                       usb_rms='GNSS_MAPPED_SOF_SPAN_PER_FRAME_RMS')
        write(out/'receipt.json',receipt)
    else:
        secret.write_text('/* device-config-sha256: '+sha(args.device_config)+'; registry-sha256: '+sha(args.registry)+' */\n#include "ble_service.h"\nstatic const struct r2_enrollment r2_enrollment={'
        '.group={.psk={'+','.join(map(str,key))+'},.id=UINT64_C(0x'+group+'),.epoch='+str(epoch)+'},'
        '.rc_dynamic=true,.rc7_boot_rc='+('true' if args.profile in ('RC','PC') else 'false')+','+
        ('.rc7_leaf=true,.rc7_boot_parent=UINT64_C(0x'+('0000000000000000' if pc_auto else args.pc_parent)+'),' if pc else '')+
        '.local_capabilities=7,.map_bound_us=40000};\n')
        if pc:
            receipt.update(ble_enabled=True,profile_toggleable=False,awake_only=True,
                           relay_transmit=False,pc_parent=args.pc_parent,pc_auto_direct_gm=pc_auto,
                           timing_chain='AUTHENTICATED_DIRECT_GM_BLE_TIMER3_EXPERIMENTAL_HOLD')
            write(out/'receipt.json',receipt)
    if tz:
        with secret.open('a') as stream:
            stream.write('/* time-zone-config-sha256: '+hashlib.sha256(json.dumps(tz,sort_keys=True).encode()).hexdigest()+' */\n')
    if map_asset is not None:
        with secret.open('a') as stream:
            stream.write(f"/* ht1-minimap-sha256: {receipt['ht1_minimap_sha256']} */\n")
    if common:
        (out/'target/ptob_device.h').write_text('#include "mesh_boot.h"\n#define PTOB_DEVICE_ID r2_runtime_silicon()\n#define PTOB_DEVICE_OFFLINE 0\n')
    else:
        (out/'target/ptob_device.h').write_text('#define PTOB_DEVICE_ID "'+identity+'"\n'
            '#define PTOB_DEVICE_LABEL "'+label+'"\n#define PTOB_DEVICE_BATTERY '+str(battery)+'\n'+
            (f'#define PTOB_DEVICE_OFFLINE {int(ht1_mode == ht1_inputs.FIXTURE_MODE)}\n' if ht1 else ''))
    if ht1:
        with (out/'target/ptob_device.h').open('a') as stream:
            for axis, value in zip('XYZ', receipt['ht1_compass_offset']):
                stream.write(f'#define HT1_MAG_OFFSET_{axis} ({value})\n')
    env=os.environ.copy()
    for name in ['CFLAGS','CXXFLAGS','CPPFLAGS','LDFLAGS','ZEPHYR_EXTRA_MODULES','EXTRA_CONF_FILE','DTC_OVERLAY_FILE']:
        env.pop(name,None)
    env.update(ZEPHYR_BASE=str(deps/'zephyr'),ZEPHYR_SDK_INSTALL_DIR=str(sdk),ZEPHYR_TOOLCHAIN_VARIANT='zephyr',
               PYTHONPYCACHEPREFIX=str(out/'pycache'),XDG_CACHE_HOME=str(out/'cache'),
               PATH=str(deps/'venv/bin')+os.pathsep+env['PATH'])
    def run(command, name):
        with (out/name).open('w') as f:
            subprocess.run(command,env=env,cwd=REPO,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=600)
    command=['cmake','-GNinja','-S',str(APP),'-B',str(out/'target'),'-DBOARD='+('ht1' if ht1 else 't096_r2'),
             '-DUSER_CACHE_DIR='+str(out/'cache'),'-DCMAKE_EXPORT_COMPILE_COMMANDS=ON','-DR2_ENROLLMENT_HEADER='+str(secret),
             '-DR2_SOURCE_SHA='+source_hash,'-DR2_CHILD_COMMIT='+receipt['public_commit'],
             '-DR2_GM7_NATIVE='+('ON' if args.gm7 else 'OFF'),
             '-DR2_CONTROLLER_DIAGNOSTICS='+('ON' if args.controller_diagnostics else 'OFF'),
             '-DR2_USB_AWAKE_CONTROL='+('ON' if args.usb_awake_control else 'OFF'),
             '-DR2_RC_DIVERSITY='+('ON' if args.rc_diversity else 'OFF'),
             '-DR2_RC1_PREFERRED='+('ON' if args.prefer_rc1 else 'OFF'),
             '-DR2_SOURCE_DIRTY='+str(int(dirty)),
             *(['-DR2_HT1_MINIMAP=ON'] if map_asset is not None else []),
             *(['-DCONFIG_BT_CTLR_TX_PWR_'+('PLUS_'+str(args.ble_tx_dbm) if args.ble_tx_dbm else '0')+'=y']
               if args.ble_tx_dbm is not None else []),
             *(['-DR2_BLE_CHANNEL_MAP='+args.ble_channel_map] if args.ble_channel_map else []),
             *(['-DR2_HT1_SAVER_TRIAL=ON'] if args.ht1_saver_trial else []),
             *(['-DR2_TIMING_CHECKPOINT=ON','-DEXTRA_DTC_OVERLAY_FILE='+str(APP/'timing_checkpoint.overlay')]
               if args.timing_checkpoint else []),
             '-DR2_IMAGE_PROFILE='+receipt['profile'],
             '-DR2_LORA_PASSIVE_FAST='+('ON' if args.lora_passive_fast else 'OFF'),
             '-DR2_LORA_TX_DIAGNOSTIC='+('ON' if args.lora_tx_diagnostic else 'OFF'),
             '-DR2_LORA_BW_EXPERIMENT='+('ON' if args.lora_bw_experiment else 'OFF'),
             '-DR2_LORA_FIXED500_EXPERIMENT='+('ON' if args.lora_fixed500_experiment else 'OFF'),
             '-DR2_LORA_FIXED500_EVENT_DELAY_NS='+str(args.lora_fixed500_event_delay_ns),
             '-DR2_LORA_PASSIVE_SLOW='+('ON' if args.lora_passive_slow else 'OFF'),
             '-DR2_LORA_BACKUP_TRANSMITTER_FACTORY='+backup,
             *(['-DR2_TZ_MODE='+str(tz['mode_number']),'-DR2_TZ_MANUAL_ID='+str(tz['id']),
                '-DR2_TZ_MANUAL_MIN='+str(tz['offset_min'])] if tz else []),
             '-DR2_LORA_TRANSMITTER_FACTORY='+transmitter,
             '-DR2_LORA_BOOT_RX='+('ON' if args.lora_boot_rx else 'OFF'),
             '-DR2_LORA_BOOT_TX='+('ON' if args.lora_boot_tx else 'OFF'),
             '-DZEPHYR_MODULES='+';'.join(str(deps/p['path']) for p in lock['modules']),
             *(['-DR2_DC_PROFILE=ON','-DCONF_FILE='+str(APP/'dc.conf'),'-DDTC_OVERLAY_FILE='+str(APP/'dc.overlay')] if dc else
               [*(['-DR2_PC_PROFILE=ON'] if pc else ['-DDTC_OVERLAY_FILE='+str(APP/('lora_passive.overlay' if (args.lora_passive_fast or args.lora_passive_slow) else 'lora.overlay'))]),*(['-DR2_PC_AUTO_PARENT=ON'] if pc_auto else []),'-DEXTRA_CONF_FILE='+';'.join(str(APP/p) for p in ['rc_dynamic.conf','rc_unicast.conf','watchdog.conf','rc_hf_synth.conf']+([] if pc else ['lora.conf']+(['lora_passive.conf'] if (args.lora_passive_fast or args.lora_passive_slow) else [])+(['boards/heltec/ht1/usb.conf'] if ht1 else [])))])]
    if common:
        command.append('-DR2_COMMON_IMAGE=ON')
        if not ht1:
            # Preserve a queued scan-window start followed by its cleanup stop.
            command.append('-DCONFIG_BT_TICKER_PREFER_START_BEFORE_STOP=y')
    if args.usb_minimap:
        command.append('-DR2_USB_MINIMAP=ON')
    if args.provisioning_fit or common:
        overlays = [APP/'provisioning/banks.overlay']
        if not ht1 or args.usb_minimap:
            overlays.append(APP/'provisioning/fit.overlay')
            index = next(i for i,arg in enumerate(command) if arg.startswith('-DEXTRA_CONF_FILE='))
            command[index] += ';'+str(APP/'provisioning/fit.conf')
        if common:
            overlays.append(APP/'provisioning/write.overlay')
            if not ht1 or args.usb_minimap:
                overlays.append(APP/'provisioning/map_write.overlay')
        command.extend(['-DR2_PROVISIONING_FIT='+('OFF' if common else 'ON'),
                        '-DEXTRA_DTC_OVERLAY_FILE='+';'.join(map(str,overlays))])
    try:
        run(command,'configure.log');run(['ninja','-C',str(out/'target')],'build.log')
        check_deps()
        if source != {name:sha(p) for name,p in source_inputs().items()}:
            raise ValueError('Source changed during build')
        target=out/'target/zephyr'
        private_hash=private_binding(sha(secret),transmitter)
        if args.lora_passive_slow:private_hash=hashlib.sha256((private_hash+':lora-passive:RAM_30_120_300').encode()).hexdigest()
        if args.lora_passive_fast:private_hash=hashlib.sha256((private_hash+':lora-passive:RAM_LAB_4_12').encode()).hexdigest()
        if args.lora_tx_diagnostic:private_hash=hashlib.sha256((private_hash+':tx-diagnostic:1').encode()).hexdigest()
        if args.lora_bw_experiment:private_hash=hashlib.sha256((private_hash+(':bw-experiment:SWEEP_SF7_SLOW30_600S_FIXED16_48' if args.lora_passive_slow else ':bw-experiment:ABBA_SF7_240S')).encode()).hexdigest()
        if args.lora_fixed500_experiment:
            private_hash=hashlib.sha256((private_hash+':fixed500:922400000_LR8_MR9_CR8_P30_15_M360').encode()).hexdigest()
            private_hash=hashlib.sha256((private_hash+':event-delay-ns:'+str(args.lora_fixed500_event_delay_ns)).encode()).hexdigest()
            if common:
                private_hash=hashlib.sha256((private_hash+':LR62_S12_P30_M180').encode()).hexdigest()
        if args.controller_diagnostics:private_hash=hashlib.sha256((private_hash+':controller-diag:1').encode()).hexdigest()
        if args.lora_boot_rx:private_hash=hashlib.sha256((private_hash+':lora-boot-rx:1').encode()).hexdigest()
        if args.lora_boot_tx:private_hash=hashlib.sha256((private_hash+':lora-boot-tx:1').encode()).hexdigest()
        if args.usb_awake_control:private_hash=hashlib.sha256((private_hash+':usb-awake-control:1').encode()).hexdigest()
        if args.prefer_rc1:private_hash=hashlib.sha256((private_hash+':rc1-preferred:1').encode()).hexdigest()
        if args.timing_checkpoint:private_hash=hashlib.sha256((private_hash+':timing-checkpoint:1').encode()).hexdigest()
        if args.rc_diversity:
            private_hash=hashlib.sha256((private_hash+':rc-diversity:1').encode()).hexdigest()
        if args.ble_channel_map:
            private_hash=hashlib.sha256((private_hash+':ble-channel-map:'+args.ble_channel_map).encode()).hexdigest()
        binding=hashlib.sha256((source_hash+':'+private_hash+':'+sha(target/'.config')).encode()).hexdigest()
        if '#define R2_WATCHDOG_BINDING "'+binding+'"' not in (out/'target/build_identity.h').read_text():
            raise ValueError('Watchdog binding mismatch')
        if not ht1:
            run([sys.executable,str(APP/'tools/uf2.py'),'pack',str(target/'zephyr.bin'),str(out/'t096.uf2'),'--address','0x26000'],'uf2.log')
        receipt['watchdog_binding_sha256']=binding
        if args.gm7:
            # Exact native preprocessing remains memory-only; no private CPP dump.
            write(out/'receipt.json',receipt)
            from rc_check_sites import generate
            write(out/'rc_check_sites.json',generate(out))
            receipt['rc_check_site_map_sha256']=sha(out/'rc_check_sites.json')
        receipt['compiled_sources']={}
        for c in json.loads((out/'target/compile_commands.json').read_text()):
            p=Path(c['file']).resolve()
            for prefix,base in [('deps',deps),('app',APP),('generated',out)]:
                if p.is_relative_to(base):
                    receipt['compiled_sources'][prefix+'/'+str(p.relative_to(base))]=sha(p);break
            else:raise ValueError('Unexpected compiled source')
        receipt['artifacts']={str(p.relative_to(out)):sha(p) for p in out.rglob('*') if p.is_file()
                              and (p.suffix in ['.elf','.bin','.hex','.map','.uf2','.su'] or p.name in ['.config','zephyr.dts','build_identity.h','ptob_device.h','ptob_registry.h','registry.json','device.json','registry_generator.py','r2_enrollment.h','compile_commands.json','rc_check_sites.json'])}
        if map_asset is not None:
            for name in ('ht1_minimap.json', 'target/ht1_map_data.h'):
                receipt['artifacts'][name]=sha(out/name)
        if args.lora_passive_fast or args.lora_passive_slow:
            # These are native audit inputs, not disposable intermediates:
            # inspect() checks every application's NV reference and the two
            # fault owners' mutable allocations after ordinary compaction too.
            for name in ('target/app/libapp.a',
                         'target/CMakeFiles/app.dir/src/fault_boot.c.obj',
                         'target/CMakeFiles/app.dir/src/fault_store.c.obj'):
                if not (out/name).is_file():
                    raise ValueError('Missing native inspection input: '+name)
                receipt['artifacts'][name]=sha(out/name)
        receipt['status']='DEVELOPMENT_NOT_FLASHABLE' if dirty or args.provisioning_fit or (ht1 and not common) or (common and args.development) else 'BUILD_COMPLETE_PHYSICAL_UNKNOWN'
        write(out/'receipt.json',receipt)
        from inspect_build import inspect
        write(out/'inspection.json',inspect(out,allow_development=args.development))
        receipt['artifacts']['inspection.json']=sha(out/'inspection.json')
        write(out/'receipt.json',receipt)
        print('Build and portable layout checks passed:',out)
    except BaseException:
        receipt['status']='FAILED';write(out/'receipt.json',receipt);raise

if __name__=='__main__':
    sys.path.insert(0, str(REPO / 'tools'))
    from firmware_artifacts import run_builder
    run_builder(main, REPO)

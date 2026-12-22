#!/usr/bin/env python3
"""Render pixel-exact HT1 preview frames and labeled review boards."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT

import argparse
import os
from pathlib import Path
import subprocess
import sys

REPO = Path(__file__).resolve().parents[3]
APP = REPO / 'firmware/t096'
sys.path[:0] = [str(APP / 'tools'), str(REPO / 'registry')]
from ht1_map_asset import header as map_header
from registry import header as registry_header, load as load_registry
FIXTURE = Path(__file__).with_name('preview.c')
SAMPLE_MAP = Path(__file__).with_name('sample-minimap.json')
BOARDS = {
    'instruments': [('instrument', 'Recent movement'), ('instrument-level', 'Upright and still'),
                    ('instrument-flat', 'Flat, glass up'), ('instrument-down', 'Flat, glass down'),
                    ('instrument-search', 'Expired fix, live reception'), ('instrument-off', 'Sensors unavailable')],
    'watch': [('clock-gm', 'GM clock'), ('clock-hot', 'HOT follower'),
              ('clock-zone-wait', 'Timezone received'), ('clock-rc-coarse', 'Coarse timing'),
              ('clock-rc', 'RC relay'), ('clock-sync', 'Acquiring'),
              ('clock-stale', 'Stale source'), ('saver-center', 'Analog saver'),
              ('clock-lora-acq', 'LoRa acquisition'), ('clock-lora-hold', 'LoRa hold')],
    'timing': [('ble-panel', 'Physical PPS and GNSS fix'), ('ble-panel-pps-wait', 'Physical PPS during GNSS acquisition'),
               ('ble-panel-held', 'Brief receive gap'), ('ble-panel-expired', 'Expired RF comparison'),
               ('precision-active', 'Active GM with a HOT peer selected'), ('precision-hot', 'Local HOT standby'),
               ('precision-rc', 'RC 3D fix'), ('precision-rc-acq', 'RC acquiring with PPS'),
               ('precision-rc-hold', 'Established PPS with GNSS fix lost'),
               ('precision-rc-lora', 'LoRa fallback and GNSS acquisition'), ('precision-rc-no-pps', 'RC waiting for a pulse'),
               ('shadow-pps', 'Shadow PPS'), ('shadow-pps-no-fix', 'Shadow PPS before GNSS fix')],
    'gm-status': [('ble-panel-gm', 'Active GM / HOT lamp lit'), ('precision-active', 'HOT peer selected'),
                  ('ble-panel-gm-no-hot', 'Active GM / HOT lamp off'), ('precision-active-no-hot', 'No HOT peer selected'),
                  ('ble-panel', 'HOT standby / local HOT lamp'), ('precision-hot', 'Local standby qualified')],
    'controls': [('menu-rc', 'RC menu'), ('menu-lora-rc', 'RC LoRa menu'),
                 ('menu-lora-gm', 'GM LoRa menu and hold'), ('ble-key', 'LED panel key'),
                 ('lora-rx', 'LoRa receiver'), ('lora-tx', 'LoRa TX waiting')],
    'settings': [('menu-settings', 'Settings'), ('menu-sync', 'GNSS off and SYNC'),
                 ('menu-timezone', 'Timezone'), ('menu-zones', 'Zone groups'),
                 ('menu-city', 'City'), ('menu-offset', 'Fixed offset')],
    'ble-controls': [('menu-ble', 'Open BLE'), ('ble-menu-auto', 'Auto RC selected'),
                     ('ble-menu-hop', 'Min Hop 2 active'), ('ble-menu-off', 'BLE RX off')],
    'proximity': [('proximity-direct', 'Direct RC1 timing'), ('proximity-roam', 'LoRa time during a BLE roam'),
                  ('proximity-relay', 'RC2 via a new parent'), ('proximity-ble-off', 'BLE RX off opens the map')],
    'battery-states': [('battery-four', 'Four segments'), ('battery-three', 'Three segments'),
                       ('battery-two', 'Two segments'), ('battery-one', 'Low battery'),
                       ('battery-unknown', 'Reading unavailable'), ('battery-usb', 'USB power detected'),
                       ('battery-profile-switch', 'RC clock during profile change'), ('clock-rc', 'RC clock with BLE reception')],
    'battery-headers': [('clock-gm', 'Grandmaster'), ('ble-panel-gm', 'BLE / System'),
                        ('precision-active', 'Precision'), ('battery-shadow-full', 'Shadow PPS'),
                        ('proximity-direct', 'BLE Proximity'), ('battery-lora-usb', 'LoRa Timing on USB'),
                        ('menu-rc', 'Menu'), ('clock-rc', 'Relay clock')],
    'clock-reception': [('clock-rc', 'Relay clock'), ('saver-left', 'Analog saver, left'),
                        ('saver-center', 'Analog saver, center'), ('saver-right', 'Analog saver, right')],
    'system': [('system-live', 'BLE relay timing'), ('system-loss', 'Follow-up gap'),
               ('system-gnss', 'Local GNSS'), ('system-lora', 'LoRa fallback'),
               ('system-fault', 'Confirmed device fault'), ('system-wait', 'Waiting for first timing')],
}
GM_STATUS_NOTES = (
    'GM  Serving     SR  Source ready     LR  Live LoRa input     RT  PPS rate',
    'On the active GM, HOT lights when a successor is selected.',
)


def ffmpeg(*args):
    subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', *args], check=True)


def board(out, name, frames, notes=(), portrait=False):
    width, height, cols = (272, 530, 5) if portrait else (352, 206, 2)
    size = "240:480" if portrait else "320:160"
    command = []
    stages = []
    positions = []
    for index, (stem, caption) in enumerate(frames):
        if portrait:
            stem = "portrait-" + stem
        command += ['-i', str(out / f'{stem}.ppm')]
        stages.append(
            f"[{index}:v]scale={size}:flags=neighbor,pad={width}:{height}:16:32:color=0x202529,"
            f"drawtext=text='{caption}':x=16:y=9:fontsize=14:fontcolor=0xe3edf0[p{index}]"
        )
        positions.append(f'{index % cols * width}_{index // cols * height}')
    layout = f"xstack=inputs={len(frames)}:layout={'|'.join(positions)}"
    if notes:
        layout += f',pad=iw:ih+{16 + len(notes) * 21}:0:0:color=0x202529'
        for index, note in enumerate(notes):
            y = len(notes) - index
            layout += f",drawtext=text='{note}':x=16:y=h-{8 + y * 21}:fontsize=14:fontcolor=0xe3edf0"
    stages.append(''.join(f'[p{i}]' for i in range(len(frames))) + layout + '[board]')
    ffmpeg(*command, '-filter_complex_threads', '1', '-filter_complex', ';'.join(stages),
           '-map', '[board]', '-frames:v', '1', '-update', '1', str(out / f'{name}.png'))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    maps = parser.add_mutually_exclusive_group()
    maps.add_argument('--minimap', type=Path, help='Offline map asset generated by minimap.py')
    maps.add_argument('--sample-map', action='store_true', help='Use the fictional README minimap')
    args = parser.parse_args()
    out = args.out.resolve()
    flags = []
    map_asset = SAMPLE_MAP if args.sample_map else args.minimap
    if map_asset:
        try:
            generated = map_header(map_asset.read_bytes(), sample=args.sample_map)
        except (OSError, ValueError, TypeError) as error:
            parser.error(str(error))
    out.mkdir(parents=True, exist_ok=False)
    registry = load_registry(REPO / 'registry/example.json')
    (out / 'ptob_registry.h').write_text(registry_header(registry))
    if map_asset:
        (out / 'ht1_map_data.h').write_text(generated)
        flags = ['-DR2_HT1_MINIMAP=1']
    executable = out / 'preview'
    subprocess.run([
        os.environ.get('CC', 'clang'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
        '-Wno-unused-parameter', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
        '-DR2_HT1=1', '-DR2_TIMING_DIAGNOSTICS=1', '-DR2_GM7_NATIVE=1', '-DR2_UI_PARTIAL_JOBS=1',
        '-DR2_LORA=1', '-DR2_LORA_PASSIVE_SLOW=1', '-DR2_TZ_WIRE=1',
        '-DPTOB_NAME_REGISTRY=1', '-I' + str(out),
        '-I' + str(APP / 'include'), '-I' + str(APP / 'protocol'), *flags,
        str(FIXTURE), str(APP / 'src/ui_render.c'), str(APP / 'src/precision.c'), '-o', str(executable),
    ], check=True)
    subprocess.run([str(executable), str(out)], check=True)
    for path in sorted(out.glob('*.ppm')):
        ffmpeg('-i', str(path), '-frames:v', '1', '-update', '1', str(path.with_suffix('.png')))
    for name, frames in BOARDS.items():
        board(out, name, frames, GM_STATUS_NOTES if name == 'gm-status' else ())
    board(out, 'portrait', [
        ('clock-rc', '01   Clock'), ('ble-panel', '02   BLE / System'),
        ('precision-active', '03   Precision'), ('shadow-pps', '04   Shadow PPS'),
        ('lora-rx', '05   LoRa'), ('system-live', '06   Stability'),
        ('proximity-relay', '07   BLE Proximity'),
        ('map-live' if map_asset else 'map-not-loaded', '07   LoRa map'),
        ('instrument', '08   GNSS / IMU'), ('saver-center', 'Analog saver'),
    ], portrait=True)
    board(out, 'portrait-controls', [
        ('menu-rc', 'Menu'), ('ble-menu-hop', 'BLE settings'), ('menu-lora-gm', 'LoRa settings'),
        ('clock-key', 'Clock key'), ('ble-key', 'Panel key'),
        ('clock-gm', 'Grandmaster'), ('clock-sync', 'Acquisition'), ('system-loss', 'Timing loss'),
        ('saver-left', 'Saver / top'), ('saver-right', 'Saver / bottom'),
    ], portrait=True)
    if map_asset:
        board(out, 'map-states', [('map-live', 'In bounds'), ('map-outside', 'Beyond the map'),
                                  ('map-no-fix', 'Position expired'), ('map-no-radio', 'Signal lost, last RX timer')])
        ffmpeg('-i', str(out / 'map-live.png'), '-vf', 'scale=960:480:flags=neighbor',
               '-frames:v', '1', '-update', '1', str(out / 'map-preview.png'))


if __name__ == '__main__':
    main()

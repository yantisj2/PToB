#!/usr/bin/env python3
"""Verify the portable direct and relay receiver and render W12 states without hardware."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import hashlib
import hmac
import json
import os
from pathlib import Path
import shlex
import subprocess

from check_01 import ROOT, png

LESSON = ROOT / '02_minimal_receiver'
RX = LESSON / 'components/ptob_rx'
CLOCK = ROOT / 'components/ref_clock'
UI = ROOT / 'components/ref_ui'
PUBLISHED = {'waiting', 'clock', 'info', 'lost', 'off'}


def fixture(path):
    """Emit independent HMAC-SHA256 records for the public wire formats."""
    key, mesh, epoch, root = bytes(range(32)), 0x123456789abcdef0, 0x01020304, 17
    context = bytes([1]) + mesh.to_bytes(8, 'little') + epoch.to_bytes(4, 'little')
    checks = []

    def sign(domain, body, scope=context):
        message = domain + scope + body
        mac = hmac.digest(key, message, 'sha256')
        checks.append((message, mac))
        return mac[:16]

    def array(data):
        return '{' + ','.join(str(b) for b in data) + '}'

    identity = root.to_bytes(8, 'little')
    address = bytearray(sign(b'PTOBG1K1', identity * 2)[:6])
    address[-1] |= 0xc0
    locator = b'\x18\xffG1\x01' + context[1:] + identity
    other_context = bytes([1]) + (mesh + 1).to_bytes(8, 'little') + epoch.to_bytes(4, 'little')
    other_address = bytearray(sign(b'PTOBG1K1', identity * 2, other_context)[:6])
    other_address[-1] |= 0xc0
    other_locator = locator[:5] + other_context[1:] + identity
    # Standalone SID 13 report. The existing capability authenticates M1's
    # candidate mesh through its MAC context, independently of the C decoder.
    cap = bytearray(148)
    cap[:11] = bytes([147, 255, 255, 255, 82, 81, 8, 1, 5, 0, 1])
    for at, n, v in [(12, 4, epoch), (16, 8, 2), (24, 8, 8), (32, 8, 11), (40, 4, 1),
                     (44, 8, root), (52, 8, 9), (60, 4, 3), (64, 4, 1),
                     (72, 8, 2), (80, 8, 8), (88, 4, 3), (92, 4, 1),
                     (96, 1, 1), (97, 1, 1), (131, 1, 128)]:
        cap[at:at+n] = v.to_bytes(n, 'little')
    cap[132:] = sign(b'PTOBTZC8', cap[:132])
    service = bytes.fromhex('02010611070700bc51e2d4388c944ac47638e5f648')
    m1 = bytes([13, 255, 255, 255, 77, 49]) + mesh.to_bytes(8, 'little')
    relay = service + bytes([149, 255]) + cap + m1
    frame = bytearray(190)
    frame[:8] = b'\xbd\xff\xff\xffGR\x03\x01'
    for offset, n, value in [(8, 2, 50), (10, 4, epoch), (14, 8, root),
                             (30, 8, 9), (38, 4, 1), (42, 8, 1_000_000_000),
                             (50, 8, 2_500_000_000), (58, 8, 999_000_000),
                             (66, 8, 1_794_000_000_000_000_000), (90, 8, root),
                             (98, 8, root), (108, 8, 9), (116, 4, 3), (120, 4, 64),
                             (124, 4, 2), (128, 4, 3), (132, 4, 0xffffffff),
                             (136, 4, 63), (140, 2, 65535), (142, 1, 17),
                             (143, 8, 16_000_000), (151, 4, 3)]:
        frame[offset:offset+n] = value.to_bytes(n, 'little')
    frame[74:90] = sign(b'PTOBG3O3', frame[14:74])
    frame[174:190] = sign(b'PTOBG3R3', frame[:174])

    def join(kind, nonce=33, remaining=1_200_000):
        record = bytearray(168)
        record[:3] = bytes([14, kind, 5])
        request, proof = kind == 1, kind == 3
        outgoing = request or proof
        sender, receiver = (19, root) if outgoing else (root, 19)
        boot, peer_boot = (21, 9) if outgoing else (9, 21)
        clock, echo = {1: (3_000_000, 0), 2: (8_000_000, 3_000_000),
                       3: (3_050_000, 8_000_000), 4: (8_060_000, 3_050_000)}[kind]
        fields = [(4, 4, epoch), (8, 8, sender), (16, 8, receiver), (24, 8, boot),
                  (32, 8, 0 if request else peer_boot), (40, 8, nonce),
                  (48, 8, 0 if request else 41), (56, 8, 1 if kind <= 2 else 2),
                  (64, 8, clock), (72, 8, echo)]
        if kind == 4:
            fields += [(80, 8, root), (88, 8, boot), (96, 4, 1), (100, 4, 3),
                       (104, 8, 1_794_000_000_000_000), (112, 4, remaining),
                       (116, 1, 1), (144, 4, 40_000)]
        for offset, size, value in fields:
            record[offset:offset+size] = value.to_bytes(size, 'little')
        name = b'ESP32-REF' if outgoing else b'T096'
        record[117] = len(name)
        record[118:118+len(name)] = name
        record[151] = 0x80
        record[152:] = sign(b'PTOBTZJ5', record[:152])
        return record

    records = [('REQUEST', join(1)), ('CHALLENGE', join(2)), ('PROOF', join(3)),
               ('ACCEPT', join(4)), ('OLD_ACCEPT', join(4, nonce=31)),
               ('EXPIRING_ACCEPT', join(4, remaining=80_000))]
    rows = [f'#define TEST_EPOCH {epoch}u', f'#define TEST_MESH {mesh}ULL', f'#define TEST_ROOT {root}u']
    for name, value in [('TEST_KEY', key), ('ADDRESS', address), ('LOCATOR', locator), ('FRAME', frame),
                        ('OTHER_ADDRESS', other_address), ('OTHER_LOCATOR', other_locator),
                        ('RELAY_AD', relay), *records]:
        rows.append(f'static const uint8_t {name}[] = {array(value)};')
    rows.append('static const struct { size_t len; uint8_t input[195], mac[32]; } MACS[] = {')
    rows.extend(f'{{{len(body)}, {array(body)}, {array(mac)}}},' for body, mac in checks)
    path.write_text('\n'.join([*rows, '};', '']))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--sanitize', action='store_true')
    parser.add_argument('--verify-images', action='store_true')
    parser.add_argument('--tinycrypt', type=Path, help='TinyCrypt lib directory for public T096 interoperability')
    parser.add_argument('--soak-hours', type=int, choices=range(73), default=0, metavar='0..72')
    args = parser.parse_args()
    os.umask(0o077)
    args.out.mkdir(parents=True)
    out = args.out.resolve()
    cc = shlex.split(os.environ.get('CC', 'cc'))
    flags = ['-std=c11', '-g', '-O1', '-Wall', '-Wextra', '-Werror', '-Wpedantic']
    if args.sanitize:
        flags += ['-fsanitize=undefined', '-fno-sanitize-recover=all']
    includes = [item for p in (RX, CLOCK, UI, LESSON / 'main', out) for item in ('-I', p)]
    sources = {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest()
               for p in sorted(ROOT.rglob('*')) if p.is_file() and '__pycache__' not in p.parts}
    fixture(out / 'fixture.h')
    join_source = (RX / 'join_nimble.c').read_text()
    callbacks = [('enum { ADMISSION_MTU', 'static const ble_uuid128_t service_id'),
                 ('static bool owned(', 'static int relay_found('),
                 ('static int access_record(', 'static const struct ble_gatt_chr_def'),
                 ('static int mtu_done(', 'static int link_event(')]
    (out / 'admission_callbacks.h').write_text('\n'.join(
        join_source[join_source.index(begin):join_source.index(end)] for begin, end in callbacks))
    admission = out / 'admission'
    subprocess.run([*cc, *flags, *includes, LESSON / 'tests/admission.c', '-o', admission], check=True)
    subprocess.run([admission], check=True)
    policy = out / 'age-policy'
    subprocess.run([*cc, *flags, '-I', RX, RX / 'tracking.c', LESSON / 'validation/age_policy.c', '-o', policy], check=True)
    subprocess.run([policy], check=True)
    port = ROOT / '01_wireless_softpll/ports/esp32s3'
    fake = out / 'owner-includes'
    for name in ('esp_timer.h', 'esp_random.h', 'host/ble_gap.h', 'host/ble_hs.h', 'host/util/util.h',
                 'nimble/nimble_port.h', 'sdkconfig.h', 'freertos/FreeRTOS.h', 'freertos/task.h'):
        (fake / name).parent.mkdir(parents=True, exist_ok=True)
        (fake / name).touch()
    owner = out / 'host-owner'
    subprocess.run([*cc, *flags, *includes, '-I', fake, '-I', port, port / 'radio_math.c',
                    RX / 'direct_wire.c', RX / 'relay_wire.c', LESSON / 'tests/host_owner.c', '-o', owner], check=True)
    for mode in ('auto', 'relay-only'):
        subprocess.run([owner, mode], check=True)
    for rate in (20000000, 80000000):
        exe = out / f'receiver-{rate}'
        subprocess.run([*cc, *flags, *includes, f'-DREF_CLOCK_HZ={rate}', RX / 'direct_wire.c',
                        RX / 'receiver_clock.c', RX / 'relay_wire.c', RX / 'tracking.c', CLOCK / 'ref_clock.c', LESSON / 'tests/receiver.c',
                        '-o', exe], check=True)
        subprocess.run([exe], check=True)
        clock_units = [RX / 'receiver_clock.c', RX / 'tracking.c', CLOCK / 'ref_clock.c']
        soak = out / f'continuity-{rate}'
        subprocess.run([*cc, *flags, *includes, '-O2', f'-DREF_CLOCK_HZ={rate}', '-DPTOB_TIER=1',
                        *clock_units, LESSON / 'tests/continuity.c', '-o', soak], check=True)
        subprocess.run([soak, str(args.soak_hours)], check=True)
        if args.tinycrypt:
            tiny = args.tinycrypt.resolve()
            target = ROOT.parents[1] / 't096'
            proto = target / 'protocol'
            # Exercise the actual Zephyr advertisement assembly with a memory sink.
            publisher = target / 'src/rc_dynamic_transport.inc'
            transport = publisher.read_bytes()
            sources['interop/' + publisher.name] = hashlib.sha256(transport).hexdigest()
            start = transport.index(b'static void slot_hint_update(void) {')
            end = transport.index(b'static void lt_init(void)', start)
            (out / 'publisher.inc').write_bytes(transport[start:end])
            interop = out / f'relay-interop-{rate}'
            external = [proto / 'rc_dynamic.c', proto / 'group_auth.c', target / 'src/rc_boundary.c',
                        *(tiny / 'source' / f'{name}.c' for name in ('hmac','sha256','utils'))]
            for unit in external:
                sources['interop/' + unit.name] = hashlib.sha256(unit.read_bytes()).hexdigest()
            subprocess.run([*cc, *flags, '-Wno-pedantic', *includes, f'-DREF_CLOCK_HZ={rate}',
                            '-I', tiny / 'include', '-I', target / 'include', '-I', proto,
                            *clock_units, RX / 'direct_wire.c', RX / 'relay_wire.c',
                            LESSON / 'validation/relay_interop.c', *external, '-o', interop], check=True)
            subprocess.run([interop], check=True)
    exe = out / 'preview'
    subprocess.run([*cc, *flags, *includes, UI / 'ref_display.c', LESSON / 'main/screen.c',
                    LESSON / 'tests/preview.c', '-o', exe], check=True)
    subprocess.run([exe, out], check=True)
    frames = sorted(out.glob('*.fb'))
    rendered = {frame.stem.split('-', 1)[1]: frame.read_bytes() for frame in frames}
    for name in ('bootstrap', 'sync', 'acquire', 'cold-retry'):
        assert rendered[name] == rendered['waiting'], name
    assert rendered['hot-retry'] == rendered['lost']
    for frame in frames:
        name = frame.stem.split('-', 1)[1]
        path = out / f'w12-{name}.png'
        png(path, [frame.read_bytes()])
        if args.verify_images and name in PUBLISHED:
            assert hashlib.sha256(path.read_bytes()).digest() == hashlib.sha256(
                (LESSON / 'images' / path.name).read_bytes()).digest(), name
    png(out / 'w12-preview.png', [p.read_bytes() for p in frames])
    artifacts = {str(p.relative_to(out)): hashlib.sha256(p.read_bytes()).hexdigest()
                 for p in sorted(out.rglob('*')) if p.is_file()}
    (out / 'receipt.json').write_text(json.dumps({
        'schema': 1, 'lesson': 2, 'status': 'HOST_CHECKS_PASSED',
        'hardware_access': False, 't096_codec': bool(args.tinycrypt),
        'simulated_hours_per_route': args.soak_hours, 'counter_hz': [20000000, 80000000], 'sources': sources, 'artifacts': artifacts,
        'illustrative_frames': len(frames), 'published_images_verified': args.verify_images,
    }, indent=2, sort_keys=True) + '\n')
    print(f'Rendered {len(frames)} W12 states in {out}')


if __name__ == '__main__':
    main()

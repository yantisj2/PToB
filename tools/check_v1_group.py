#!/usr/bin/env python3
"""Cross-decode production G7V4, JOIN5 and GR3 codecs using public test data."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FW = ROOT / 'firmware'
sys.path.insert(0, str(FW / 't096/tests'))
from gm7_fixture import current_wire
from check_v1_images import source_problems


def build(out, target, sdk):
    tiny = sdk / 'components/bt/host/nimble/nimble/ext/tinycrypt'
    base = FW / ('w12' if target == 'corese' else target)
    group = base / ('protocol' if target == 't096' else 'main/r2/r2-g1')
    gm = FW / target / ('protocol' if target in ('t096', 'corese') else 'main/gm7')
    units = [gm / 'gm7_codec.c', tiny / 'src/sha256.c', tiny / 'src/utils.c']
    units.extend(group / (s + '.c') for s in
                 ('group_auth', 'group_join', 'group_precision', 'precision_codec', 'relay_codec'))
    flags = []
    if target == 't096':
        # Compile the production predicate with host-owned clock state.
        service = (base / 'src/rc_dynamic_service.c').read_text()
        start = service.index('static bool precision_map_at(uint64_t tick, struct rc5_stamp *stamp) {')
        end = service.index('\n}', start) + 2
        hold = next(line for line in service.splitlines() if line.startswith('#define RC_FIELD_HOLD_TICKS '))
        (out / 'precision_map.inc').write_text(hold + '\n' + service[start:end] + '\n')
        flags.extend(['-I' + str(out), '-DOWNER', '-I' + str(base / 'include'), '-I' + str(FW / 'mhat/include')])
        units.extend([gm / 'gm7_owner.c', gm / 'role_announcement.c'])
        units.extend([tiny / 'src/hmac.c', gm / 'gm7_control.c'])
    else:
        units.append(base / 'main/g1_hmac.c')
        if target == 'w12':
            flags.append('-DSUBSET')
    exe = out / target
    compiler = [os.getenv('CC', 'clang'), '-std=c11', '-DR2_TZ_WIRE=1',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', *flags,
                    *['-I' + str(p) for p in (gm, group, tiny / 'include', base / 'main')]]
    subprocess.run([*compiler,
                    Path(__file__).with_name('v1_group.c'), *units, '-o', exe],
                   check=True, timeout=60)
    if target != 'corese':
        variants = [()] if target != 't096' else [(), ('-DR2_HT1',), ('-DR2_MHAT',)]
        boundary = [base / 'src/rc_boundary.c', '-DR2_RC_PROFILE'] if target == 't096' else []
        for variant in variants:
            test = out / 'deadlines'
            subprocess.run([*compiler, *boundary, *variant, Path(__file__).with_name('v1_deadlines.c'),
                            *units, '-o', test], check=True, timeout=60)
            subprocess.run([test], check=True, timeout=15)
            print('PASS deadline boundaries', target, *variant, flush=True)
    return exe


def exchange(apps, family, name, reference):
    peers = {k: v for k, v in apps.items() if family == 'gm' or k != 'corese'}
    subset = family == 'gm' and reference[5] > 3
    for sender, exe in peers.items():
        if subset and sender == 'w12':
            print('UNSUPPORTED', name, 'w12 producer ->', ', '.join(k for k in peers if k != sender))
            continue
        wire = subprocess.check_output([exe, 'emit' if family == 'join' else family],
                                       input=reference, timeout=15)
        if family != 'join' and wire != reference:
            raise ValueError(f'{sender} {name} differs from reference')
        for receiver, decoder in peers.items():
            if sender == receiver:
                continue
            result = subprocess.check_output([decoder, family], input=wire, timeout=15)
            if result != (b'' if family == 'join' or subset and receiver == 'w12' else wire):
                raise ValueError(f'{sender} -> {receiver} {name} unexpected result')
    print('PASS', name, 'W12 diagnostic rejected' if subset else 'all ordered pairs')


def reject_retired(apps):
    protocol = FW / 't096/protocol'
    old = json.loads((protocol / 'group_vectors.json').read_text())['vectors']
    pairwise = json.loads((protocol / 'relay_vectors.json').read_text())['valid']
    packets = [old[k] for k in ('relay', 'direct', 'join_accept')]
    packets.extend(row['hex'] for row in pairwise)
    for target in ('t096', 'w12', 'ss3'):
        for packet in packets:
            subprocess.run([apps[target], 'retired'], input=bytes.fromhex(packet),
                           check=True, timeout=15)
        print('PASS', target, len(packets), 'retired packets rejected by JOIN5 and GR3')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True)
    sdk = parser.parse_args().sdk
    issues = source_problems()
    if issues:
        raise ValueError(issues)
    with tempfile.TemporaryDirectory() as directory:
        apps = {t: build(Path(directory), t, sdk) for t in ('t096', 'w12', 'ss3', 'corese')}
        print('SHARED CoreSE JOIN5 and GR3 use W12 sources, no independent pairs')
        reject_retired(apps)
        exchange(apps, 'join', 'JOIN5 request/challenge/proof/accept/busy', b'')
        gr = json.loads((FW / 't096/protocol/v14_vectors.json').read_text())['vectors']
        for name in ('v14_held_relay', 'v14_serving1650_relay'):
            exchange(apps, 'gr', name, bytes.fromhex(gr[name]))
        gm = json.loads((ROOT / 'protocol/gm7_simplified_s2/vectors.json').read_text())
        announce = next(row for row in gm['vectors'] if row['name'] == 'announce')
        seed = current_wire(bytes.fromhex(announce['hex']), bytes.fromhex(gm['public_key_hex']))
        hot = subprocess.check_output([apps['t096'], 'hot'], input=seed, timeout=15)
        exchange(apps, 'gm', 'HOT status', hot)
        zone = subprocess.check_output([apps['t096'], 'zone'], input=seed, timeout=15)
        if zone[162:166] != bytes.fromhex('0200d4fe'):
            raise ValueError('unexpected authenticated zone')
        exchange(apps, 'gm', 'ANN with manual TZ', zone)
        for row in gm['vectors']:
            exchange(apps, 'gm', row['name'], current_wire(bytes.fromhex(row['hex']),
                                                          bytes.fromhex(gm['public_key_hex'])))


if __name__ == '__main__':
    main()

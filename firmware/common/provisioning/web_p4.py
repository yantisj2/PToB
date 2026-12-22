"""Generate or check synthetic browser vectors using the host T096 setup owner."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import hashlib
import json
from pathlib import Path
import struct

from codec import Kind, ROOT, Target
from node_config import stage
from usb_fixture import Client, DEVICE, SECRET, frame, setup_binary, simulator

OUTPUT = Path(__file__).with_suffix('.json')
GROUP = 0xfedcba9876543210
SILICON = f'{DEVICE:016x}'
NAMES = {DEVICE: 'Roof-1', GROUP - 1: 'West 2'}
CONFIG = 'name = "Café"\nboot_mode = "RC"\nbattery_installed = true'


def pages(config=CONFIG, names=NAMES, target=Target.T096, generation=1):
    return stage(config, target, device=DEVICE, generation=generation,
                 group_id=GROUP, epoch=1, psk=SECRET, names=names, map_generation=1)


def exchange(log, ask):
    def record(request, timeout=2):
        reply = ask(request, timeout)
        log.append(dict(request=request.decode('ascii'), reply=reply.decode('ascii')))
        return reply
    return record


def connect(ask):
    return Client(ask, 't096', SILICON, 'test-source')


def successful(binary, records):
    log = []
    with simulator(binary, 't096') as (_, _, ask):
        wire = exchange(log, ask)
        client = connect(wire)
        client.write('E', 0, records[Kind.ENROLL])
        client.write('M', 0, records[Kind.MAP])
        client.send('B')
        # Consume the simulated reset marker and inspect boot before re-entering setup.
        assert ask(b'!boot\n') == b'warm\n'
        assert ask(b'!expire\n') == b'3 2 2 1\n'
        fresh = connect(wire)
        assert fresh.boot != client.boot
        assert fresh.fields['generation'] == fresh.fields['map_generation'] == 1
        assert fresh.fields['storage'] == fresh.fields['map_state'] == 3
    return log


def refusals(binary):
    good = frame(DEVICE, 42, 1, 'A')
    cases = {
        'malformed': (b'P4xx\n', 'FRAME'),
        'bad_crc': (good[:-3] + b'00\n' if good[-3:-1] != b'00' else good[:-3] + b'01\n', 'CRC'),
        'wrong_silicon': (frame(DEVICE + 1, 42, 1, 'A'), 'BIND'),
        'wrong_boot': (frame(DEVICE, 43, 1, 'A'), 'BIND'),
        'wrong_sequence': (frame(DEVICE, 42, 2, 'A'), 'BIND'),
        'stale_generation': (frame(DEVICE, 42, 1, 'E', struct.pack('<Q', 1) + bytes(32)), 'STATE'),
    }
    results = {}
    for name, (request, reason) in cases.items():
        with simulator(binary, 't096') as (_, _, ask):
            log = results[name] = []
            wire = exchange(log, ask)
            connect(wire)
            assert wire(request).endswith(b' ' + reason.encode() + b'\n')
            assert ask(b'!stats\n') == b'0 0 0\n'
    return results


def interrupted(binary, records, op):
    """Drop the link after the first simulated flash write of the selected bank."""
    log = []
    with simulator(binary, 't096') as (_, write, ask):
        wire = exchange(log, ask)
        client = connect(wire)
        if op == 'M':
            client.write('E', 0, records[Kind.ENROLL])
        data = records[Kind.MAP if op == 'M' else Kind.ENROLL]
        client.send(op, bytes(8) + hashlib.sha256(data).digest())
        for i in range(0, len(data), 64):
            client.send('W', data[i:i+64])
        write(b'!mode 5\n')
        commit = frame(DEVICE, 42, client.sequence, 'K', op.encode('ascii'))
        write(commit)
        log.append(dict(request=commit.decode('ascii'), reply=None))
        assert ask(b'!boot\n') == (b'2 0 0 -1\n' if op == 'E' else b'3 2 0 -1\n')
        fresh = connect(wire)
        assert fresh.boot != client.boot
        assert fresh.fields['storage'] == (2 if op == 'E' else 3)
        assert fresh.fields['map_state'] == (1 if op == 'E' else 2)
    return log


def limits():
    full = {i: f'Roof {i}' for i in range(1, 129)}
    accepted = pages(names=full)[Kind.MAP]
    bad = []
    for target, config, names in [
        (Target.T096, CONFIG, {**full, 129: 'Overflow'}),
        (Target.T096, CONFIG, {DEVICE: 'Café'}),
        (Target.T096, CONFIG.replace('RC', 'DC'), NAMES),
        (Target.W12, 'name = "Roof"\nboot_mode = "GM"', NAMES),
        (Target.N30, 'name = "Roof"\nboot_mode = "GM"', NAMES),
    ]:
        try:
            pages(config, names, target)
        except ValueError as error:
            bad.append(dict(target=target.name.lower(), config=config,
                            names=aliases(names), error=str(error)))
        else:
            raise AssertionError('Expected local rejection')
    return dict(maximum=dict(names=aliases(full), sha256=hashlib.sha256(accepted).hexdigest()),
                reject=bad)


def aliases(names):
    return {f'{k:016x}': v for k, v in names.items()}


def generate(binary):
    records = pages()
    flow = successful(binary, records)
    # Host-only large counter example, retaining the firmware JSON number spelling.
    high = 2**53 + 1
    status = json.loads(flow[-1]['reply'])
    status.update(generation=high)
    response = json.dumps(status, separators=(',', ':')) + '\n'
    client = connect(lambda *_: response.encode())
    assert client.fields['generation'] == high
    payload = pages(generation=high + 1)[Kind.ENROLL]
    return dict(schema=1, synthetic=True, target='t096', silicon=SILICON, config=CONFIG,
                group=f'{GROUP:016x}', epoch=1, psk_hex=SECRET.hex(), names=aliases(NAMES),
                records={k.name.lower(): v.hex() for k, v in records.items()},
                provision=flow, refused=refusals(binary),
                interrupted={op: interrupted(binary, records, op) for op in ('E', 'M')},
                limits=limits(), large_counter=dict(reply=response, expected=str(high),
                    enrollment=payload.hex(), begin=frame(DEVICE, int(client.boot, 16), client.sequence,
                        'E', struct.pack('<Q', high) + hashlib.sha256(payload).digest()).decode()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('deps', type=Path)
    parser.add_argument('--write', action='store_true', help='Replace checked-in synthetic vectors')
    args = parser.parse_args()
    with setup_binary(ROOT/'firmware/t096', 't096', args.deps.resolve(),
                      sanitizers="undefined") as binary:
        data = (json.dumps(generate(binary), indent=2, sort_keys=True) + '\n').encode()
    if args.write:
        OUTPUT.write_bytes(data)
    elif data != OUTPUT.read_bytes():
        raise SystemExit('P4 fixture mismatch. Inspect changes before regenerating.')
    print('T096 simulated USB vectors', 'written' if args.write else 'verified')

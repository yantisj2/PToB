#!/usr/bin/env python3
"""Read one Heltec diagnostic page over an already reviewed USB binding. Jonathan Yantis, MIT."""
import argparse
import json
from pathlib import Path
import sys
import time
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'w12/tools'))
from framed_console import fields, fresh_nonce, require


def decode(raw, page, nonce, factory, build, source, session=None):
    body, end = raw[raw.index(b'\nW12_V12_BEGIN '):].split(b'W12_V12_END ', 1)
    end = b'W12_V12_END ' + end.split(b'\n', 1)[0]
    lines = body.decode('ascii').splitlines()
    begin, final = fields(lines[1]), fields(end.decode('ascii'))
    require(begin['nonce'] == nonce == final['nonce'] and begin['ticket'] == final['ticket'],
            'Stale or mixed frame')
    require(begin['factory'] == factory and begin['build'] == build and begin['source'] == source
            and (session is None or begin['session'] == session), 'Device or session changed')
    require(int(final['crc32'], 16) == zlib.crc32(body) and
            int(final['end_crc32'], 16) == zlib.crc32(body + end.rsplit(b' end_crc32=', 1)[0]),
            'Corrupt frame')
    require(int(begin['request_us']) <= int(final['completed_us']) < int(begin['deadline_us'])
            and final['body_driver_drained'] == '1', 'Incomplete delivery')
    require(int(final['rows']) == 9 and [x.split()[0] for x in lines[2:]] ==
            ['HV4_FAULTS'] + [f'HV4_EVENT{i}' for i in range(8)], 'Wrong rows')
    summary = fields(lines[2])
    require(int(summary['page']) == page, 'Wrong page')
    return dict(begin=begin, summary=summary, events=[fields(x) for x in lines[3:]], end=final)


def main():
    import serial
    from serial.tools.list_ports import comports
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('bundle', type=Path)
    parser.add_argument('page', type=int, choices=range(137), metavar='0..136')
    args = parser.parse_args()
    receipt = json.loads((args.bundle / 'receipt.json').read_text())
    factory = json.loads((args.bundle / 'local/device.json').read_text())['factory_mac']
    require(receipt['binding'] == 'FACTORY_MAC' and receipt['gm7_serving'], 'Expected primary image')
    port, = [p.device for p in comports() if p.vid == 0x303a and p.pid == 0x1001
             and str(p.serial_number).lower() == factory]
    nonce = fresh_nonce()
    with serial.Serial(port, 115200, exclusive=True, timeout=.025) as link:
        link.write(f'v12 faults {nonce} {args.page}\n'.encode('ascii'))
        until = time.monotonic() + 1.6
        raw = b''
        while time.monotonic() < until and len(raw) < 16384:
            raw += link.read(link.in_waiting or 1)
            if b'W12_V12_END ' in raw and b'\n' in raw.split(b'W12_V12_END ', 1)[1]:
                print(json.dumps(decode(raw, args.page, nonce, factory, receipt['build_id'],
                                        receipt['public_commit']), indent=2))
                return
        raise TimeoutError('Missing complete fault frame')


if __name__ == '__main__':
    main()

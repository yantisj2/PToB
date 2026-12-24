"""Check the LoRa profile draft and reproduce its two schedule tables."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EDITION = 'papers/editions/lora-profiles-2026-12-24'


def check(ok, label):
    if not ok:
        raise ValueError(label)


def airtime(sf, size):
    """Return microseconds for the explicit-header, CRC, CR 4/8 candidate."""
    # 500 kHz, 12-symbol preamble, low data rate optimization disabled.
    symbol_us = (1 << sf) * 2
    blocks = (8 * size - 4 * sf + 28 + 16 + 4 * sf - 1) // (4 * sf)
    payload_symbols = 8 + 8 * max(0, blocks)
    return (12 + 4 + payload_symbols) * symbol_us + symbol_us // 4


def main():
    approval = json.loads((ROOT / (EDITION + '-publication.json')).read_bytes())
    check(approval['status'] == 'APPROVED_FOR_PUBLIC_DRAFT_REVIEW', 'Approval status')
    record = (ROOT / (EDITION + '.json')).read_bytes()
    check(hashlib.sha256(record).hexdigest() == approval['edition_sha256'], 'Edition digest')
    edition = json.loads(record)
    check(edition['edition'] == approval['reviewed_version'] == 'Draft 2', 'Reviewed edition')
    for label in ('source', 'pdf'):
        path = approval['canonical_' + label]
        entry, = (item for item in edition['files'] if item['path'] == path)
        check(entry['sha256'] == approval['reviewed_' + label + '_sha256'], path)

    draft = json.loads((ROOT / (EDITION + '-draft-3.json')).read_bytes())
    check(draft['edition'] == 'Draft 3' and draft['status'] == 'AUTHOR_REVIEW_DRAFT',
          'Draft status')
    for label in ('source', 'pdf'):
        path = approval['canonical_' + label]
        entry, = (item for item in draft['files'] if item['path'] == path)
        data = (ROOT / path).read_bytes()
        check(len(data) == entry['bytes'], path)
        check(hashlib.sha256(data).hexdigest() == entry['sha256'], path)

    source = (ROOT / approval['canonical_source']).read_text(encoding='utf-8')
    for profile in ('MR', 'SR'):
        bench = draft['bench'][profile]
        a, b, c = bench['rolling_prediction_rms_ns']
        check(f'{a}, {b} and {c} ns on {profile}' in source, profile + ' prediction RMS')
        check(min(8, bench['pairs_per_receiver'] - 2) == bench['window'], profile + ' window')
    rows = []
    for name, sf, period, meta, wait in [('LR', 11, 30, 360, 2.5),
                                         ('MR', 10, 15, 360, 2.5),
                                         ('SR', 8, 5, 180, 0.3)]:
        n, m = 3600 // period, 3600 // meta
        pair = airtime(sf, 24) + airtime(sf, 32)
        control = airtime(sf, 112)
        hour = (n * pair + m * control + 10000 * (2 * n + m)) / 1e6
        age = wait + pair / 1e6
        peak = period + age
        row = [f'{(1 << sf) / 500:.3f}', str(period), str(n), str(meta),
               f'{pair / 1000:.3f}', f'{control / 1000:.3f}', f'{hour:.5f}',
               f'{age:.3f}', f'{peak:.3f}', f'{peak + period:.3f}',
               str(6 * period), f'{1000 / peak:.2f}']
        rows.append(row)
        print(name, *row)
    for cells in zip(*rows):
        line = ' & ' + ' & '.join(cells) + r'\\'
        check(line in source, 'Missing calculated row ' + line)
    print('Draft files, bench summary and profile calculations verified.')


if __name__ == '__main__':
    main()

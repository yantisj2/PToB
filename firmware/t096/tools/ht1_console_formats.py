"""Generate the HT1 byte-pair dictionary for long USB reply formats."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT

import ast
from collections import Counter
from pathlib import Path
import re
import sys


def generate(source):
    calls = re.findall(
        r'\br2_console_snprintf\(\s*[^,\n]+,\s*[^,\n]+,\s*(\w+)\s*,\s*'
        r'("(?:[^"\\\n]|\\.)*")\s*,',
        source,
    )
    if not calls or len(calls) != source.count('r2_console_snprintf('):
        raise ValueError('Expected an identifier and one literal for each compact console format')
    formats = {name: ast.literal_eval(literal).encode('ascii') for name, literal in calls}
    if len(formats) != len(calls) or any(b'\0' in value for value in formats.values()):
        raise ValueError('Duplicate name or embedded NUL in a console format')
    longest = max(map(len, formats.values())) + 1
    if longest > 1536:
        raise ValueError('Console format exceeds the HT1 stack budget')

    packed = formats.copy()
    pairs = []
    expansions = [bytes((literal,)) for literal in range(128)]
    depths = [0] * 128
    for token in range(128, 256):
        counts = Counter(pair for value in packed.values() for pair in zip(value, value[1:]))
        if not counts:
            break
        left, right = max(counts, key=lambda pair: (counts[pair], pair))
        if counts[left, right] <= 2:
            break
        pair = bytes((left, right))
        packed = {name: value.replace(pair, bytes((token,))) for name, value in packed.items()}
        pairs.append(pair)
        expansions.append(expansions[left] + expansions[right])
        depths.append(1 + max(depths[left], depths[right]))

    if any(b''.join(expansions[token] for token in value) != formats[name]
           for name, value in packed.items()):
        raise ValueError('Compact format failed its byte-for-byte round trip')
    output = [
        '/* Generated from main.c by ht1_console_formats.py. */',
        f'#define R2_CONSOLE_FORMAT_BYTES {longest}',
        f'#define R2_CONSOLE_FORMAT_DEPTH {max(depths)}',
        'static const uint8_t r2_console_pairs[][2] = {',
        *[f' {{{left},{right}}},' for left, right in pairs],
        '};',
    ]
    for name, value in packed.items():
        output += [f'static const uint8_t r2_console_{name}[] = {{']
        value += b'\0'
        output += [' ' + ','.join(map(str, value[at:at + 24])) + ','
                   for at in range(0, len(value), 24)]
        output += ['};']
    return '\n'.join(output) + '\n'


if __name__ == '__main__':
    source, output = map(Path, sys.argv[1:])
    output.write_text(generate(source.read_text()))

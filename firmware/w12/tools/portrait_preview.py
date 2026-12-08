#!/usr/bin/env python3
"""Render synthetic W12 snapshots with the production OLED renderer. Host only.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
import hashlib
import json
import os
import shlex
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

APP = Path(__file__).resolve().parents[1]
WIDTH, HEIGHT = 64, 128
PAGES = ("clock", "precision", "lora", "menu")
CLOCKS = ("direct", "clock", "relay2", "hold")
STATES = ("hold", "fallback", "training", "power")
DEEP = ("RC3-clock", "RC3-precision", "RC4-clock", "RC4-precision", "wait", "hold")
SAVERS = tuple(f"saver-{i}" for i in range(4))
# 1/2 and 4/5 illustrate normal and reduced contrast on the fixed green/blue glass.
PALETTE = bytes.fromhex("040a0d 9ae980 52c9ff eeeee8 6fa95c 3c91b8")


def portrait(native, dim=False):
    """Read the actual SSD1315 page bytes in the approved physical mounting."""
    if len(native) != 1024:
        raise ValueError("expected a 128 × 64 one-bit page buffer")
    pixels = bytearray(WIDTH * HEIGHT)
    for y in range(HEIGHT):
        for x in range(WIDTH):
            col, row = 127 - y, x
            if native[(row // 8) * 128 + col] & (1 << (row % 8)):
                pixels[y * WIDTH + x] = (1 if x < 16 else 2) + (3 if dim else 0)
    return pixels


def png(path, width, height, pixels):
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data)))

    rows = b"".join(b"\0" + pixels[y:y+width] for y in range(0, len(pixels), width))
    path.write_bytes(b"\x89PNG\r\n\x1a\n"
                     + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 3, 0, 0, 0))
                     + chunk(b"PLTE", PALETTE)
                     + chunk(b"tEXt", b"Origin\0W12 production framebuffer. Synthetic host snapshots.")
                     + chunk(b"IDAT", zlib.compress(rows, 9))
                     + chunk(b"IEND", b""))


def board(path, frames, *, gap=20):
    """Nearest-neighbor OLED views on a neutral margin."""
    scale = 4
    width = gap + (WIDTH * scale + gap) * len(frames)
    height = HEIGHT * scale + 2 * gap
    pixels = bytearray([3]) * (width * height)
    for column, frame in enumerate(frames):
        x = gap + column * (WIDTH * scale + gap)
        for y in range(HEIGHT):
            row = frame[y*WIDTH:(y+1)*WIDTH]
            expanded = b"".join(bytes([pixel]) * scale for pixel in row)
            for offset in range(scale):
                start = (gap + y * scale + offset) * width + x
                pixels[start:start+len(expanded)] = expanded
    png(path, width, height, pixels)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="fresh output directory")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        exe = Path(tmp) / "portrait-preview"
        deps = Path(tmp) / "inputs.d"
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O2",
                        "-MMD", "-MF", deps, "-MT", "fixture",
                        "-I", APP/"main", "-I", APP/"legacy", APP/"tools/portrait_preview.cpp",
                        "-o", exe], check=True)
        subprocess.run([exe, out], check=True)
        inputs = shlex.split(deps.read_text().split(":", 1)[1].replace("\\\n", " "))
        root = APP.parents[1]
        paths = {Path(name).resolve() for name in inputs} | {Path(__file__).resolve()}
        sources = {str(path.relative_to(root)): hashlib.sha256(path.read_bytes()).hexdigest()
                   for path in sorted(paths)}
    frames = {}
    for name in dict.fromkeys(PAGES + CLOCKS + STATES + DEEP + SAVERS + ("gnss", "gnss-shadow")):
        frames[name] = portrait((out / f"{name}.bin").read_bytes(), dim=name in SAVERS)
        png(out / f"{name}.png", WIDTH, HEIGHT, frames[name])
    for name in PAGES + ("gnss-shadow",):
        board(out / f"w12-{name}-preview.png", [frames[name]], gap=0)
    for name, group in (("deep-chain", DEEP), ("w12-portrait", PAGES), ("clock-sources", CLOCKS), ("states", STATES),
                        ("w12-screensaver", ("clock", SAVERS[0], SAVERS[3]))):
        board(out / f"{name}.png", [frames[key] for key in group])
    hashes = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(out.glob("*"))}
    (out/"preview.json").write_text(json.dumps({
        "scope": "W12_PRODUCTION_RENDERER_SYNTHETIC_FRAMES", "hardware_access": False,
        "dimensions": [WIDTH, HEIGHT], "sources": sources, "sha256": hashes,
    }, indent=2) + "\n")


if __name__ == "__main__":
    main()

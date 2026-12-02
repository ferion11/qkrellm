#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the moon plugin's picture frames: moon-00.png .. moon-31.png, 96 x 96 RGBA.

Frame f shows the moon at f/32 of its cycle (0 new, 8 first quarter, 16 full, 24 last
quarter), northern view: lit on the right while waxing. The shading is the one of
moon_draw() in plugins/moon/mooncore.c (pale lit side with a darker limb, dim dark side,
soft terminator, antialiased edge) plus a few darker "seas". Made for qkrellm, from
nothing but this script: no picture is copied from elsewhere. Standard library only, and
the output is deterministic (the frames are committed; rerun after changing this file):

    python3 tools/moon-frames.py plugins/moon/frames
"""

import math
import struct
import sys
import zlib
from pathlib import Path

FRAMES = 32
SIZE = 96

# Darker plains (x, y, radius) on the unit disc, y down; loosely where the large maria are.
SEAS = (
    (-0.28, -0.36, 0.30),
    (0.12, -0.30, 0.20),
    (0.32, -0.04, 0.24),
    (0.64, -0.24, 0.13),
    (0.50, 0.22, 0.17),
    (-0.16, 0.38, 0.22),
    (-0.56, 0.02, 0.34),
    (-0.10, 0.08, 0.14),
)


def clamp01(v):
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


def sea(nx, ny):
    """0 on highlands, up to ~0.2 inside a sea (smooth edges)."""
    depth = 0.0
    for sx, sy, r in SEAS:
        d2 = ((nx - sx) ** 2 + (ny - sy) ** 2) / (r * r)
        depth = max(depth, math.exp(-d2 * 0.9))
    return 0.20 * depth


def frame(index):
    cycle = index / FRAMES
    waxing = cycle < 0.5
    elongation = 2.0 * math.pi * (cycle if waxing else 1.0 - cycle)
    sx = (1.0 if waxing else -1.0) * math.sin(elongation)
    sz = -math.cos(elongation)
    radius = SIZE / 2.0 - 1.0
    centre = SIZE / 2.0
    rows = []
    for y in range(SIZE):
        row = bytearray([0])  # PNG filter: none
        for x in range(SIZE):
            nx = (x + 0.5 - centre) / radius
            ny = (y + 0.5 - centre) / radius
            r2 = nx * nx + ny * ny
            edge = clamp01((1.0 - math.sqrt(r2)) * radius + 0.5)
            if edge <= 0.0:
                row += b"\0\0\0\0"
                continue
            nz = math.sqrt(1.0 - r2) if r2 < 1.0 else 0.0
            light = clamp01((nx * sx + nz * sz) * 4.0)
            limb = 0.75 + 0.25 * nz
            shade = 1.0 - sea(nx, ny)
            lit = (232.0 * limb * shade, 228.0 * limb * shade, 216.0 * limb * shade)
            dark = (52.0, 54.0, 62.0)
            for c in range(3):
                row.append(round(dark[c] + (lit[c] - dark[c]) * light))
            row.append(round(edge * 255.0))
        rows.append(bytes(row))
    return png(SIZE, SIZE, b"".join(rows))


def png(width, height, raw):
    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)  # 8-bit RGBA
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", header)
        + chunk(b"IDAT", zlib.compress(raw, 9))
        + chunk(b"IEND", b"")
    )


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: moon-frames.py OUTPUT_DIR")
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    for index in range(FRAMES):
        (out / f"moon-{index:02d}.png").write_bytes(frame(index))


if __name__ == "__main__":
    main()

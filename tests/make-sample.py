#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes a PNG with made-up generation settings, to try the panel. Usage: make-sample.py FILE"""
import struct
import sys
import zlib

WIDTH, HEIGHT = 1024, 768
SETTINGS = (
    "a lighthouse on a cliff at dusk, storm clouds, long exposure, <lora:oil-painting:0.7>, "
    + "waves, seagulls, distant ships, warm light in the window, " * 6
    + "\nNegative prompt: blurry, lowres, watermark"
    + "\nSteps: 28, Sampler: DPM++ 2M Karras, CFG scale: 6.5, Seed: 853927164205518, Size: 1024x768, Model: sampleModel_v1"
)


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


rows = b"".join(b"\0" + bytes((40 + y // 8, 60 + y // 6, 110 + y // 10)) * WIDTH for y in range(HEIGHT))
with open(sys.argv[1], "wb") as f:
    f.write(b"\x89PNG\r\n\x1a\n")
    f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", WIDTH, HEIGHT, 8, 2, 0, 0, 0)))
    f.write(chunk(b"tEXt", b"parameters\0" + SETTINGS.encode("latin-1")))
    f.write(chunk(b"IDAT", zlib.compress(rows)))
    f.write(chunk(b"IEND", b""))

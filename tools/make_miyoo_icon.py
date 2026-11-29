#!/usr/bin/env python3
"""Draws the Miyoo Mini app icon (src/platform/miyoo/package/icon.png): a bevelled T piece
in the game's colours on a transparent background. Standard library only.

Usage: python3 tools/make_miyoo_icon.py [out.png]
"""
import struct
import sys
import zlib

SIZE = 80
BLOCK = 24
BEVEL = 3
# palette.h, T piece: base, light, dark; plus the ink outline.
BASE, LIGHT, DARK = (178, 74, 224), (222, 160, 250), (100, 30, 140)
INK = (26, 28, 44)
CELLS = [(0, 0), (1, 0), (2, 0), (1, 1)]  # a T, flat side up


def pixels():
    img = [[(0, 0, 0, 0)] * SIZE for _ in range(SIZE)]
    x0 = (SIZE - 3 * BLOCK) // 2
    y0 = (SIZE - 2 * BLOCK) // 2
    for cx, cy in CELLS:
        for y in range(BLOCK):
            for x in range(BLOCK):
                if x == 0 or y == 0 or x == BLOCK - 1 or y == BLOCK - 1:
                    c = INK
                elif x <= BEVEL or y <= BEVEL:
                    c = LIGHT if x + y < BLOCK else DARK
                elif x >= BLOCK - 1 - BEVEL or y >= BLOCK - 1 - BEVEL:
                    c = DARK
                else:
                    c = BASE
                img[y0 + cy * BLOCK + y][x0 + cx * BLOCK + x] = c + (255,)
    return img


def png(img):
    raw = b"".join(b"\0" + bytes(v for px in row for v in px) for row in img)

    def chunk(tag, data):
        body = tag + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    header = struct.pack(">IIBBBBB", SIZE, SIZE, 8, 6, 0, 0, 0)  # 8-bit RGBA
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "src/platform/miyoo/package/icon.png"
    with open(out, "wb") as f:
        f.write(png(pixels()))

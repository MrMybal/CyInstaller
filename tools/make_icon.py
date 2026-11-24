"""Generates assets/cyinstaller.ico, the default icon of cyinstall-ui.exe and of the setups.

A rounded square in the CyUI orange accent with a white "download into a tray" glyph.
Pure Python (no dependency): each size is supersampled 4x and stored as PNG inside the ICO.
Usage: python tools/make_icon.py
"""
import math
import os
import struct
import zlib

ACCENT = (0xE8, 0x7A, 0x2E)
WHITE = (0xFF, 0xFF, 0xFF)
SIZES = [16, 20, 24, 32, 40, 48, 64, 256]
SS = 4


def coverage_rounded_rect(x, y, x0, y0, x1, y1, r):
    cx = min(max(x, x0 + r), x1 - r)
    cy = min(max(y, y0 + r), y1 - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r


def in_glyph(u, v):
    """u, v in [0, 1]: arrow pointing down into an open tray."""
    # Arrow shaft
    if 0.44 <= u <= 0.56 and 0.18 <= v <= 0.52:
        return True
    # Arrow head (triangle)
    if 0.40 <= v <= 0.64:
        half = (0.64 - v) / 0.24 * 0.20
        if abs(u - 0.5) <= half:
            return True
    # Tray: bottom bar and two side posts
    if 0.70 <= v <= 0.80 and 0.20 <= u <= 0.80:
        return True
    if 0.56 <= v <= 0.80 and (0.20 <= u <= 0.30 or 0.70 <= u <= 0.80):
        return True
    return False


def render(size):
    big = size * SS
    margin = big * 0.06
    radius = big * 0.22
    rows = []
    for y in range(size):
        row = bytearray()
        for x in range(size):
            acc = [0, 0, 0, 0]
            for sy in range(SS):
                for sx in range(SS):
                    px = x * SS + sx + 0.5
                    py = y * SS + sy + 0.5
                    if not coverage_rounded_rect(px, py, margin, margin, big - margin, big - margin, radius):
                        continue
                    u = (px - margin) / (big - 2 * margin)
                    v = (py - margin) / (big - 2 * margin)
                    c = WHITE if in_glyph(u, v) else ACCENT
                    acc[0] += c[0]
                    acc[1] += c[1]
                    acc[2] += c[2]
                    acc[3] += 255
            n = SS * SS
            a = acc[3] // n
            if a == 0:
                row += bytes((0, 0, 0, 0))
            else:
                k = acc[3] / 255
                row += bytes((int(acc[0] / k), int(acc[1] / k), int(acc[2] / k), a))
        rows.append(bytes(row))
    return rows


def png(size, rows):
    raw = b"".join(b"\x00" + r for r in rows)

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main():
    images = [png(s, render(s)) for s in SIZES]
    header = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    entries = b""
    for s, data in zip(SIZES, images):
        entries += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    out = os.path.join(os.path.dirname(__file__), "..", "assets", "cyinstaller.ico")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "wb") as f:
        f.write(header + entries + b"".join(images))
    print("written", os.path.abspath(out))


if __name__ == "__main__":
    main()

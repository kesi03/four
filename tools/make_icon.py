#!/usr/bin/env python3
"""Draw the FOUR SEASONS icon as a 960x540 PNG using only the Python stdlib.

Dark panel, four vertical motor columns in the motors' colours, each with
a knob and a waveform band -- the four engines at a glance, readable small.
No text.  python tools/make_icon.py  ->  firmware/four/icon.png
"""
import math
import struct
import zlib
from pathlib import Path

W, H = 960, 540
OUT = Path(__file__).resolve().parent.parent / "firmware" / "four" / "icon.png"
BG = (13, 10, 18)
PANEL = (24, 18, 32)
PANEL2 = (34, 26, 46)
CREAM = (255, 243, 220)
MOTORS = [(255, 180, 84), (255, 90, 78), (78, 168, 255), (185, 135, 255)]


def blank():
    px = bytearray(W * H * 3)
    for y in range(H):
        for x in range(W):
            i = (y * W + x) * 3
            px[i], px[i + 1], px[i + 2] = BG
    return px


def put(px, x, y, c):
    if 0 <= x < W and 0 <= y < H:
        i = (y * W + x) * 3
        px[i], px[i + 1], px[i + 2] = c


def blend(px, x, y, c, a):
    if 0 <= x < W and 0 <= y < H:
        i = (y * W + x) * 3
        for k in range(3):
            px[i + k] = int(px[i + k] * (1 - a) + c[k] * a)


def rect(px, x, y, w, h, c):
    for yy in range(y, y + h):
        for xx in range(x, x + w):
            put(px, xx, yy, c)


def disc(px, cx, cy, r, c, ring=0):
    for y in range(int(cy - r - 1), int(cy + r + 2)):
        for x in range(int(cx - r - 1), int(cx + r + 2)):
            d = math.hypot(x - cx, y - cy)
            if d <= r:
                put(px, x, y, c)
            elif ring and d <= r + ring:
                blend(px, x, y, c, 0.35)


def frame(px, x, y, w, h, c, t=3):
    rect(px, x, y, w, t, c)
    rect(px, x, y + h - t, w, t, c)
    rect(px, x, y, t, h, c)
    rect(px, x + w - t, y, t, h, c)


def wave(px, x0, x1, cy, amp, freq, phase, c, thick=5):
    for x in range(x0, x1):
        t = (x - x0) / max(1, x1 - x0)
        v = math.sin(6.283185307 * (t * freq + phase))
        y = cy + int(v * amp)
        for dy in range(-thick // 2, thick // 2 + 1):
            put(px, x, y + dy, c)


def main():
    px = blank()
    # outer panel + frame
    rect(px, 28, 28, W - 56, H - 56, PANEL)
    frame(px, 28, 28, W - 56, H - 56, PANEL2, 4)
    rect(px, 28, 28, W - 56, 6, (255, 243, 220))
    # four motor columns
    col_w = (W - 120) // 4
    for m, col in enumerate(MOTORS):
        x0 = 60 + m * col_w
        cx = x0 + col_w // 2
        # column card
        rect(px, x0 + 14, 90, col_w - 28, 360, PANEL2)
        rect(px, x0 + 14, 90, col_w - 28, 10, col)
        # knob
        disc(px, cx, 170, 52, (16, 12, 22), ring=10)
        disc(px, cx, 170, 44, col)
        disc(px, cx, 170, 30, (20, 16, 28))
        # pointer dot at ~1 o'clock on the knob ring
        disc(px, cx + 31, 170 - 31, 6, CREAM)
        # waveform band
        wave(px, x0 + 34, x0 + col_w - 34, 320, 52 - m * 6, 2.0 + m * 0.5, m * 0.17, col, 6)
        # four fader ticks
        for k in range(4):
            rect(px, cx - 40 + k * 22, 405, 10, 22, col)
        # bottom strip
        rect(px, x0 + 14, 442, col_w - 28, 8, col)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    raw = bytearray()
    for y in range(H):
        raw.append(0)
        raw.extend(px[y * W * 3:(y + 1) * W * 3])
    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
           + chunk(b"IEND", b""))
    OUT.write_bytes(png)
    print("wrote", OUT, len(png), "bytes")


if __name__ == "__main__":
    main()

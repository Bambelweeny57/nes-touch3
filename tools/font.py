#!/usr/bin/env python3
"""Make the menu's fonts from DejaVu Sans Bold, and its icons (drawn here) -> main/font.bin
(layout: see main/gfx.c)

    PYTHONPATH=<folder with Pillow> ~/.platformio/penv/Scripts/python.exe tools/font.py
"""
import math
import os
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

FONT = os.environ.get("FONT", "C:/Program Files/FreeCAD 1.0/bin/Lib/site-packages/matplotlib/mpl-data/fonts/ttf/DejaVuSans-Bold.ttf")
SIZES = (14, 20)


ICON = 24                               # pixels square
U = 8                                   # drawn on 32 x 32 points, each this large, then reduced


def icon(draw):
    img = Image.new("L", (32 * U, 32 * U))
    d = ImageDraw.Draw(img)

    def s(*v):
        return [x * U for x in v]
    draw(d, s)
    return img.resize((ICON, ICON), Image.LANCZOS)


def gear(d, s):
    for i in range(8):
        a = math.radians(i * 45)
        c, n = math.cos(a), math.sin(a)
        pts = [(8, -3.6), (14.6, -2.5), (14.6, 2.5), (8, 3.6)]
        d.polygon([v for x, y in pts for v in s(16 + x * c - y * n, 16 + x * n + y * c)], fill=255)
    d.ellipse(s(5.2, 5.2, 26.8, 26.8), fill=255)
    d.ellipse(s(11, 11, 21, 21), fill=0)


def reset(d, s):
    d.arc(s(4, 4, 28, 28), -40, 250, fill=255, width=4 * U)
    d.polygon(s(3.2, 3.4, 16.6, 1.4, 11.4, 13.4), fill=255)


def speaker(d, s):
    d.polygon(s(2, 12, 8, 12, 15, 5, 15, 27, 8, 20, 2, 20), fill=255)
    for r in (6.5, 12):
        d.arc(s(15 - r, 16 - r, 15 + r, 16 + r), -48, 48, fill=255, width=int(2.6 * U))


def sun(d, s):
    d.ellipse(s(9.5, 9.5, 22.5, 22.5), fill=255)
    for i in range(8):
        a = math.radians(i * 45)
        d.line(s(16 + 9.5 * math.cos(a), 16 + 9.5 * math.sin(a), 16 + 14 * math.cos(a), 16 + 14 * math.sin(a)),
               fill=255, width=3 * U)


def gauge(d, s):
    d.ellipse(s(2, 2, 30, 30), fill=255)
    d.ellipse(s(5, 5, 27, 27), fill=0)
    d.polygon(s(14.4, 14.6, 23.5, 8.5, 17.6, 17.4), fill=255)
    d.ellipse(s(13.2, 13.2, 18.8, 18.8), fill=255)
    d.rounded_rectangle(s(11.5, 21.3, 20.5, 23.7), U, fill=255)


def tick(d, s):
    d.line(s(5, 17, 12.5, 25, 27, 8), fill=255, width=int(4.6 * U), joint="curve")


def left(d, s):
    d.line(s(20, 6, 10, 16, 20, 26), fill=255, width=int(4.4 * U), joint="curve")


def right(d, s):
    d.line(s(12, 6, 22, 16, 12, 26), fill=255, width=int(4.4 * U), joint="curve")


def folder(d, s):
    d.rounded_rectangle(s(2, 5, 14, 14), 2 * U, fill=255)
    d.rounded_rectangle(s(2, 8.5, 30, 27), int(2.5 * U), fill=255)
    d.rectangle(s(2, 11.6, 30, 12.8), fill=0)


def play(d, s):
    d.polygon(s(8, 4, 27, 16, 8, 28), fill=255)


def up(d, s):
    d.line(s(6, 21, 16, 11, 26, 21), fill=255, width=int(4.4 * U), joint="curve")


def pad(d, s):                          # our controller: a cross, two dark pills, two round buttons
    d.rounded_rectangle(s(0.5, 7, 31.5, 25), 2 * U, fill=255)
    d.rectangle(s(5, 14.6, 12.2, 17.8), fill=0)
    d.rectangle(s(7, 12.6, 10.2, 19.8), fill=0)
    d.rectangle(s(14, 17, 18, 19.4), fill=0)
    for x in (22, 27.4):
        d.ellipse(s(x - 2.2, 14.4, x + 2.2, 18.8), fill=0)


def screen(d, s):
    d.rounded_rectangle(s(2, 4, 30, 23), 2 * U, fill=255)
    d.rectangle(s(5, 7, 27, 20), fill=0)
    d.rectangle(s(9, 26, 23, 28.6), fill=255)


def globe(d, s):
    d.ellipse(s(3, 3, 29, 29), fill=255)
    d.ellipse(s(5.6, 5.6, 26.4, 26.4), fill=0)
    d.ellipse(s(10, 3, 22, 29), fill=255)
    d.ellipse(s(12.4, 5.6, 19.6, 26.4), fill=0)
    d.rectangle(s(4, 14.8, 28, 17.2), fill=255)


def gun(d, s):                          # a sight
    d.ellipse(s(5, 5, 27, 27), fill=255)
    d.ellipse(s(8, 8, 24, 24), fill=0)
    for r in ((14.7, 1, 17.3, 11), (14.7, 21, 17.3, 31), (1, 14.7, 11, 17.3), (21, 14.7, 31, 17.3)):
        d.rectangle(s(*r), fill=255)


def turn(d, s):                         # two arrows, half a turn
    for a in (200, 20):
        d.arc(s(4, 4, 28, 28), a, a + 125, fill=255, width=int(3.4 * U))
    d.polygon(s(21.5, 12.5, 31.5, 13.5, 27.6, 3.6), fill=255)
    d.polygon(s(10.5, 19.5, 0.5, 18.5, 4.4, 28.4), fill=255)


def bolt(d, s):                         # small: it goes over the battery
    d.polygon(s(18.5, 7, 10.5, 17.2, 15.4, 17.2, 13.5, 25, 21.5, 14.8, 16.6, 14.8), fill=255)


def usb(d, s):                          # the trident, lying down; low enough for the line under the logo
    d.ellipse(s(0.5, 12.5, 7.5, 19.5), fill=255)
    d.line(s(4, 16, 26, 16), fill=255, width=int(2.4 * U))
    d.polygon(s(25, 12.2, 31.5, 16, 25, 19.8), fill=255)
    d.line(s(8.5, 16, 13, 9.5, 18, 9.5), fill=255, width=int(2.2 * U), joint="curve")
    d.ellipse(s(16.5, 6.7, 22.1, 12.3), fill=255)
    d.line(s(12.5, 16, 17, 22.5, 21, 22.5), fill=255, width=int(2.2 * U), joint="curve")
    d.rectangle(s(19.5, 20, 24.5, 25), fill=255)


ICONS = [play, pad, gear, reset, speaker, sun, screen, globe, gun, turn, gauge, tick, left, right, up, folder, bolt, usb]     # 1, 2...: main/gfx.h


def pack(img):                          # 4 bits a pixel, the left one in the high half
    w, h = img.size
    px = img.tobytes()
    out = b""
    for y in range(h):
        row = [px[y * w + x] >> 4 for x in range(w)] + [0]
        out += bytes(row[x] << 4 | row[x + 1] for x in range(0, w, 2))
    return out


def finish(height, ascent, table, bits):
    assert len(bits) < 65536
    return struct.pack("<BBH", height, ascent, len(bits)) + table + bits + b"\0" * (-len(bits) % 4)


def make_icons():
    table, bits = b"", b""
    for code in range(128):
        if 1 <= code <= len(ICONS):
            table += struct.pack("<HBBbbBB", len(bits), ICON, ICON, 0, 0, ICON, 0)
            bits += pack(icon(ICONS[code - 1]))
        else:
            table += bytes(8)
    return finish(ICON, ICON, table, bits)


def make(size):
    font = ImageFont.truetype(FONT, size)
    ascent, descent = font.getmetrics()
    table, bits = b"", b""
    for code in range(128):
        ch = chr(code) if 32 <= code < 127 else None
        if ch is None:
            table += struct.pack("<HBBbbBB", 0, 0, 0, 0, 0, 0, 0)
            continue
        x0, y0, x1, y1 = font.getbbox(ch)
        w, h = max(0, x1 - x0), max(0, y1 - y0)
        table += struct.pack("<HBBbbBB", len(bits), w, h, x0, y0, round(font.getlength(ch)), 0)
        if not w or not h:
            continue
        img = Image.new("L", (w, h))
        ImageDraw.Draw(img).text((-x0, -y0), ch, font=font, fill=255)
        bits += pack(img)
    return finish(ascent + descent, ascent, table, bits)


out = Path(__file__).resolve().parents[1] / "main" / "font.bin"
out.write_bytes(b"".join([make(s) for s in SIZES] + [make_icons()]))
print(out, out.stat().st_size, "bytes")

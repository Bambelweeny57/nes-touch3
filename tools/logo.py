#!/usr/bin/env python3
"""Draw the menu's logo, NES in our own lettering -> main/logo.bin
LOGO_W x LOGO_H (main/gfx.h): the colours as RGB565, then how much of each pixel is covered, 0-16.

    PYTHONPATH=<folder with Pillow> ~/.platformio/penv/Scripts/python.exe tools/logo.py [preview.png]
"""
import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw

W, H, U = 100, 32, 8            # drawn U times larger, then reduced
RED, DARK = [(0, (232, 40, 44)), (1, (176, 14, 22))], [(0, (74, 75, 80)), (1, (30, 31, 34))]
DOTS = [(214, 32, 38), (246, 190, 30), (20, 150, 76), (38, 88, 190)]     # as the buttons of the European Super Nintendo

# Letters of blocks, 5 wide and 5 high, as if made of the machine's own pixels, with cut corners
LETTERS = {"N": ["11..11", "111.11", "111111", "11.111", "11..11"],
           "E": ["111111", "11....", "11111.", "11....", "111111"],
           "S": [".11111", "11....", ".1111.", "....11", "11111."]}


def gradient(size, stops):
    img = Image.new("RGB", (1, size[1]))
    for y in range(size[1]):
        t = y / max(1, size[1] - 1)
        for (t0, c0), (t1, c1) in zip(stops, stops[1:]):
            if t0 <= t <= t1:
                k = (t - t0) / (t1 - t0)
                img.putpixel((0, y), tuple(round(a + (b - a) * k) for a, b in zip(c0, c1)))
                break
    return img.resize(size)


def logo(scale=1):
    """The colours and the cover: a black plate with red letters, and four round dots"""
    size = W * U, H * U
    colour, cover = gradient(size, DARK), Image.new("L", size)
    d = ImageDraw.Draw(cover)
    d.rounded_rectangle((0, 0, size[0] - 1, size[1] - 1), 5 * U, fill=255)
    mask = Image.new("L", size)
    m = ImageDraw.Draw(mask)
    cw, ch, x = 3.6, 4.4, 7
    for letter in "NES":
        for j, row in enumerate(LETTERS[letter]):
            for i, bit in enumerate(row):
                if bit == "1":
                    m.rectangle(((x + i * cw) * U, (5 + j * ch) * U, (x + (i + 1) * cw) * U - 1, (5 + (j + 1) * ch) * U - 1), fill=255)
        x += 6 * cw + 2.8
    light = Image.new("RGB", size)
    light.paste(gradient((size[0], int(22 * U)), RED), (0, 5 * U))
    colour.paste(light, mask=mask)
    d = ImageDraw.Draw(colour)
    for (dx, dy), c in zip(((4.6, 0), (0, -4.6), (-4.6, 0), (0, 4.6)), DOTS):
        cx, cy, r = 88 + dx, 16 + dy, 2.9
        d.ellipse([v * U for v in (cx - r, cy - r, cx + r, cy + r)], fill=c)
    out = W * scale, H * scale
    return colour.resize(out, Image.BOX), cover.resize(out, Image.BOX)


if __name__ == "__main__":
    colour, cover = logo()
    px = list(struct.iter_unpack("BBB", colour.tobytes()))
    out = struct.pack(f"<{W * H}H", *[(r >> 3) << 11 | (g >> 2) << 5 | b >> 3 for r, g, b in px])
    out += bytes((a * 16 + 127) // 255 for a in cover.tobytes())
    file = Path(__file__).resolve().parents[1] / "main" / "logo.bin"
    file.write_bytes(out)
    print(file, len(out), "bytes")
    if len(sys.argv) > 1:
        colour, cover = logo(4)
        sheet = Image.new("RGB", colour.size, (206, 204, 198))
        sheet.paste(colour, mask=cover)
        sheet.save(sys.argv[1])

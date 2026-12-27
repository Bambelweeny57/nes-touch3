#!/usr/bin/env python3
"""Draw the README's banner, with the screenshot docs/controls.png in it -> docs/banner.png

    PYTHONPATH=<folder with Pillow> ~/.platformio/penv/Scripts/python.exe tools/banner.py
"""
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

from logo import DOTS, gradient, logo

DOCS = Path(__file__).resolve().parents[1] / "docs"
W, H, U = 1280, 440, 2                  # drawn twice as large, then reduced
SCREEN = (686, 40, 1226, 400)           # 480 x 320, 9/8 as large
INK, SOFT, RED = (32, 33, 36), (84, 84, 82), (200, 20, 28)
POINTS = [("Written from scratch", "6502, picture, sound, and 124 cartridge types"),
          ("Checked against test ROMs", "125 of 135 pass, and every bus cycle of the 6502"),
          ("Touch or real buttons", "a cross, A, B, Select and Start")]


def font(name, size):
    return ImageFont.truetype(f"C:/Windows/Fonts/{name}.ttf", size * U)


def rounded(r, radius):
    mask = Image.new("L", (W * U, H * U))
    ImageDraw.Draw(mask).rounded_rectangle([v * U for v in r], radius * U, fill=255)
    return mask


def fill(img, r, radius, stops):
    x0, y0, x1, y1 = [v * U for v in r]
    layer = Image.new("RGB", img.size)
    layer.paste(gradient((x1 - x0 + 1, y1 - y0 + 1), stops), (x0, y0))
    img.paste(layer, mask=rounded(r, radius))


img = gradient((W * U, H * U), [(0, (226, 224, 218)), (0.5, (208, 206, 200)), (1, (178, 176, 170))])
d = ImageDraw.Draw(img)
for y in range(396, 436, 8):            # the ribs of the case
    d.rectangle([0, y * U, 640 * U, (y + 3) * U], fill=(160, 158, 152))

# The screen: black glass in a dark frame, with a shadow
x0, y0, x1, y1 = SCREEN
shadow = rounded((x0 - 14, y0 - 6, x1 + 14, y1 + 24), 24).filter(ImageFilter.GaussianBlur(12 * U)).point(lambda v: v * 130 // 255)
img.paste((40, 40, 40), mask=shadow)
fill(img, (x0 - 18, y0 - 18, x1 + 17, y1 + 17), 18, [(0, (92, 93, 98)), (0.1, (48, 49, 52)), (1, (22, 23, 25))])
shot = Image.open(DOCS / "controls.png").convert("RGB").resize(((x1 - x0) * U, (y1 - y0) * U), Image.LANCZOS)
img.paste(shot, (x0 * U, y0 * U))
shine = Image.new("L", img.size)        # light falling over the glass
ImageDraw.Draw(shine).polygon([(v * U, w * U) for v, w in ((x0, y0), (x0 + 300, y0), (x0 + 120, y1), (x0, y1))], fill=14)
img.paste((255, 255, 255), mask=ImageChops.multiply(shine, rounded((x0, y0, x1 - 1, y1 - 1), 1)))

d = ImageDraw.Draw(img)
colour, cover = logo(8)
size = 210 * U, 67 * U
img.paste(colour.resize(size, Image.LANCZOS), (44 * U, 40 * U), cover.resize(size, Image.LANCZOS))
d.text((272 * U, 36 * U), "nes-touch3", RED, font("segoeuib", 50))
d.text((46 * U, 126 * U), 'A NES emulator for a 3.5" ESP32-P4 touch screen', SOFT, font("segoeui", 22))
for i, (head, line) in enumerate(POINTS):
    y = 182 + i * 66
    d.rounded_rectangle([v * U for v in (46, y + 4, 52, y + 50)], 3 * U, fill=DOTS[i])
    d.text((66 * U, y * U), head, INK, font("segoeuib", 21))
    d.text((66 * U, (y + 28) * U), line, SOFT, font("consola", 16))
img.resize((W, H), Image.LANCZOS).save(DOCS / "banner.png", optimize=True)

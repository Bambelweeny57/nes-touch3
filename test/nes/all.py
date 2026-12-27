#!/usr/bin/env python3
"""Play every game in some folders, several at once, and put their screens together in build/all_*.png (needs Pillow).
Tells only what looks wrong: crashes, one colour, silence, nothing moving. -v: all of them

    test/nes/all.py frames folder-or-game ... [frame:buttons:length ...] [-v] [mapper=N,N...] [sheet=name] [some=N]

With no buttons given, START is pressed now and then. some=N: only every Nth game.
"""
import os
import re
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import run

frames = sys.argv[1]
args = sys.argv[2:]
options = dict(a.split("=", 1) for a in args if "=" in a and not a.startswith(("shot=", "gun=")) and not Path(a).exists())
paths = [Path(a) for a in args if Path(a).exists()]
inputs = [a for a in args if re.match(r"\d+:|gun=|shot=", a)] or [f"{n}:8:6" for n in range(90, 1200, 130)] + ["700:1:6", "830:1:6"]
roms = sorted({f for p in paths for f in ([p] if p.is_file() else p.rglob("*")) if f.suffix.lower() == ".nes"})
if "mapper" in options:
    wanted = {int(n) for n in options["mapper"].split(",")}

    def number(f):
        with open(f, "rb") as g:
            h = g.read(16)
        return h[6] >> 4 | (0 if any(h[12:16]) and h[7] & 12 != 8 else h[7] & 0xf0)
    roms = [f for f in roms if number(f) in wanted]
roms = roms[::int(options.get("some", 1))]
name = options.get("sheet", "all")
top = run.OUT / name
run.build()
with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 2)) as pool:
    results = list(pool.map(lambda r: run.play(r, frames, "0", *inputs, top=top), roms))
wrong = 0
for rom, (code, text, out) in zip(roms, results):
    signs = []
    if code:
        signs.append(f"CODE {code}")
    if "JAMMED" in text:
        signs.append("JAMMED")
    if "loudest 0;" in text:
        signs.append("silent")
    if "changed 0;" in text or "changed 1;" in text:
        signs.append("STILL")
    wrong += bool(signs)
    if signs or "-v" in args:
        print(f"{' '.join(signs):12} {rom.stem}: {' | '.join(text.splitlines())}")
print(f"{len(roms)} games, {wrong} to look at")
try:
    from PIL import Image, ImageDraw
except ImportError:
    sys.exit()
ACROSS, PER = 10, 70                    # games on a sheet
for old in run.OUT.glob(f"{name}_*.png"):
    old.unlink()
for n in range(0, len(roms), PER):
    part = list(zip(roms, results))[n:n + PER]
    sheet = Image.new("RGB", (ACROSS * 196, (len(part) + ACROSS - 1) // ACROSS * 194), "gray")
    draw = ImageDraw.Draw(sheet)
    for i, (rom, (_, _, out)) in enumerate(part):
        x, y = i % ACROSS * 196, i // ACROSS * 194
        for f in list(out.glob("shot_*.png"))[-1:]:
            sheet.paste(Image.open(f).resize((192, 180)), (x, y + 12))
        draw.text((x, y), rom.stem[:32], "yellow")
    sheet.save(run.OUT / f"{name}_{n // PER}.png")
    print(run.OUT / f"{name}_{n // PER}.png")

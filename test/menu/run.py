#!/usr/bin/env python3
"""Build the menu and touch controls for the PC, test them, and save their screens as build/*.png.

    ~/.platformio/penv/Scripts/python.exe test/menu/run.py [a 256 x 240 .png from test/nes, for the picture; needs Pillow]
"""
import os
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from ppm2png import png  # noqa: E402

ROOT = HERE.parents[1]
SRC = ROOT / "main"
OUT = HERE / "build"
ZIG = os.environ.get("ZIG", "D:/Github/Tools/zig/ziglang/zig.exe")
OUT.mkdir(exist_ok=True)
exe = OUT / "menu_test.exe"
subprocess.run([ZIG, "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-I", SRC, "-I", ROOT / "components/nes", "-o", exe, HERE / "menu_test.c",
                *[SRC / f for f in ("menu.c", "controls.c", "gfx.c", "settings.c", "files.c")]], check=True)
fav = OUT / "card" / "games" / "0 FAV"          # an SD card
fav.mkdir(parents=True, exist_ok=True)
for name in ["ARKANOID.NES", "bubble.nes", "bubble.sav", "notes.txt"]:
    (fav / name).touch()
(OUT / "card" / "games" / "1 EMPTY").mkdir(exist_ok=True)
for i in range(60):
    (fav.parent / f"{chr(65 + i // 3)} Game {i % 3 if i < 57 else i - 50} with quite a long name (Europe) (Rev A).nes").touch()
if len(sys.argv) > 1:
    from PIL import Image
    px = Image.open(sys.argv[1]).convert("RGB").tobytes()
    (OUT / "picture.raw").write_bytes(b"".join(struct.pack("<H", (r >> 3) << 11 | (g >> 2) << 5 | b >> 3) for r, g, b in struct.iter_unpack("BBB", px)))
code = subprocess.run([exe, SRC / "font.bin", SRC / "logo.bin"], cwd=OUT).returncode
for f in OUT.glob("*.ppm"):
    png(f)
sys.exit(code)

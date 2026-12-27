#!/usr/bin/env python3
"""Play a game on the PC and save its screens as PNGs (and sound.wav) in test/nes/build/<name>/.

    test/nes/run.py game.nes frames [region] [frame:buttons:length ...] [shot=frame,frame...]
"""
import os
import subprocess
import sys
import wave
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from ppm2png import png  # noqa: E402

SRC = HERE.parents[1] / "components"
OUT = HERE / "build"
ZIG = os.environ.get("ZIG", "D:/Github/Tools/zig/ziglang/zig.exe")


def build():
    OUT.mkdir(exist_ok=True)
    exe = OUT / ("nes_check.exe" if os.environ.get("CHECK") else "nes_run.exe")        # CHECK=1: stops at undefined behaviour
    sources = [HERE / "nes_run.c", *sorted((SRC / "nes").glob("*.c"))]
    inputs = sources + [f for d in ("nes", "cpu6502") for f in (SRC / d).glob("*.h")]
    if not exe.exists() or any(f.stat().st_mtime > exe.stat().st_mtime for f in inputs):
        checks = ["-fsanitize=undefined", "-fsanitize-trap=undefined"] if os.environ.get("CHECK") else ["-fno-sanitize=all"]
        subprocess.run([ZIG, "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Wno-unused-function", *checks,
                        *[f"-I{SRC / d}" for d in ("nes", "cpu6502")], "-o", exe, *sources], check=True)
    return exe


def play(rom, *args, top=None):
    exe = build()
    out = (top or OUT) / "".join(c if c.isalnum() else "_" for c in Path(rom).stem)
    out.mkdir(exist_ok=True, parents=True)
    for f in out.glob("shot_*"):
        f.unlink()
    try:
        r = subprocess.run([exe, Path(rom).resolve(), *args], cwd=out, capture_output=True, text=True, errors="replace", timeout=300)
    except subprocess.TimeoutExpired:
        return 99, "it hangs\n", out
    for f in out.glob("*.ppm"):
        png(f)
    raw = out / "sound.raw"
    if raw.exists():
        with wave.open(str(out / "sound.wav"), "wb") as w:
            w.setnchannels(1), w.setsampwidth(2), w.setframerate(48000)
            w.writeframes(raw.read_bytes())
        raw.unlink()
    return r.returncode, r.stdout + r.stderr, out


if __name__ == "__main__":
    code, text, out = play(*sys.argv[1:])
    print(text, end="")
    print(out)
    sys.exit(code)

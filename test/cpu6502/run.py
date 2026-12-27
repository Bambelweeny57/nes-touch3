#!/usr/bin/env python3
"""Test our 6502 on the PC with SingleStepTests' nes6502 files, several at once.

    ~/.platformio/penv/Scripts/python.exe test/cpu6502/run.py [opcode ...]
"""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
CORE = HERE.parents[1] / "components" / "cpu6502"
OUT = HERE / "build"
REPO = HERE / "data" / "65x02"
DATA = REPO / "nes6502" / "v1"
ZIG = os.environ.get("ZIG", "D:/Github/Tools/zig/ziglang/zig.exe")

if not DATA.exists():
    subprocess.run(["git", "clone", "-q", "--depth", "1", "--filter=blob:none", "--sparse", "https://github.com/SingleStepTests/65x02", REPO], check=True)
    subprocess.run(["git", "-C", REPO, "sparse-checkout", "set", "nes6502/v1"], check=True)
OUT.mkdir(exist_ok=True)
exe = OUT / "cpu_test.exe"
subprocess.run([ZIG, "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-fno-sanitize=all", "-I", CORE, "-o", exe, HERE / "cpu_test.c"], check=True)
files = sorted(f for f in DATA.glob("*.json") if not sys.argv[1:] or f.stem in sys.argv[1:])


def run(f):
    r = subprocess.run([exe, f.as_posix()], capture_output=True, text=True)
    return r.returncode, r.stdout + (f"{f.name}: crashed\n" if r.returncode not in (0, 1) else "")


with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 2)) as pool:
    results = list(pool.map(run, files))
print("".join(text for code, text in results if code), end="")
print(f"{sum(code == 0 for code, _ in results)} of {len(results)} files pass")
sys.exit(any(code for code, _ in results) or not results)

#!/usr/bin/env python3
"""Run other people's NES test programs (fetched into data/) and list what they say.

    ~/.platformio/penv/Scripts/python.exe test/nes/roms.py [part of a name ...]
"""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import run

DATA = run.HERE / "data" / "nes-test-roms"
if not DATA.exists():
    subprocess.run(["git", "clone", "-q", "--depth", "1", "https://github.com/christopherpow/nes-test-roms", DATA], check=True)
SETS = ["apu_mixer", "apu_reset", "apu_test", "blargg_apu_2005.07.30", "blargg_nes_cpu_test5", "blargg_ppu_tests_2005.09.15b",
        "branch_timing_tests", "cpu_dummy_reads", "cpu_dummy_writes", "cpu_exec_space", "cpu_interrupts_v2", "cpu_reset", "cpu_timing_test6",
        "dmc_dma_during_read4", "instr_misc", "instr_test-v5", "instr_timing", "mmc3_irq_tests", "mmc3_test_2", "oam_read", "oam_stress",
        "ppu_open_bus", "ppu_read_buffer", "ppu_vbl_nmi", "sprite_hit_tests_2005.10.05", "sprite_overflow_tests", "vbl_nmi_timing"]
exe = run.build()
roms = [f for s in SETS for f in sorted((DATA / s).rglob("*.nes")) if not sys.argv[1:] or any(a in f.as_posix() for a in sys.argv[1:])]


def one(f):
    r = subprocess.run([exe, f, "2400", "-blargg"], capture_output=True, text=True, errors="replace", timeout=300)
    text = " ".join(r.stdout.split())
    if r.returncode == 4:                       # an older one: it writes on the screen
        good = any(w in text.upper() for w in ("PASSED", "ALL TESTS COMPLETE", "$01")) and "FAIL" not in text.upper()
        return good, text
    return r.returncode == 0, text


with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 2)) as pool:
    results = list(pool.map(one, roms))
for f, (good, text) in zip(roms, results):
    if not good:
        print(f"{f.relative_to(DATA).as_posix()}: {text[:230]}")
print(f"{sum(g for g, _ in results)} of {len(roms)} pass")

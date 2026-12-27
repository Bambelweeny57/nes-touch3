#!/usr/bin/env python3
"""Where the running game's time goes, by function: tools/profile.py [how many] [function ...]
(the board on COM16, see link.py). For the functions named: also by instruction."""
import bisect
import collections
import glob
import os
import struct
import subprocess
import sys

from link import Link

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ELF = f"{ROOT}/build-{os.environ.get('REV', 'rev3')}/nes-touch3.elf"     # REV=rev1: the other build
NM = glob.glob("D:/Github/Tools/espressif/tools/riscv32-esp-elf/*/riscv32-esp-elf/bin/riscv32-esp-elf-nm.exe")[0]
names = []
for line in subprocess.run([NM, "-n", ELF], capture_output=True, text=True).stdout.splitlines():
    at, kind, name = line.split()[-3:] if len(line.split()) == 3 else (0, "", "")
    if kind in tuple("tTwW"):
        names.append((int(at, 16), name))
starts = [a for a, _ in names]
data = Link(os.environ.get("PORT", "COM16")).ask("profile", timeout=30)
pcs = struct.unpack(f"<{len(data) // 4}I", data)
found = collections.Counter(names[max(0, bisect.bisect_right(starts, pc) - 1)][1] for pc in pcs)
groups = collections.Counter()
for name, n in found.items():
    groups["6502" if name.startswith("cpu_") else "picture" if name.startswith("ppu_") else "sound" if name.startswith("apu_") else
           "cartridge" if name.startswith(("cart_", "m5_")) else name] += n
print("in groups: " + ", ".join(f"{k} {100 * n / len(pcs):.1f}%" for k, n in groups.most_common(12)))
print(f"{len(set(pc >> 6 for pc in pcs)) / 16:.0f} KB of code seen")
for name, n in found.most_common(int(sys.argv[1]) if len(sys.argv) > 1 else 40):
    print(f"{100 * n / len(pcs):5.1f}%  {name}")
for name in sys.argv[2:]:
    here = collections.Counter(pcs)
    text = subprocess.run([NM.replace("-nm.exe", "-objdump.exe"), "-d", "--no-show-raw-insn", f"--disassemble={name}", ELF],
                          capture_output=True, text=True).stdout
    print(f"---- {name}: at least 0.1%")
    for line in text.splitlines():
        part = line.split(":")
        try:
            n = here[int(part[0], 16)]
        except ValueError:
            continue
        if n * 1000 >= len(pcs):
            print(f"{100 * n / len(pcs):5.1f}%  {line}")

#!/usr/bin/env python3
"""Talk to the emulator over the USB cable (main/link.c). Any number of commands, in order:

    ~/.platformio/penv/Scripts/python.exe tools/link.py load game.nes wait 2 press START picture game.png

    load FILE           a game from the PC, and run it
    put FILE PATH       a file onto the SD card
    picture FILE        the game's picture, as .png
    lcd FILE            all of the LCD, as .png (some seconds)
    press BUTTONS       "START", "RIGHT+B": for a fifth of a second
    hold BUTTONS SEC    for longer; the next commands are done meanwhile
    wire PIN            as if a wire went from this pin of the header to GND (for the buttons)
    tap X Y             touch the LCD (480 x 320)
    ls FOLDER           what is on the SD card
    get PATH FILE       a file from it
    run PATH            a game from it
    set NAME VALUE      a setting, as in nes-touch3.cfg
    reset               the console's button
    power               the power chip's registers, and the PWR button's pin
    off                 save and switch off, as holding PWR does
    scan                how often the LCD refreshes, and which way
    wait SECONDS        and print the log meanwhile

The port is COM16, or PORT from the environment.
"""
import base64
import os
import struct
import sys
import time
import zlib
from pathlib import Path

import serial

BUTTONS = {n: 1 << i for i, n in enumerate("A B SELECT START UP DOWN LEFT RIGHT".split())} | {"MENU": 0x1000}


class Link:
    def __init__(self, port):
        self.port = serial.Serial(baudrate=2000000, timeout=0.05, write_timeout=30)
        self.port.port = port
        self.port.dtr = self.port.rts = False       # these can reset the ESP32
        self.port.open()
        self.rest = b""
        for _ in range(12):                         # it may be starting up
            try:
                self.port.write(b"\n")
                self.ask("hello", timeout=0.5)
                time.sleep(0.2)                     # answers to earlier tries
                self.port.reset_input_buffer()
                self.rest = b""
                return
            except (TimeoutError, SystemExit):      # or noise from the port being opened
                pass
        sys.exit(f"no answer on {port}")

    def lines(self, timeout):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            self.rest += self.port.read(self.port.in_waiting or 1)
            *lines, self.rest = self.rest.split(b"\n")
            for line in lines:
                line = line.decode("ascii", "replace").strip()
                if line:
                    yield line

    def log(self, seconds):
        for line in self.lines(seconds):
            if not line.startswith("@"):
                print(line)

    def ask(self, command, data=b"", timeout=5.0, again=2):
        self.port.write(command.encode() + b"\n" + data)
        got = []
        for line in self.lines(timeout):
            if line.startswith("@d "):
                got.append(line[3:])
            elif line.startswith("@error"):
                raise SystemExit(f"{command}: {line[7:]}")
            elif line.startswith("@ok"):
                if not got:
                    return line[4:]
                try:
                    answer = b"".join(base64.b64decode(x) for x in got)
                    size, crc = map(int, line.split()[1:])
                    if len(answer) == size and zlib.crc32(answer) == crc:
                        return answer
                except ValueError:
                    pass
                if not again:                   # the log came in between, or a byte was lost
                    raise SystemExit(f"{command}: the answer was damaged")
                return self.ask(command, data, timeout, again - 1)
            else:
                print(line)
        raise TimeoutError(command)


def png(path, data):
    w, h = struct.unpack_from("<HH", data)
    rows = bytearray()
    for y in range(h):
        rows.append(0)
        for (c,) in struct.iter_unpack("<H", data[4 + y * w * 2:4 + (y + 1) * w * 2]):
            rows += bytes(((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31))

    def chunk(name, body):
        return struct.pack(">I", len(body)) + name + body + struct.pack(">I", zlib.crc32(name + body))
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(bytes(rows))) + chunk(b"IEND", b""))


def scan(text):
    """Pairs of microseconds:line, as the panel tells which line it is showing"""
    points = [tuple(map(int, p.split(":"))) for p in text.split()]
    print("line at the first times:", " ".join(f"{t}us:{y}" for t, y in points[:12]))
    steps = [b[1] - a[1] for a, b in zip(points, points[1:])]
    if not any(steps):
        sys.exit("it does not change: reading does not work")
    up = sum(s > 0 for s in steps) > sum(s < 0 for s in steps)
    turns = [t for (t, _), s in zip(points[1:], steps) if (s < -100 if up else s > 100)]
    print(f"lines {min(y for _, y in points)} to {max(y for _, y in points)}, going {'up' if up else 'down'}")
    if len(turns) > 1:
        each = (turns[-1] - turns[0]) / (len(turns) - 1)
        print(f"{len(turns)} refreshes seen, {each:.0f} us each if none was missed: {1e6 / each:.2f} Hz")


def main():
    args = sys.argv[1:]
    if not args or args[0] in ("-h", "--help"):
        sys.exit(__doc__)
    link = Link(os.environ.get("PORT", "COM16"))

    def buttons():
        return sum(BUTTONS[n] for n in args.pop(0).upper().split("+"))
    while args:
        what = args.pop(0)
        if what == "load":
            data = Path(args.pop(0)).read_bytes()
            for left in (2, 1, 0):              # now and then a byte is lost
                try:
                    link.ask(f"load {len(data)} {zlib.crc32(data)}", data, timeout=20)
                    break
                except SystemExit as e:
                    if not left or "arrive" not in str(e):
                        raise
        elif what == "put":
            data = Path(args.pop(0)).read_bytes()
            link.ask(f"put {len(data)} {zlib.crc32(data)} {args.pop(0)}", data, timeout=60)
        elif what in ("picture", "lcd"):
            png(args.pop(0), link.ask(what, timeout=30))
        elif what == "press":
            link.ask(f"pad {buttons()} 200")
            time.sleep(0.3)
        elif what == "hold":
            link.ask(f"pad {buttons()} {int(float(args.pop(0)) * 1000)}")
        elif what == "wire":
            link.ask(f"wire {int(args.pop(0))} 200")
            time.sleep(0.1)
        elif what == "tap":
            link.ask(f"tap {int(args.pop(0))} {int(args.pop(0))} 100")
            time.sleep(0.3)
        elif what == "ls":
            print(link.ask(f"ls {args.pop(0).strip('/')}", timeout=20).decode("utf-8", "replace"))
        elif what == "get":
            path = args.pop(0)
            Path(args.pop(0)).write_bytes(link.ask(f"get {path}", timeout=60))
        elif what == "run":
            link.ask(f"run {args.pop(0)}", timeout=20)
        elif what == "set":
            link.ask(f"set {args.pop(0)} {int(args.pop(0))}")
        elif what == "scan":
            scan(link.ask("scan", timeout=20).decode())
        elif what == "power":
            regs = link.ask("power", timeout=20)
            for at in range(0, 256, 16):
                print(f"{at:02x}: {regs[at:at + 16].hex(' ')}")
            print("PWR button's pin:", regs[256])
        elif what in ("reset", "off"):
            link.ask(what)
        elif what == "wait":
            link.log(float(args.pop(0)))
        else:
            sys.exit(f"what is {what}?\n{__doc__}")


if __name__ == "__main__":
    main()

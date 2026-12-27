#!/usr/bin/env python3
"""Show the board's log for some seconds: tools/log.py [seconds] [--reset]. Needs pyserial (PlatformIO's Python has it)."""
import os
import sys
import time
import serial

args = [a for a in sys.argv[1:] if not a.startswith("--")]
s = serial.Serial()
s.port, s.baudrate, s.timeout, s.dtr, s.rts = os.environ.get("PORT", "COM16"), 2000000, 0.1, False, False
s.open()
if "--reset" in sys.argv:
    s.rts = True
    time.sleep(0.1)
    s.rts = False
end = time.time() + float(args[0] if args else 10)
while time.time() < end:
    sys.stdout.write(s.read(4096).decode("utf8", "replace").replace("\r", ""))

# nes-touch3 - working notes for Claude

A **NES emulator** for a **Waveshare ESP32-P4-WIFI6-Touch-LCD-3.5**: a small handheld with touch controls and real buttons.
Set up 2026-12-27; runs on the board since 2026-12-28, at full speed. General preferences, machines and workflow (branch + compare
link, commit only when asked, tell before flashing) are in `~/.claude/CLAUDE.md`.

As for `md-touch4` and `zx-touch7`: **write it all ourselves**, other emulators and docs only for reference, no copied cores.
Games are the user's own and are never committed. README screenshots: free homebrew only.

## Board (from the schematic in `docs/waveshare/`, git-ignored)
- ESP32-P4NRW32, 32 MB PSRAM, 16 MB flash. The user's is **rev 3.2, on COM21** (`PORT=COM21` for the tools; COM16 is md-touch4's). Others are rev 1.x: a build of their own.
- LCD ST7796, 320 x 480, ordinary SPI with **one data line, 80 MHz**: MOSI 20, SCLK 21, MISO 22, CS 23, DC 26, RST 27, backlight 28.
  No TE pin, but MISO is wired and the chip can be read. What it took:
  - SPI mode 3. The **first command after start-up is lost** (the clock only then goes to its resting level), so a NOP goes first.
    Otherwise it stays at 18 bits a pixel: small repeated pictures
  - Answers change at the rising edge: read with mode 2, 5 MHz. GSCAN (0x45): line number x 128, 0 to about 513, one line 32.4 us at 60 Hz
  - Refresh: about 58 Hz as it comes. B1 = B0 10, B5 = 20 02 00 04: 16643 us (NES 16639). B1 = 90 10, B5 = 1F 02 00 04: 19990 us
- Sums at 16 bits a pixel: whole screen 30.7 ms (32 a second); NES 256 x 240 at 1:1 12.3 ms, so 60 frames a second fit, not enlarged.
- Touch FT6336 on I2C (SDA 7, SCL 8), RST 29, INT 50. AXP2101 power chip on the same bus (battery, charging); PWR_KEY 49 (the PWR button by a transistor).
- Sound ES8311: MCLK 13, SCLK 12, LRCK 10, data out 9; amplifier NS4150B on 53: the same pins as md-touch4. Speaker 8 ohm 2 W, MX1.25.
- microSD: CLK 43, CMD 44, D0-D3 39-42, supply from LDO 4: the same as md-touch4. Here GPIO45 switches the card's power (Q1).
- PC cable: UART0 on 37/38, CH343P. BOOT 35.

## Buttons: each from a header pin to GND
The header J6 is 2 x 16, **not** the Raspberry Pi's layout. The user's button boards (4 way pad with 2 small buttons, and 3 button
boards) have one pin per switch and a common, for GND.
- Odd pins 1-31: 3V3, GND, 7, 8, 2, 3, 4, 5, 30, 31, 32, 33, C6 RXD, C6 TXD, C6 IO9, GND
- Even pins 2-32: USB 5V, GND, 24, 25, GND, VBAT, 34, 35, 36, 51, 52, GND, LDO_VO4, 48, 47, 46
- Free: 2, 3, 4, 5, 30, 31, 32, 33, 51, 52. Also 46-48, but they are on the SD card's supply. Not 34-36 (start-up, BOOT).
- Needed: Up, Down, Left, Right, A, B, Select, Start and Menu, 9 in all. VBAT is on the header: keep it clear of button wires.

## State (2026-12-28)
On the board: picture, colours, touch, sound and card confirmed by the user, no tearing seen. All button pins react when pulled low
(`link.py wire PIN`); no real switches yet. Battery fitted and read right (AXP2101; the sign under the logo is as on
the vgm-soundcard player: green, amber <= 30, red <= 12, a bolt, or USB without a battery). Charge current: 200 mA
to 4.2 V, as the chip comes (registers 62 = 08, 64 = 03; `link.py power` shows them all).
PWR: held 1.5 s (GPIO 49, high = pressed) `switch_off` in `ui.c` saves, waits until it is let go, then AXP2101 register 10 bit 0. The chip
itself switches off after 6 s, without saving. Off is off on USB too, and COM21 goes away; `link.py off` does the same. On: half a second. The user has tried both. 7 to 11 ms a frame of 16.6
(Bubble Bobble, Castlevania 3, Lifeforce, 1942; the longest single one 14.3, just after loading).
The user wants Sharp as the default picture. Tests for the LCD: `link.py scan`, and `clock`, `raw`, `pattern` in `main/link.c`.

Not done: VRC7's FM sound (Lagrange Point), Bandai's serial EEPROM saves, FDS, a second pad, expansion audio by ear, the VS System's own palettes.
Unknown mappers: 6, 8, 17 (copiers), 43, 51, 53, 56, 57, 83, 90, 105, 114, 117, 120, 142, 160, 163, 182, 187, 188, 222, 243, 244, 251, 254.
If a new game cannot be used (unknown mapper), the one before is gone as well.

## How it works
- `components/cpu6502`: a template (hooks `CPU_READ`, `CPU_WRITE`, `CPU_EVENT`); every bus access at its cycle; interrupts polled one cycle early
- `components/nes`: the PPU is drawn up to the present dot only when something looks or writes; `nes_schedule` says when something is due.
  Mappers count their interrupts lazily (`cart.clock`, `cart.irq_at`). A frame ends after line 240. `nes.h` is all that `main` needs
- `main/machine.c`: core 1. A timer keeps the time. Three pictures, so it never waits for the LCD
- `main/ui.c`: `show_task` sends a new picture (12.3 ms), then what is dirty in the layers (`gfx_take_dirty`) in pieces of 2.4 ms, so 60 Hz is kept.
  Bigger pictures (`shapes`: Large, Zoom, Full) by the PPA, 30 a second, only without touch controls
- The upper and lower 8 lines are not shown (`EDGE` in `ui.c`): televisions hid them, and games leave rubbish there. TMNT scrolls to line -4,
  so the NES draws the attribute table as tiles: right, not a fault (`ui_picture` still has all 240)
- In step with the LCD: `in_step` tells how late the picture came behind the refresh, `keep_time` pulls the frame's length by it (some
  0.1%). The sound rate follows, and also makes up for the I2S clock, 0.07% fast. Large ones wait, and begin just behind the refresh
- `main/display.c`: turns the picture in stripes in internal RAM, one is sent while the next is made. CS is ours, by hand

## Shell (`case/`, designed 2026-12-28; all of it printed, and it fits together dry (the user); the buttons are not wired yet)
- `tools/case.py` (freecadcmd) writes the STLs and checks for collisions; `WAVESHARE=ws.brep` also against their model (the `.stp` in
  "Mechanical Files" on their documentation page, saved as .brep). `tools/case_render.py` draws. Printer: Kobra S1, 8 colours of PLA+
- As held: USB right, PWR and SD on top, header below. Display without its plastic back: glass 92.44 x 61, pillars at 72 x 48.5 with an **M2** thread (the user; not
  M2.5), the LCD right behind: the screws of its plastic back go in, through 1.6 mm of printed post. Longer ones upset the touch
- The user's parts: switches 12 x 12 x 4, stem 3.8 square to 7.3, brim (13 across) to 7.7 (from the test print, not 5.8), cap (12 mm hole) to 12; battery 52 x 33.8 x 6, 1200 mAh; speaker 16 x 11 x 4
- Test prints: the cross is "spot on" (leave it). A and B: the caps' holes are right (12.2); pockets then made 1.9 deeper: fits (the user)
- One cross on four switches without caps, rocking on a pivot. No Menu button: the user uses the touch screen for that
- Screws: halves M3 pan head machine screws, 12 to 16 long (the user's countersunk ones are cutting screws), into heat-set inserts (the user's: 4.2 across, 6 long; hole 3.8: fits), plates M3 cutting screws, display M2 (its own)
- PWR button: third try, after the user's prints: 1.8 out, leg to y 26.4 and thin, to pass behind the board; shoulders stop at the board's edge. Fits (the user)
- USB: the user's 4 pad USB-C panel socket, face 19.9 x 6.6, and a plug to solder. Measured: face 1.6 thick, holes 16 apart. 9.4 x 3.8 assumed behind it. Its own screws, 7.3 long, with nuts. All fits; wired (V red, D- white, D+ green, G black suggested) and tested both ways up: data and charging

## Tests (PC, Zig; results of 2026-12-27)
- `test/cpu6502/run.py`: all 256 files pass (B is not compared, hung opcodes only partly)
- `test/nes/roms.py`: 125 of 135. The others: ATX/LXA's magic number (3; the two test suites disagree), DMC DMA during reads (3), MMC3 of another
  revision (2), power-up palette, open bus decay
- `test/nes/all.py frames folder ... some=N sheet=name`: contact sheets. `CHECK=1`: a build that stops at undefined behaviour
- `test/menu/run.py [picture.png]`: menu and touch controls, with screenshots. `docs/` pictures come from it (Solar Wars, free homebrew)

## Look (the user, 2026-12-28)
- The same menu bar and ideas as zx-touch7 and md-touch4 (Games, Controls, Settings, Reset; a tap on the picture opens it; all of it
  works with the real buttons too), in **Nintendo grey**: light grey case, dark grey and black panels, red lettering.
- Accents in **red, yellow, green and blue**, as on the European Super Nintendo's buttons: perhaps one colour for each menu button.
- A **NES logo** at the right of the bar and page headers, where the others have the Spectrum stripes and the MEGA DRIVE / GENESIS
  logos: our own lettering, drawn by a `tools/logo.py`, not Nintendo's artwork.
- Touch controls like the NES pad: black cross, red round B and A, Select and Start as dark pills.
- README with a banner in the same style as the other two (`tools/banner.py` there).

## What to reuse from `../md-touch4` (our own code)
Menu, gfx, fonts, settings, files, buttons, audio, storage, PC link, `tools/` and the way of testing. ESP-IDF 6.1.1 through
`tools/idf.ps1`. Its display code is for MIPI DSI and does not fit. The menu is drawn for 800 x 480; here the view is 480 x 320.

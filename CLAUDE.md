# nes-touch3 - working notes for Claude

A **NES emulator** for a **Waveshare ESP32-P4-WIFI6-Touch-LCD-3.5**: a small handheld with touch controls and real buttons.
Set up 2026-12-28; the board is on order, nothing is written yet. General preferences, machines and workflow (branch + compare
link, commit only when asked, tell before flashing) are in `~/.claude/CLAUDE.md`.

As for `md-touch4` and `zx-touch7`: **write it all ourselves**, other emulators and docs only for reference, no copied cores.
Games are the user's own and are never committed. README screenshots: free homebrew only.

## Board (from the schematic in `docs/waveshare/`, git-ignored; nothing measured yet)
- ESP32-P4NRW32, 32 MB PSRAM, 16 MB flash. Its silicon may be rev 1.x or 3.x: **check first**, the firmware must be built for the right one.
- LCD ST7796, 320 x 480, ordinary SPI with **one data line, 80 MHz**: MOSI 20, SCLK 21, MISO 22, CS 23, DC 26, RST 27, backlight 28.
  No TE pin. MISO is wired: perhaps the scan line can be read, to avoid tearing.
- Sums at 16 bits a pixel: whole screen 30.7 ms (32 a second); NES 256 x 240 at 1:1 12.3 ms, so 60 frames a second fit, not enlarged.
- Touch FT6336 on I2C (SDA 7, SCL 8), RST 29, INT 50. AXP2101 power chip on the same bus (battery, charging); PWR_KEY 49.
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

## Plan
- [ ] 6502 (2A03, no decimal mode) as a template with hooks, like `md-touch4/components/z80`; test with SingleStepTests' nes6502 set
- [ ] PPU by scan line, then what games need of exact timing (sprite 0, mapper interrupts); APU; pad
- [ ] Mappers by how many of the user's games use them: 0, 1, 2, 3, 4, 7 first. Battery saves as `.sav`
- [ ] Runs on the PC first, with screenshots of all games, like `md-touch4/test/megadrive`
- [ ] Board: display, touch, sound, card, menu, buttons. NTSC 60.0988 Hz, PAL 50.007 Hz; the LCD gives no clock, so sound keeps the time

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

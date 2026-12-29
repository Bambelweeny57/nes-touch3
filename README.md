![nes-touch3: a NES emulator for a 3.5" ESP32-P4 touch screen](docs/banner.png)

# nes-touch3

**A NES emulator for a 3.5" touch screen, with on-screen controls and real buttons.**

Games run at the console's full speed on the board, 60 frames a second (or 50 for European ones), in step with the screen so that the picture does not tear.

| | |
|---|---|
| ![A game between the touch controls](docs/controls.png) | ![The menu bar over a game](docs/menu.png) |

Made on the PC by the same code that draws on the board. The game shown is *Solar Wars*, free homebrew by Chris Covell.

## What it does

The firmware is for a Waveshare [ESP32-P4-WIFI6-Touch-LCD-3.5](https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-3.5). The emulator is written from scratch for this project:

- The **6502**, the picture chip (PPU) and the sound chip (APU), for American and Japanese (60 Hz) and European (50 Hz) games.
- **124 cartridge types** (iNES mappers), some with their extra sound channels.
- The picture pixel for pixel, without the 8 lines at the top and bottom that a television hid, between a touch cross and buttons. When you play with real buttons it can be larger, up to the full screen, at 30 pictures a second.
- **Games from the SD card**: put `.nes` files in a folder `games`. Touch the picture for the menu.
- **Real buttons**, if you wire them to the pin header: see below.
- **Battery level** in the menu bar: green, amber from 30% and red from 12%, with a bolt while it charges. Without a battery it shows a USB sign.
- **PWR button**: hold it for 1.5 seconds, until the screen goes dark, and let go: the game's battery save and the settings are written, then the board switches off. Hold it for half a second or more to switch on.
- Battery saves, kept next to the game as `.sav`.
- **Light gun** games: a finger on the picture is the shot (switch it on in the Settings).
- VS System arcade games, with Select as the coin slot. Many show wrong colours, and some do not start.

No games are included.

![The Settings page](docs/settings.png)

## Real buttons

Each button goes from its pin of the 2 x 16 header to GND (pins 3 and 31, for example), with no other parts.

| Button | GPIO | Header pin | | Button | GPIO | Header pin |
|---|---|---|---|---|---|---|
| Up | 2 | 9 | | Select | 30 | 17 |
| Down | 3 | 11 | | Start | 31 | 19 |
| Left | 4 | 13 | | B | 32 | 21 |
| Right | 5 | 15 | | A | 33 | 23 |
| | | | | Menu | 51 | 20 |

**GND** is on pins 3, 4, 10, 24 and 31, all the same. The buttons of a group can share one wire, for example:

| Group | Signals | GND |
|---|---|---|
| Cross | 9, 11, 13, 15 | 3 |
| Select and Start | 17, 19 | 31 |
| B and A | 21, 23 | 24 |

**Leave pins 1, 2 and 12 alone**: they are 3.3 V, USB's 5 V and the battery's voltage. Seen from behind, the two rows of the header are the other way round: find pin 1 first.

Pressing a button hides the touch controls; touching the screen brings them back. In the menu the cross moves, A or Start chooses, B goes back, Select jumps to the next letter in a list of games, and Menu opens and closes it. The pins have been tested on the board, but not yet with real switches.

## A shell to print

![The shell, drawn](docs/shell.png)

A handheld with a cross, A, B, Select and Start, the battery and the speaker: see [case/](case/README.md). It has been printed and fits together.

## Building

With ESP-IDF 6.1.1. The board is sold with two revisions of the ESP32-P4, which need different builds:

    idf.py -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;chip/rev3.defaults" build flash

For revision 1.x use `chip/rev1.defaults`. On this project's own PC: `tools/idf.ps1 build`, or `tools/idf.ps1 rev1 build`.

## Tests

These run on a PC, with Python and a C compiler (Zig):

- `test/cpu6502/run.py`: the 6502 against [SingleStepTests](https://github.com/SingleStepTests/65x02), 10,000 cases for each instruction, with every bus cycle.
- `test/nes/roms.py`: the well known hardware [test ROMs](https://github.com/christopherpow/nes-test-roms). 125 of 135 pass.
- `test/nes/run.py` and `all.py` play games and save their pictures; `test/menu/run.py` tests the menu.

## Hardware

From Waveshare's documentation:

| | |
|---|---|
| Board | Waveshare ESP32-P4-WIFI6-Touch-LCD-3.5 (ESP32-P4, 32 MB PSRAM, 16 MB flash) |
| Screen | 3.5" IPS, 320 x 480, ST7796 over SPI, capacitive touch |
| Sound | ES8311 codec, connector for an 8 ohm 2 W speaker |
| Storage | microSD card |
| Power | USB-C, or a battery (AXP2101) |

## Licence

MIT, see [LICENSE](LICENSE). NES is a trademark of Nintendo, who have nothing to do with this project.

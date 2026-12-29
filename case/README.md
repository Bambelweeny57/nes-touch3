# The shell

![The shell, assembled](../docs/shell.png)

A handheld of 190 x 70 x 25.5 mm for the display without its plastic back. It has been printed and fits together. Try the test pieces first: printers and parts differ.
Made by [tools/case.py](../tools/case.py) (FreeCAD), where all the measurements are.

## What goes in

- The display, with its plastic back taken off: the board and its four pillars are then free. **Keep the four screws**
- 8 push buttons, 12 x 12 x 7.3 mm with four legs, 4 of them with round caps that go through a 12 mm hole and have a 13 mm brim
- A battery of up to 52 x 33.8 x 6 mm, and a speaker of 16 x 11 x 4 mm
- To close it: 8 pan head M3 machine screws, 12 to 16 mm long (14 or 16 fill the insert), and 8 M3 heat-set inserts, 4.2 mm across and 6 mm long (hole 3.8 mm)
  (`INSERT_HOLE` and `INSERT_L` for others)
- For the switch plates: 8 M3 cutting screws with a pan head, 8 or 10 mm long
- For the display: the four M2 machine screws that held its plastic back
- A USB-C socket for a panel, with four pads and a face plate of 19.9 x 6.6 mm, two M2.5 screws and nuts for it, and a USB-C plug to
  solder: the board's own sockets are inside

**No longer screws than those for the display**: the LCD is right behind its pillars. Screws that are too long press on it and upset the touch.

## Printing

Every file lies as it is to be printed, without supports. 0.2 mm layers; the back has one bridge of 20 mm, over the USB opening.

| File | Colour | |
|---|---|---|
| `test-cross-front`, `test-ab-front` | any | **First**, with `cross`, `cross-plate` and `ab-plate` |
| `test-usb-back` | any | The wall with the USB opening, to try `port-plate-usb` and the socket in |
| `test-screw-front`, `test-screw-back` | any | One corner screw: does the insert hold, is the head below the surface? Push the screw through the skin of 0.3 mm first |
| `front` + `front-black` + `front-red` | light grey, black, red | Load the three together, as parts of one object. Only the first 0.6 mm has more than one colour |
| `back` | dark grey | |
| `cross` | black | |
| `cross-plate`, `ab-plate`, `select-start-plate` | any | Hold the switches |
| `power-button` | red | |
| `port-plate-usb` or `port-plate` | dark grey | Behind the USB opening: for the socket (holes 16 mm apart), or blank |

## The test piece

- The cross should rock to each side with a click, and not stay down. If all four switches are pressed at rest, or the cross rocks
  too little, change `PIVOT_GAP`; if it rubs in its hole, `FIT`.
- A and B should move freely, with their brims behind the front.

## Putting it together

![The parts](../docs/shell-parts.png)

1. Melt the inserts into the eight posts of the front with a soldering iron, level with their ends.
1. Take the caps off four switches. Put these into `cross-plate`, their legs through the slots, and solder the wires on.
2. Lay the cross into the front from behind, then screw the plate over it (4 screws).
3. Put the other four switches with their caps into the front, then their plates (2 screws each), and solder the wires on.

   ![The front from behind](../docs/shell-inside.png)
4. Glue the speaker behind its slots with a little glue at the edges, the wire towards the screen.
5. Wire one leg of each switch to GND and the other to its pin: see [Real buttons](../README.md#real-buttons). A switch has two
   pairs of legs that are always connected: use a meter to find two that only connect when it is pressed. There are 7.7 mm
   behind the header: enough for a pin strip with wires soldered on, not for the usual jumper wires.
6. Put the red PWR button into the back from inside, the battery into its bay with double-sided tape, and the USB plate into its rails.
7. Connect the battery, speaker, buttons and the plug from the USB socket (V to V, D- to D-, D+ to D+, G to G; check for shorts with a meter first; the lower socket is the one for the PC). Screw the display into the
   back (4 screws). These four holes in the back have a skin of 0.3 mm so that they print well: push the screw through.
8. Close it: 8 M3 pan head machine screws, through the same kind of skin. Nothing should press on the battery.

"""The handheld's shell: writes case/*.stl, each lying as it is printed (FreeCAD script).

    "C:/Program Files/FreeCAD 1.0/bin/freecadcmd.exe" tools/case.py

Coordinates (mm), as the player sees it: x to the right, y up, z towards the player. 0, 0 is the middle of the
screen; z = 0 as in Waveshare's 3D model, where the front of the glass is at 1.3 and the back of the board at -6.4.

WAVESHARE=model.brep: their model (from the .stp of their "Mechanical Files"), to check that nothing collides.
"""
import os
import sys

import FreeCAD
import MeshPart
import Part
from FreeCAD import Vector as V

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(HERE, "case")
ALL = os.path.join(OUT, "build")                    # as assembled, for tools/case_render.py
FONT = "C:/Program Files/FreeCAD 1.0/bin/Lib/site-packages/matplotlib/mpl-data/fonts/ttf/DejaVuSans-Bold.ttf"

# ---- Measured: display (Waveshare's model), switches and battery (the user, 2026-12-28)
GLASS = (92.44, 61.0)
GLASS_Z = 1.3
PILLARS = (36.0, 24.25)
PILLAR_Z = -10.4
SW = 12.0                                           # the switch's square body
SW_BODY, SW_STEM, SW_BRIM, SW_CAP = 4.0, 7.3, 7.7, 12.0     # heights from its underside. Brim: measured as 5.8, but in the
                                                    # second test print the switches stood out by 1.5, the brims at the front
CAP_HOLE, BRIM_D = 12.2, 13.0                       # the user, from the first test print: a 12 mm hole. Printed ones come out a little small
BATTERY = (52.0, 33.8, 6.0)
SPEAKER = (16.0, 11.0, 4.0)                         # lying down; the wire comes out at one end, in the middle

# ---- Chosen
FIT = 0.4                                           # between a moving part and its hole, each side
L, H, R = 190.0, 70.0, 8.0                          # the shell
WALL = 2.4
FACE, UNDER = 3.9, 1.6                              # the front plate's two sides
SPLIT = -4.2                                        # front and back shell meet
FLOOR, BACK = -19.2, -21.6                          # the back plate's two sides
MEET = -11.6                                        # their screw posts meet
# Screws. Halves: M3 pan head machine screws, 12 to 16 long, into inserts melted into the front's posts. Plates: M3 pan head
# cutting screws, 8 or 10 long. Display: the M2 screws of its plastic back, NOT longer: the LCD is behind its pillars
INSERT_HOLE, INSERT_L = 3.8, 6.0                    # the user's inserts are 4.2 across, 6 long: the hole is a little less
HEAD_DEEP = 2.6                                     # the halves' screw heads, into the back: 2.4 high at most
POST = 3.5                                          # radius of the front's posts
PILOT, FREE, HEAD = 1.25, 1.7, 3.1                  # radii for M3: cut into plastic, pass, pan head
FREE_25, HEAD_25 = 1.45, 2.8                        # for the USB socket's M2.5; the display's M2 pass too
UNDER_HEAD = 1.6                                    # plastic under the display's screw heads: the rest of the screw holds
INLAY = 0.6                                         # depth of the coloured parts

PAD = (-71.0, 6.0)                                  # the cross
PAD_D = 13.5                                        # its switches from its middle
PAD_SW = -8.5                                       # their undersides
ARM, REACH, FLANGE = 11.0, 17.0, 1.5
PIVOT_GAP = 0.1                                     # pivot below the cross at rest: more: deeper, softer
ROUND_SW = UNDER - 0.4 - SW_BRIM                    # undersides of the other switches: brim just under the plate
AB = [(62.0, 8.0), (80.0, 8.0)]                     # B, A
SELECT_START = [(62.0, -22.0), (80.0, -22.0)]
PLATE = 3.0
SUNK = 1.2                                          # the screw heads of the two rows, into their plates
ROW_SCREWS = (50.9, 90.3)
POSTS = [(sx * x, sy * 29.4) for sx in (-1, 1) for sy in (-1, 1) for x in (50.5, 89.2)]
SD_X, SD_Z, PWR_X, SIDE_Z = -24.65, -7.1, 25.0, -7.1
SPEAKER_AT = (PAD[0], -23.0)
PORT_IN = 0.95                                      # the wall is thinner there by this, so that the socket is level with the outside
PORT_Y, PORT_W, PORT_Z = -5.5, 20.4, (-18.2, -11.1)
# The USB-C socket for a panel, from its seller's drawing: its own plate, and its length behind that. The user measured
# the plate's thickness and the distance of its two holes. Guessed from the picture: the width of what is behind it
USB_FACE, USB_DEEP, USB_THICK, USB_HOLES, USB_BODY = (19.9, 6.6), 12.3, 1.6, 16.0, (9.4, 3.8)


def box(x0, x1, y0, y1, z0, z1):
    return Part.makeBox(x1 - x0, y1 - y0, z1 - z0, V(x0, y0, z0))


def mid(x, y, w, h, z0, z1, r=0.0):                 # a box around x, y, with round corners
    b = box(x - w / 2, x + w / 2, y - h / 2, y + h / 2, z0, z1)
    return b.makeFillet(r, [e for e in b.Edges if abs(e.tangentAt(e.FirstParameter).z) > 0.9]) if r else b


def cyl(x, y, r, z0, z1):
    return Part.makeCylinder(r, z1 - z0, V(x, y, z0))


def fuse(parts):
    s = parts[0].multiFuse(parts[1:]) if len(parts) > 1 else parts[0]
    return s.removeSplitter()


def cut(s, parts):
    return s.cut(parts).removeSplitter()


def outline(z0, z1, inset=0.0, rim=0.0, low=False):  # the shell's shape; rim: chamfer of its outer edge
    s = mid(0, 0, L - 2 * inset, H - 2 * inset, z0, z1, R - inset)
    if rim:
        z = z0 if low else z1
        s = s.makeChamfer(rim, [e for e in s.Edges if abs(e.BoundBox.ZMin - z) < 1e-6 and abs(e.BoundBox.ZMax - z) < 1e-6])
    return s


def cross(grow, z0, z1, r=1.2):
    x, y = PAD
    a, b = ARM + 2 * grow, 2 * (REACH + grow)
    s = fuse([mid(x, y, a, b, z0, z1), mid(x, y, b, a, z0, z1)])
    ends = [e for e in s.Edges if abs(e.tangentAt(e.FirstParameter).z) > 0.9
            and max(abs(e.BoundBox.XMin - x), abs(e.BoundBox.YMin - y)) > a / 2 + 1]
    return s.makeFillet(r, ends)


def pad_switches():                                 # middle, and which way the legs are
    x, y = PAD
    return [(x, y + PAD_D, True), (x, y - PAD_D, True), (x - PAD_D, y, False), (x + PAD_D, y, False)]


def body_hole(x, y, z0, z1, legs_y=True):           # room for a switch and its legs, which come out at two sides
    w, legs = SW + 0.4, SW + 2.2
    return [mid(x, y, w, w, z0, z1), mid(x, y, *((8.0, legs) if legs_y else (legs, 8.0)), z0, z1)]


def leg_holes(x, y, z0, z1, legs_y=True):           # for the legs and the wires on them
    return [mid(x, y + s * 6.4, 8.0, 2.6, z0, z1) if legs_y else mid(x + s * 6.4, y, 2.6, 8.0, z0, z1) for s in (-1, 1)]


def words(text, size, x, y, z0, z1):                # centred at x, y
    faces = [Part.makeFace(ch, "Part::FaceMakerBullseye") for ch in Part.makeWireString(text, FONT, size, 0) if ch]
    s = Part.makeCompound([f.extrude(V(0, 0, z1 - z0)) for f in faces])
    b = s.BoundBox
    s.translate(V(x - (b.XMin + b.XMax) / 2, y - (b.YMin + b.YMax) / 2, z0))
    return s


# ---- The front shell

def front():
    solid = [outline(SPLIT, FACE, rim=1.5).cut(outline(SPLIT - 1, UNDER, WALL))]
    frame = mid(0, 0, GLASS[0] + 4, H - 2 * WALL + 0.2, -0.8, UNDER + 0.1).cut(mid(0, 0, GLASS[0] + 0.6, GLASS[1] + 0.6, -1, UNDER))
    solid.append(frame)
    out = [mid(0, 0, 88.0, 56.4, 0, FACE + 1, 4.0)]
    bevel = mid(0, 0, 91.0, 59.4, UNDER + 0.8, FACE, 5.5)
    out.append(bevel.makeChamfer(1.49, [e for e in bevel.Edges if abs(e.BoundBox.ZMax - UNDER - 0.8) < 1e-6]))
    for x, y in POSTS:
        solid.append(cyl(x, y, POST, MEET, UNDER + 0.1))
        out += [cyl(x, y, INSERT_HOLE / 2, MEET - 1, MEET + INSERT_L + 0.5), cyl(x, y, FREE, MEET, MEET + INSERT_L + 3.5),
                Part.makeCone(INSERT_HOLE / 2 + 0.25, INSERT_HOLE / 2, 0.6, V(x, y, MEET))]
    # the round buttons
    for row in (AB, SELECT_START):
        for x, y in row:
            solid.append(mid(x, y, BRIM_D + 3.4, SW + 5.4, ROUND_SW, UNDER + 0.1))
            out += body_hole(x, y, ROUND_SW - 1, ROUND_SW + SW_BODY + 0.1)
            out += [cyl(x, y, BRIM_D / 2 + FIT, ROUND_SW, UNDER), cyl(x, y, CAP_HOLE / 2, 0, FACE + 1),
                    Part.makeCone(CAP_HOLE / 2, CAP_HOLE / 2 + 0.4, 0.4, V(x, y, FACE - 0.4))]     # the first layer spreads
        for x in ROW_SCREWS:
            solid.append(cyl(x, row[0][1], 3.0, ROUND_SW, UNDER + 0.1))
            out.append(cyl(x, row[0][1], PILOT, ROUND_SW - 1, 2.6))
    # the cross
    for sx in (-1, 1):
        for sy in (-1, 1):
            x, y = PAD[0] + sx * 15, PAD[1] + sy * 15
            solid.append(cyl(x, y, 3.0, PAD_SW, UNDER + 0.1))
            out.append(cyl(x, y, PILOT, PAD_SW - 1, PAD_SW + 8.5))
    out.append(cross(FIT, 0, FACE + 1, 1.5))
    # the speaker: a box for it, open at the wire's end, and slots
    x, y = SPEAKER_AT
    w, h = SPEAKER[0] + 0.5, SPEAKER[1] + 0.5
    solid.append(mid(x, y, w + 2.8, h + 2.8, UNDER - 4.5, UNDER + 0.1).cut([mid(x, y, w, h, -9, UNDER), box(x, x + 20, y - 2, y + 2, -9, UNDER)]))
    for i in range(5):
        slot = mid(0, 0, 1.6, 9.0, 0, FACE + 1, 0.79)
        slot.rotate(V(0, 0, 0), V(0, 0, 1), -20)
        slot.translate(V(x - 6.0 + i * 3.0, y, 0))
        out.append(slot)
    # below the edge it goes into the back shell
    out.append(outline(-30, SPLIT, -5).cut([outline(-31, SPLIT + 1, WALL + 0.3)] + [cyl(x, y, POST, -31, SPLIT + 1) for x, y in POSTS]))
    return cut(fuse(solid), out)


def colours():                                      # let into the front: black and red
    z0, z1 = FACE - INLAY, FACE
    black = [mid(PAD[0], -1.5, 41.0, 61.0, z0, z1, 3.0), mid(71.0, -1.5, 41.0, 61.0, z0, z1, 3.0)]
    ring = cross(1.8, z0, z1, 2.0).cut(cross(FIT, z0, z1, 1.5))
    grey = [mid(x, y, 16.4, 16.4, z0, z1, 1.5) for x, y in AB] + [ring, mid(71.0, SELECT_START[0][1], 36.0, 16.0, z0, z1, 3.0)]
    red = [words("B", 4.2, AB[0][0], -3.6, z0, z1), words("A", 4.2, AB[1][0], -3.6, z0, z1),
           words("SELECT", 2.9, SELECT_START[0][0], -11.6, z0, z1), words("START", 2.9, SELECT_START[1][0], -11.6, z0, z1),
           words("nes-touch3", 4.4, 71.0, 22.5, z0, z1)]
    return fuse(black).cut(grey), Part.makeCompound([s for t in red for s in t.Solids])


# ---- What holds the switches

def row_plate(row):
    y = row[0][1]
    s = fuse([box(ROW_SCREWS[0] - 3, ROW_SCREWS[1] + 2.1, y - 8.5, y + 8.5, ROUND_SW - PLATE, ROUND_SW)])
    out = [cyl(x, y, FREE, -30, 30) for x in ROW_SCREWS] + [cyl(x, y, HEAD, -30, ROUND_SW - PLATE + SUNK) for x in ROW_SCREWS]
    for x, _ in row:
        out += leg_holes(x, y, -30, 30)
    out += [cyl(x, py, POST + 0.3, -30, 30) for x, py in POSTS]
    return cut(s, out)


def pad_plate():
    x, y = PAD
    s = [mid(x, y, 42, 42, PAD_SW - PLATE, PAD_SW, 4.0), cyl(x, y, 3.2, PAD_SW - 0.1, PAD_SW + SW_STEM - PIVOT_GAP - 1.2)]
    top = PAD_SW + SW_STEM - PIVOT_GAP
    s.append(Part.makeCone(3.2, 1.6, 1.2, V(x, y, top - 1.2)))
    out = [cyl(x + sx * 15, y + sy * 15, FREE, -30, 30) for sx in (-1, 1) for sy in (-1, 1)]
    walls = []
    for sx, sy, legs in pad_switches():
        walls.append(mid(sx, sy, *((SW + 2.4, SW + 3.0) if legs else (SW + 3.0, SW + 2.4)), PAD_SW - 0.1, PAD_SW + 3.4))
        out += leg_holes(sx, sy, -30, 30, legs)
    holes = [h for sx, sy, legs in pad_switches() for h in body_hole(sx, sy, PAD_SW, 0, legs)]
    keep = [cyl(x + sx * 15, y + sy * 15, 3.4, PAD_SW, 0) for sx in (-1, 1) for sy in (-1, 1)]
    s.append(fuse(walls).cut(holes + keep))
    out += [cyl(px, py, POST + 0.3, -30, 30) for px, py in POSTS]
    return cut(fuse(s), out)


def pad_cross():
    x, y = PAD
    low, top = PAD_SW + SW_STEM, FACE + 2.6
    body = cross(0, low, top)
    body = body.makeChamfer(0.6, [e for e in body.Edges if abs(e.BoundBox.ZMin - top) < 1e-6])
    out = [Part.makeSphere(14.0, V(x, y, top + 14.0 - 1.0))]
    for dx, dy in ((0, 1), (0, -1), (1, 0), (-1, 0)):       # arrows
        tip, base = 14.8, 11.2
        p = [V(x + dx * a + dy * b, y + dy * a + dx * b, top - 0.6) for a, b in ((tip, 0), (base, 2.6), (base, -2.6), (tip, 0))]
        out.append(Part.Face(Part.makePolygon(p)).extrude(V(0, 0, 2)))
    return cut(fuse([body, cross(FLANGE, low, low + 2.0, 2.0)]), out)


# ---- The back shell

def back():
    solid = [outline(BACK, SPLIT, rim=2.0, low=True).cut(outline(FLOOR, SPLIT + 1, WALL))]
    out = []
    for px, py in POSTS:
        solid.append(cyl(px, py, 4.1, FLOOR - 0.1, MEET))
        seat = BACK + HEAD_DEEP
        out += [cyl(px, py, HEAD, BACK - 1, seat), cyl(px, py, FREE, seat + 0.3, MEET + 1),     # 0.3: a skin, so that it prints
                cyl(px, py, POST + 0.3, MEET, SPLIT + 3)]   # the front's post reaches into the wall
    for px, py in [(sx * PILLARS[0], sy * PILLARS[1]) for sx in (-1, 1) for sy in (-1, 1)]:
        seat = PILLAR_Z - UNDER_HEAD
        solid.append(cyl(px, py, 4.1, FLOOR - 0.1, PILLAR_Z))
        out += [cyl(px, py, HEAD_25, BACK - 1, seat), cyl(px, py, FREE_25, seat + 0.3, PILLAR_Z + 1)]    # 0.3: a skin, so that it prints
    # the battery's bay
    w, h = BATTERY[0] + 1.0, BATTERY[1] + 1.0
    by = -15.0 + h / 2
    solid.append(mid(0, by, w + 2.8, h + 2.8, FLOOR - 0.1, FLOOR + 4.5).cut([mid(0, by, w, h, -30, 0), mid(0, by, w + 9, 20, FLOOR, 0), mid(12, by + 15, 16, 20, FLOOR, 0)]))
    # the SD card: a guide, and a hollow for the finger nail
    solid.append(box(SD_X - 11, SD_X + 11, 27.9, H / 2 - WALL + 0.1, FLOOR - 0.1, SPLIT))
    out += [box(SD_X - 9, SD_X + 9, 29.6, H, -13.0, SPLIT + 1), mid(SD_X, 29, 12.4, 6, SD_Z - 1.6, SD_Z + 1.6), mid(SD_X, 29, 9, 6, SD_Z - 2.6, SD_Z + 2.2)]
    # PWR's button, and pin holes for RST and BOOT
    out.append(mid(PWR_X, H / 2, 7.0, 10, SIDE_Z - 1.8, SIDE_Z + 1.8))
    for x in (16.5, 8.0):
        out.append(Part.makeCylinder(1.0, 10, V(x, H / 2 - 5, SIDE_Z), V(0, 1, 0)))
    # the USB socket's opening, with a plate behind it that slides in from above
    out.append(mid(L / 2, PORT_Y, 10, PORT_W, *PORT_Z))
    x = L / 2 - WALL
    for s in (-1, 1):
        rail = box(x - 4.2, x + 0.1, *sorted((PORT_Y + s * 13.4, PORT_Y + s * 17)), FLOOR - 0.1, -10.7)
        solid.append(rail.cut(box(x - 1.4, x + 1, *sorted((PORT_Y + s * 13, PORT_Y + s * 15.3)), FLOOR - 1, 0)))
    out.append(box(x - 0.1, x + PORT_IN, PORT_Y - 15.3, PORT_Y + 15.3, FLOOR, SPLIT + 1))
    out += [cyl(ROW_SCREWS[1], row[0][1], 3.4, -11.5, SPLIT + 3) for row in (AB, SELECT_START)]      # room for two screw heads
    # lips that reach into the front
    for w, place in ((60, (0, -1, 0, 0)), (12, (-5, 1, 0, 0)), (8, (-20, 0, -1, 0)), (7, (21, 0, 1, 0))):
        at, sy, sx, _ = place
        d, t = (H / 2 if sy else L / 2) - WALL, 1.2
        p = [(d + 0.1, SPLIT - 4), (d + 0.1, SPLIT), (d - 0.2, SPLIT), (d - 0.2, SPLIT + 1.8), (d - 0.2 - t, SPLIT + 1.8), (d - 0.2 - t, SPLIT - 2.6)]
        pts = [V(at - w / 2, (sy or sx) * a, z) if sy else V((sy or sx) * a, at - w / 2, z) for a, z in p]
        solid.append(Part.Face(Part.makePolygon(pts + pts[:1])).extrude(V(w, 0, 0) if sy else V(0, w, 0)))
    # air
    for i in range(7):
        out.append(mid(-18 + i * 6, -23.5, 2.0, 10.0, BACK - 1, FLOOR + 1, 0.99))
    return cut(fuse(solid), out)


def power_button():                                 # goes in from inside, before the display
    # The switch is on the back of the board (-6.4), from 0.3 inside its edge: the leg that presses has to pass behind the board.
    # The shoulders stop at the board's edge (27.25) after 1.2 mm: so it cannot fall in
    out, leg, shoulder, wall = H / 2 + 1.8, 26.4, 28.45, H / 2 - WALL - 0.3
    body = box(PWR_X - 3.3, PWR_X + 3.3, 30.8, out, SIDE_Z - 1.6, SIDE_Z + 1.6)
    body = body.makeChamfer(0.4, [e for e in body.Edges if e.BoundBox.YMin > out - 0.01])      # printed on this end
    pin = box(PWR_X - 1.5, PWR_X + 1.5, leg, 30.8, SIDE_Z - 1.45, -6.7)
    pin = pin.makeChamfer(0.5, [e for e in pin.Edges if e.BoundBox.YMax < leg + 0.01 and e.BoundBox.ZMin > -6.71])     # the switch slides past
    return fuse([body, pin, box(PWR_X - 5, PWR_X + 5, shoulder, wall, SIDE_Z - 2.6, SIDE_Z + 2.4)])


def port_plate(usb):
    x = L / 2 - WALL + PORT_IN - 2.05
    s = box(x, x + 1.8, PORT_Y - 15, PORT_Y + 15, FLOOR + 0.1, -10.8)
    if not usb:
        return s
    z = sum(PORT_Z) / 2
    w, h = USB_BODY[0] / 2 + 0.3, USB_BODY[1] / 2 + 0.3
    out = [box(x - 1, x + 4, PORT_Y - w, PORT_Y + w, z - h, z + h)]
    for side in (-1, 1):                                # short slots, for holes 15.4 to 16.6 apart
        out += [Part.makeCylinder(FREE_25, 9, V(x - 1, PORT_Y + side * (USB_HOLES / 2 + d), z), V(1, 0, 0)) for d in (-0.3, 0, 0.3)]
    return cut(s, [fuse(out[1:4]), fuse(out[4:]), out[0]])


# ---- Stand-ins for what is bought: to check and to draw

def switch(x, y, z, cap):
    s = [mid(x, y, SW, SW, z, z + SW_BODY), mid(x, y, 3.8, 3.8, z, z + SW_STEM)]
    if cap:
        s += [cyl(x, y, BRIM_D / 2, z + SW_BRIM - 1, z + SW_BRIM), cyl(x, y, CAP_HOLE / 2 - 0.3, z + SW_BRIM - 1, z + SW_CAP)]
    return fuse(s)


def stand_ins():
    d = {f"cap{i}": switch(x, y, ROUND_SW, True) for i, (x, y) in enumerate(AB + SELECT_START)}
    d.update({f"switch{i}": switch(x, y, PAD_SW, False) for i, (x, y, _) in enumerate(pad_switches())})
    for i, (x, y, z) in enumerate([(x, row[0][1], ROUND_SW - PLATE + SUNK) for row in (AB, SELECT_START) for x in ROW_SCREWS]
                                  + [(PAD[0] + sx * 15, PAD[1] + sy * 15, PAD_SW - PLATE) for sx in (-1, 1) for sy in (-1, 1)]):
        d[f"head{i}"] = cyl(x, y, 3.0, z - 2.4, z)
    d["battery"] = mid(0, -15.0 + (BATTERY[1] + 1) / 2, BATTERY[0], BATTERY[1], FLOOR + 0.05, FLOOR + 0.05 + BATTERY[2])
    d["speaker"] = mid(*SPEAKER_AT, *SPEAKER[:2], UNDER - SPEAKER[2], UNDER)
    x, z = L / 2 - WALL + PORT_IN - 0.25, sum(PORT_Z) / 2             # the socket's plate, what is behind it, its nuts
    d["usb_face"] = box(x, x + USB_THICK, PORT_Y - USB_FACE[0] / 2, PORT_Y + USB_FACE[0] / 2, z - USB_FACE[1] / 2, z + USB_FACE[1] / 2)
    d["usb_socket"] = box(x - USB_DEEP, x, PORT_Y - USB_BODY[0] / 2, PORT_Y + USB_BODY[0] / 2, z - USB_BODY[1] / 2, z + USB_BODY[1] / 2)
    for i, side in enumerate((-1, 1)):
        d[f"usb_nut{i}"] = Part.makeCylinder(2.9, 2.0, V(x - 1.8 - 2.0, PORT_Y + side * USB_HOLES / 2, z), V(1, 0, 0))
    d["usb_plug"] = box(39.0, 64.0, -12.8, -1.2, -11.0, -4.5)      # a straight one, in the lower socket
    return d


def waveshare():
    name = os.environ.get("WAVESHARE")
    if not name:
        return []
    s = Part.Shape()
    s.read(name)
    s.rotate(V(0, 0, 0), V(0, 0, 1), 90)            # theirs: x up, y to the left
    return s.Solids


# ----

def save(shape, name, turn=None):
    s = shape.copy()
    if turn:
        s.rotate(V(0, 0, 0), *turn)
    mesh = MeshPart.meshFromShape(Shape=s, LinearDeflection=0.05, AngularDeflection=0.3, Relative=False)
    if not mesh.isSolid() or mesh.hasNonManifolds() or mesh.hasSelfIntersections():
        print("PROBLEM: not a clean mesh:", os.path.basename(name), mesh.isSolid(), mesh.hasNonManifolds(), mesh.hasSelfIntersections())
    mesh.write(name)


def main():
    os.makedirs(ALL, exist_ok=True)
    black, red = colours()
    shell = front()
    grey = cut(shell, [black, red])
    black = black.common(shell).cut(red)
    red = red.common(shell)
    parts = {"front": grey, "front-black": black, "front-red": red, "back": back(), "cross": pad_cross(), "cross-plate": pad_plate(),
             "ab-plate": row_plate(AB), "select-start-plate": row_plate(SELECT_START), "power-button": power_button(),
             "port-plate": port_plate(False), "port-plate-usb": port_plate(True)}
    face_down, on_edge, on_end = (V(0, 1, 0), 180), (V(0, 1, 0), 90), (V(1, 0, 0), -90)
    turns = {"front": face_down, "front-black": face_down, "front-red": face_down, "port-plate": on_edge, "port-plate-usb": on_edge, "power-button": on_end}
    # The first thing to print: the cross and A and B, cut out of the front
    whole = shell.common(fuse([mid(*PAD, 41, 41, PAD_SW, 20), box(47.7, 93.3, -1.0, 17.0, ROUND_SW, 20)]))
    tests = {"test-cross-front": max(whole.Solids, key=lambda s: -s.BoundBox.XMin), "test-ab-front": max(whole.Solids, key=lambda s: s.BoundBox.XMax)}
    corner = box(-56.5, -47.0, -36, -24.5, -30, 20)        # one screw of the halves
    tests.update({f"test-screw-{n}": max(s.common(corner).Solids, key=lambda s: s.Volume) for n, s in (("front", shell), ("back", parts["back"]))})
    tests["test-usb-back"] = max(parts["back"].common(box(86, 96, -24, 13, -30, -9)).Solids, key=lambda s: s.Volume)      # the socket's place
    good = True

    def fail(*what):
        nonlocal good
        good = False
        print("PROBLEM:", *what)
    for name, s in parts.items():
        if not s.isValid() or ("front-" not in name and len(s.Solids) != 1):
            fail(name, "valid" if s.isValid() else "not valid", len(s.Solids), "solids")
    for name, s in {**parts, **tests}.items():
        save(s, os.path.join(OUT, name + ".stl"), turns.get(name) or (face_down if name in tests and not name.endswith("-back") else None))
        save(s, os.path.join(ALL, name + ".stl"))
        b = s.BoundBox
        print(f"{name:20} {b.XLength:6.1f} x {b.YLength:5.1f} x {b.ZLength:4.1f}   {s.Volume / 1000 * 1.24:5.1f} g solid")
    others = stand_ins()
    for name, s in others.items():
        save(s, os.path.join(ALL, name + ".stl"))
    pieces = {**{n: s for n, s in parts.items() if n not in ("front", "front-black", "front-red", "port-plate")}, "front": shell, **others}
    names = list(pieces)

    def hit(a, b):
        return a.common(b).Volume if a.BoundBox.intersect(b.BoundBox) else 0
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            v = hit(pieces[a], pieces[b])
            if v > 0.05:
                box_ = pieces[a].common(pieces[b]).BoundBox
                fail(a, "and", b, f"collide: {v:.2f} mm3 at x {box_.XMin:.1f} {box_.XMax:.1f} y {box_.YMin:.1f} {box_.YMax:.1f} z {box_.ZMin:.1f} {box_.ZMax:.1f}")
    theirs = waveshare()
    pieces["power-button"] = parts["power-button"].copy()       # pushed out; and the real switch is 0.2 further in than theirs (the user)
    pieces["power-button"].translate(V(0, 0.5, 0))
    for n, w in enumerate(theirs):
        b = w.BoundBox
        w = Part.makeBox(b.XLength, b.YLength, b.ZLength, V(b.XMin, b.YMin, b.ZMin)) if len(w.Faces) > 80 or b.DiagonalLength < 6 else w
        for a in names:
            if a == "usb_plug":
                continue
            v = hit(pieces[a], w)
            if v > 0.05:
                fail(a, "and Waveshare's part", n, f"collide: {v:.2f} mm3 at x {b.XMin:.1f} {b.XMax:.1f} y {b.YMin:.1f} {b.YMax:.1f} z {b.ZMin:.1f} {b.ZMax:.1f}")
    # The cross pressed: 0.5 mm down at one end, turning about the pivot
    for axis, name in ((V(1, 0, 0), "up/down"), (V(0, 1, 0), "left/right")):
        for sign in (-1, 1):
            c = parts["cross"].copy()
            c.rotate(V(PAD[0], PAD[1], PAD_SW + SW_STEM - PIVOT_GAP), axis, sign * 2.1)
            c.translate(V(0, 0, -PIVOT_GAP))
            v = hit(c, shell)
            if v > 0.05:
                fail("the cross pressed", name, f"touches the front: {v:.2f} mm3")
    print(len(theirs), "parts of Waveshare's looked at;", "all fits" if good else "NOT RIGHT YET")


try:
    main()
except Exception:
    import traceback
    traceback.print_exc()
sys.stdout.flush()
os._exit(0)

"""Pictures of the shell, from what tools/case.py has written. With FreeCAD's Python (numpy, Pillow):

    "C:/Program Files/FreeCAD 1.0/bin/python.exe" tools/case_render.py front|back|inside-front|plates|inside-back|exploded out.png [screen.png]
"""
import math
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ALL = Path(__file__).resolve().parents[1] / "case" / "build"
GREY, DARK, BLACK, RED = (206, 204, 198), (92, 93, 98), (38, 39, 42), (200, 24, 30)
COLOUR = {"front": GREY, "front-black": BLACK, "front-red": RED, "back": DARK, "cross": BLACK, "cap0": RED, "cap1": RED, "cap2": (70, 71, 76), "cap3": (70, 71, 76),
          "power-button": RED, "port-plate-usb": (150, 150, 150), "cross-plate": (230, 170, 60), "ab-plate": (230, 170, 60),
          "select-start-plate": (230, 170, 60), "battery": (90, 150, 210), "speaker": (90, 190, 120), "switch0": (60, 60, 60)}
W, H, SS = 1400, 760, 2


def stl(name):
    f = ALL / (name + ".stl")
    data = f.read_bytes()
    n = struct.unpack_from("<I", data, 80)[0]
    a = np.frombuffer(data, dtype=np.dtype([("n", "<3f4"), ("v", "<9f4"), ("a", "<u2")]), count=n, offset=84)
    return a["v"].reshape(-1, 3, 3).astype(float)


def slab(x0, x1, y0, y1, z0, z1):
    p = np.array([[x, y, z] for z in (z0, z1) for y in (y0, y1) for x in (x0, x1)], float)
    q = [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)]
    return np.array([p[[a, b, c]] for a, b, c, d in q] + [p[[a, c, d]] for a, b, c, d in q])


def draw(parts, turn, tilt, scale, screen=None, centre=(0, 0, -9)):
    w, h = W * SS, H * SS
    img = np.full((h, w, 3), 246.0)
    depth = np.full((h, w), -1e9)
    a, b = math.radians(turn), math.radians(tilt)
    m = np.array([[1, 0, 0], [0, math.cos(b), -math.sin(b)], [0, math.sin(b), math.cos(b)]]) @ np.array([[math.cos(a), 0, math.sin(a)], [0, 1, 0], [-math.sin(a), 0, math.cos(a)]])
    light = np.array([-0.35, 0.55, 0.76])
    light /= np.linalg.norm(light)
    for tri, colour in parts:
        v = (tri - np.array(centre)) @ m.T
        nrm = np.cross(v[:, 1] - v[:, 0], v[:, 2] - v[:, 0])
        size = np.linalg.norm(nrm, axis=1)
        keep = (size > 1e-9) & (nrm[:, 2] > 0)
        v, nrm, world = v[keep], nrm[keep] / size[keep][:, None], tri[keep]
        shade = 0.42 + 0.62 * np.clip(nrm @ light, 0, 1)
        x, y = v[:, :, 0] * scale * SS + w / 2, h / 2 - v[:, :, 1] * scale * SS
        for i in range(len(v)):
            x0, x1 = max(0, int(x[i].min())), min(w - 1, int(x[i].max()) + 1)
            y0, y1 = max(0, int(y[i].min())), min(h - 1, int(y[i].max()) + 1)
            if x0 > x1 or y0 > y1:
                continue
            gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
            (ax, bx, cx), (ay, by, cy) = x[i], y[i]
            d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
            if abs(d) < 1e-9:
                continue
            p = ((by - cy) * (gx - cx) + (cx - bx) * (gy - cy)) / d
            q = ((cy - ay) * (gx - cx) + (ax - cx) * (gy - cy)) / d
            r = 1 - p - q
            z = p * v[i, 0, 2] + q * v[i, 1, 2] + r * v[i, 2, 2]
            part = depth[y0:y1 + 1, x0:x1 + 1]
            ok = (p >= -1e-6) & (q >= -1e-6) & (r >= -1e-6) & (z > part)
            if not ok.any():
                continue
            part[ok] = z[ok]
            c = np.array(colour, float) * shade[i]
            if colour == "screen" or (isinstance(colour, tuple) and colour == (1, 2, 3)):
                pt = p[..., None] * world[i, 0] + q[..., None] * world[i, 1] + r[..., None] * world[i, 2]
                sx = np.clip(((pt[..., 0] + 36.72) / 73.44 * screen.shape[1]).astype(int), 0, screen.shape[1] - 1)
                sy = np.clip(((24.48 - pt[..., 1]) / 48.96 * screen.shape[0]).astype(int), 0, screen.shape[0] - 1)
                img[y0:y1 + 1, x0:x1 + 1][ok] = screen[sy, sx][ok]
            else:
                img[y0:y1 + 1, x0:x1 + 1][ok] = np.clip(c, 0, 255)
    return Image.fromarray(img.astype(np.uint8)).resize((W, H), Image.LANCZOS)


def main():
    view, out = sys.argv[1:3]
    screen = np.array(Image.open(sys.argv[3]).convert("RGB")) if len(sys.argv) > 3 else np.full((2, 3, 3), 25, np.uint8)
    face = ["front", "front-black", "front-red", "cross", "cap0", "cap1", "cap2", "cap3"]
    rear = ["back", "power-button", "port-plate-usb"]
    lcd = [(slab(-46.2, 46.2, -30.5, 30.5, -0.3, 1.3), (22, 22, 24)), (slab(-36.72, 36.72, -24.48, 24.48, 1.2, 1.35), (1, 2, 3))]
    board = [(slab(-39, 39, -27.2, 27.2, -6.4, -0.4), (40, 90, 60)), (slab(-20.3, 20.4, -26.3, -19.9, -11.5, -6.4), (30, 30, 30))]

    def get(names, up=0.0):
        return [(stl(n) + np.array([0, 0, up]), COLOUR.get(n, (60, 60, 60))) for n in names]
    if view == "front":
        img = draw(get(face + rear) + lcd, -14, 24, 6.4, screen)
    elif view == "back":
        img = draw(get(face + rear) + lcd, 194, 20, 6.4, screen)
    elif view == "inside-front":        # the front, from behind
        img = draw(get(face + ["switch0", "switch1", "switch2", "switch3", "speaker"]), 180, 25, 6.4)
    elif view == "plates":
        img = draw(get(face + ["cross-plate", "ab-plate", "select-start-plate", "speaker"]), 180, 25, 6.4)
    elif view == "inside-back":
        img = draw(get(rear + ["battery"]), 0, 28, 6.4)
    else:
        lift = [(t + np.array([0, 0, 0]), c) for t, c in lcd + board]
        img = draw(get(["front", "front-black", "front-red"], 62) + get(["cross", "cap0", "cap1", "cap2", "cap3"], 44) + get(["switch0", "switch1", "switch2", "switch3"], 26)
                   + get(["cross-plate", "ab-plate", "select-start-plate"], 18) + [(t + np.array([0, 0, -14]), c) for t, c in lift] + get(["battery"], -40) + get(rear, -62), -28, 62, 3.4, screen, (0, 0, 4))
    img.save(out)


main()

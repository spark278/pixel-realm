"""Paints data/sprites/ui/creator_background.png: a tavern interior at night, pixel by pixel in code
(no ComfyUI). 336x192 art pixels, shown by the character creator at 2x (the hero's pixel size),
with the hero standing on the rug between the counter and the fireplace. The scene is drawn
CROP pixels wider and its left edge cut off, so the coordinates below are of that wider canvas.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\tavern_background.py [--preview]

How: every pixel gets a material (a ramp of colours, dark to light) and a base brightness from its
shape (plank seams, bevels, shadows). Warm light from the fire, the lantern and a candle is added,
and the sum picks the ramp colour with a light ordered dither, so gradients stay crisp pixels.
Small things (bottles, flames, the window) are painted with fixed colours over that.
"""
import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "data", "sprites", "ui", "creator_background.png")
PREVIEW = os.path.join(ROOT, "art_prototype", "tavern_background_preview.png")

CROP = 60
W, H = 336 + CROP, 192
WALL_Y = 128   # where the back wall meets the floor
BEAM_Y = 44    # the big ceiling beam
FIRE = (181, 113)
LANTERNS = [(128, 64), (300, 64)]
CANDLE = (84, 103)

RAMPS = {
    "wood": [(24, 13, 10), (40, 24, 16), (60, 36, 22), (84, 52, 30), (112, 72, 40), (146, 98, 56), (178, 126, 74)],
    "dark": [(16, 9, 8), (28, 16, 12), (44, 26, 17), (64, 38, 23), (88, 54, 31), (116, 74, 42), (146, 98, 56)],
    "floor": [(22, 12, 9), (38, 22, 14), (58, 35, 21), (82, 51, 29), (108, 70, 39), (140, 94, 52), (172, 120, 68)],
    "stone": [(24, 18, 18), (40, 30, 28), (60, 46, 40), (84, 64, 52), (110, 84, 66), (138, 106, 80), (166, 130, 96)],
    "rug": [(30, 8, 12), (52, 14, 18), (78, 22, 26), (106, 32, 32), (136, 46, 38), (166, 66, 46), (194, 94, 58)],
    "gold": [(36, 24, 10), (62, 42, 16), (94, 66, 24), (130, 94, 34), (166, 124, 46), (204, 160, 70), (236, 200, 110)],
    "soot": [(8, 6, 7), (14, 10, 10), (22, 14, 12), (34, 20, 15), (52, 28, 18), (76, 38, 20), (104, 52, 24)],
    "pewter": [(26, 26, 32), (44, 44, 52), (66, 66, 74), (92, 90, 96), (120, 116, 118), (152, 146, 140), (186, 178, 166)],
}
MATS = list(RAMPS)
BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0

ys, xs = np.mgrid[0:H, 0:W]
mat = np.zeros((H, W), np.int32)       # index into MATS
base = np.zeros((H, W))                # brightness from the shape, about -0.5..0.5
fixed = np.zeros((H, W, 4), np.uint8)  # painted colours that skip the lighting (alpha 255 = used)
rng = np.random.default_rng(7)


def box(x0, y0, x1, y1):
    """Mask of the inclusive rectangle."""
    return (xs >= x0) & (xs <= x1) & (ys >= y0) & (ys <= y1)


def fill(mask, material, b=0.0):
    mat[mask] = MATS.index(material)
    base[mask] = b


def shade(mask, d):
    base[mask] += d[mask] if isinstance(d, np.ndarray) else d


def paint(x, y, c):
    if 0 <= x < W and 0 <= y < H:
        fixed[y, x] = (*c, 255)


def prect(x0, y0, x1, y1, c):
    fixed[max(0, y0):y1 + 1, max(0, x0):x1 + 1] = (*c, 255)


# ------------------------------------------------------------------ walls and ceiling
def planks(x0, y0, x1, y1, material, height, b=0.0, joints=(26, 58)):
    """Horizontal boards: a lit top row, a dark seam at the bottom, staggered butt joints and
    a little grain."""
    fill(box(x0, y0, x1, y1), material, b)
    for top in range(y0, y1 + 1, height):
        bot = min(top + height - 1, y1)
        shade(box(x0, top, x1, bot), rng.uniform(-0.07, 0.07))
        shade(box(x0, top, x1, top), 0.08)
        shade(box(x0, bot, x1, bot), -0.38)
        x = x0 + int(rng.integers(0, joints[1]))
        while x <= x1:
            shade(box(x, top, x, bot - 1), -0.32)
            shade(box(x + 1, top, x + 1, bot - 1), 0.07)
            x += int(rng.integers(*joints))
        for _ in range((x1 - x0) // 9):  # grain streaks
            gx, gy = int(rng.integers(x0, x1 - 6)), int(rng.integers(top + 1, max(top + 2, bot)))
            shade(box(gx, gy, gx + int(rng.integers(2, 7)), gy), -0.12)


def beam(x0, y0, x1, y1):
    fill(box(x0, y0, x1, y1), "dark", 0.0)
    shade(box(x0, y0, x1, y0), 0.2)
    shade(box(x0, y1 - 1, x1, y1), -0.3)
    for x in range(x0 + 20, x1, 47):  # pegs
        paint(x, (y0 + y1) // 2, RAMPS["dark"][1])


def post(x0, x1, y0, y1):
    fill(box(x0, y0, x1, y1), "dark", 0.0)
    shade(box(x0, y0, x0, y1), 0.16)
    shade(box(x1, y0, x1, y1), -0.3)


planks(0, 0, W - 1, BEAM_Y - 1, "dark", 5, -0.12)           # ceiling boards in the dark
for x in range(14, W, 64):                                    # rafters going back
    fill(box(x, 0, x + 5, BEAM_Y - 1), "dark", -0.05)
    shade(box(x, 0, x, BEAM_Y - 1), 0.12)
planks(0, BEAM_Y, W - 1, WALL_Y - 1, "wood", 7, 0.0)
beam(0, BEAM_Y - 2, W - 1, BEAM_Y + 5)
for x0 in (258, 388):
    post(x0, x0 + 6, BEAM_Y + 6, WALL_Y - 1)
shade(box(0, BEAM_Y + 6, W - 1, BEAM_Y + 8), -0.25)          # shadow under the beam

# ------------------------------------------------------------------ shelves with bottles and mugs
GLASS = [((38, 92, 54), (70, 142, 80), (150, 210, 140)), ((120, 64, 18), (176, 104, 32), (236, 180, 90)),
         ((96, 22, 30), (150, 38, 44), (220, 110, 100)), ((36, 52, 104), (60, 86, 156), (150, 180, 230)),
         ((70, 56, 36), (112, 92, 60), (190, 170, 120))]
CORK = (92, 60, 34)


def bottle(x, floor_y, kind, h):
    dark, mid, light = GLASS[kind]
    w = 3 if h < 9 else 4
    top = floor_y - h
    neck = top + max(2, h // 3)
    prect(x, neck, x + w - 1, floor_y, mid)
    prect(x + w - 1, neck, x + w - 1, floor_y, dark)
    prect(x, neck + 1, x, floor_y - 1, light)
    nx = x + (w - 1) // 2
    prect(nx, top + 1, nx, neck - 1, mid)
    paint(nx, top, CORK)
    if w == 4:
        prect(x + 1, neck + 3, x + 2, neck + 4, (214, 196, 150))  # label


def mug(x, floor_y):
    r = RAMPS["pewter"]
    prect(x, floor_y - 4, x + 3, floor_y, r[3])
    prect(x + 3, floor_y - 4, x + 3, floor_y, r[1])
    prect(x, floor_y - 4, x, floor_y, r[5])
    paint(x + 4, floor_y - 3, r[2]); paint(x + 5, floor_y - 2, r[2]); paint(x + 4, floor_y - 1, r[2])
    paint(x + 1, floor_y - 5, (232, 220, 190)); paint(x + 2, floor_y - 5, (232, 220, 190))  # foam


def shelf(x0, x1, y):
    fill(box(x0, y, x1, y + 2), "dark", 0.1)
    shade(box(x0, y, x1, y), 0.18)
    shade(box(x0, y + 3, x1, y + 5), -0.3)  # shadow on the wall below
    for bx in (x0 + 2, x1 - 3):
        fill(box(bx, y + 3, bx + 1, y + 6), "dark", -0.1)
    x = x0 + 3
    while x < x1 - 6:
        if rng.random() < 0.18:
            mug(x, y - 1)
            x += 8
        else:
            bottle(x, y - 1, int(rng.integers(0, len(GLASS))), int(rng.integers(7, 13)))
            x += int(rng.integers(5, 8))
        if rng.random() < 0.12:
            x += 4


for sy in (72, 90):
    shelf(22, 150, sy)
# ------------------------------------------------------------------ the counter
CTOP, CX0, CX1 = 106, 14, 152
fill(box(CX0, CTOP, CX1, CTOP + 3), "wood", 0.22)
shade(box(CX0, CTOP, CX1, CTOP), 0.18)
shade(box(CX0, CTOP + 3, CX1, CTOP + 3), -0.3)
fill(box(CX0 + 1, CTOP + 4, CX1 - 1, WALL_Y + 1), "wood", -0.05)
for x in range(CX0 + 1, CX1, 14):                   # panels with a bevel
    shade(box(x, CTOP + 4, x + 1, WALL_Y + 1), -0.34)
    shade(box(x + 3, CTOP + 7, x + 11, WALL_Y - 2), 0.06)
    shade(box(x + 3, CTOP + 7, x + 11, CTOP + 7), 0.12)
    shade(box(x + 3, WALL_Y - 2, x + 11, WALL_Y - 2), -0.18)
shade(box(CX0 + 1, WALL_Y, CX1 - 1, WALL_Y + 1), -0.25)
mug(60, CTOP - 1)
mug(104, CTOP - 1)
bottle(118, CTOP - 1, 1, 10)
# Candle in a dish on the counter.
prect(81, CTOP - 1, 87, CTOP - 1, RAMPS["pewter"][4])
prect(83, CTOP - 6, 85, CTOP - 2, (226, 214, 180))
paint(85, CTOP - 6, (196, 182, 150))
paint(84, CTOP - 7, (60, 40, 30))
for (dx, dy), c in {(0, -8): (255, 240, 170), (0, -9): (255, 200, 90), (0, -10): (255, 150, 60)}.items():
    paint(84 + dx, CTOP + dy, c)

# ------------------------------------------------------------------ fireplace
FX0, FX1, FY0 = 160, 202, 80          # stone surround
OX0, OX1, OY0 = 168, 194, 100         # opening
fill(box(FX0 + 6, BEAM_Y + 6, FX1 - 6, FY0), "stone", -0.12)   # chimney breast
fill(box(FX0, FY0, FX1, WALL_Y + 2), "stone", -0.12)
for row, y in enumerate(range(BEAM_Y + 6, WALL_Y + 3, 5)):     # stone blocks with mortar
    off = 0 if row % 2 else 4
    shade(box(FX0, y, FX1, y) & (mat == MATS.index("stone")), -0.3)
    for x in range(FX0 + off, FX1 + 1, 8):
        shade(box(x, y, x, y + 4) & (mat == MATS.index("stone")), -0.3)
        shade(box(x + 1, y + 1, x + 6, y + 1) & (mat == MATS.index("stone")), 0.1)
    for x in range(FX0 + off + 1, FX1, 8):
        shade(box(x, y + 1, x + 6, y + 4) & (mat == MATS.index("stone")), rng.uniform(-0.08, 0.08))
shade(box(FX0 + 6, BEAM_Y + 6, FX0 + 6, FY0), 0.12)
shade(box(FX1 - 6, BEAM_Y + 6, FX1 - 6, FY0), -0.2)
# Mantel.
fill(box(FX0 - 4, FY0 - 3, FX1 + 4, FY0 + 1), "dark", 0.15)
shade(box(FX0 - 4, FY0 - 3, FX1 + 4, FY0 - 3), 0.2)
shade(box(FX0 - 4, FY0 + 1, FX1 + 4, FY0 + 1), -0.3)
# Opening with an arched top, soot inside.
arch = box(OX0, OY0, OX1, WALL_Y + 2) & ~((ys < OY0 + 4) & (np.abs(xs + 0.5 - (OX0 + OX1 + 1) / 2) > (OX1 - OX0) / 2 - (OY0 + 4 - ys) * 2))
fill(arch, "soot", 0.0)
shade(arch & (ys < OY0 + 7), -0.3)
fill(box(OX0 - 2, WALL_Y - 1, OX1 + 2, WALL_Y + 2), "stone", 0.12)  # hearth stone
# Things on the mantel.
mug(166, FY0 - 4)
bottle(176, FY0 - 4, 4, 9)
prect(190, FY0 - 9, 192, FY0 - 4, (226, 214, 180))
paint(191, FY0 - 10, (255, 210, 110))
prect(184, FY0 - 7, 187, FY0 - 4, RAMPS["gold"][4])
paint(187, FY0 - 7, RAMPS["gold"][2])

# Logs and fire (fixed colours: they make the light).
LOG = [(46, 26, 16), (76, 44, 24), (110, 66, 34)]
for (x0, x1, y) in ((171, 190, 123), (173, 192, 120)):
    prect(x0, y, x1, y + 2, LOG[1])
    prect(x0, y + 2, x1, y + 2, LOG[0])
    prect(x0, y, x1, y, LOG[2])
    paint(x1, y + 1, (200, 110, 50))
for x in range(170, 194):  # embers on the bed
    paint(x, 126, (255, 120, 40) if (x * 7) % 5 else (255, 200, 90))
    paint(x, 127, (150, 50, 20))
FLAME = {0: (120, 30, 16), 1: (210, 70, 24), 2: (250, 130, 40), 3: (255, 196, 80), 4: (255, 240, 180)}
for x in range(171, 193):
    t = (x - 171) / 21
    hgt = 7 + 11 * np.sin(t * np.pi) + 3 * np.sin(x * 1.9) + 2 * np.cos(x * 0.7)
    top = int(120 - hgt)
    for y in range(top, 121):
        k = (y - top) / max(1, 120 - top)
        centre = 1 - abs(t - 0.5) * 2
        lvl = int(np.clip(k * 3.2 + centre * 1.6 - 0.6, 0, 4))
        if (y - top) < 1:
            lvl = 0
        paint(x, y, FLAME[lvl])
for sx, sy in ((175, 96), (186, 92), (181, 89), (178, 99)):  # sparks
    paint(sx, sy, (255, 200, 90))

# ------------------------------------------------------------------ right side (under the panel)
# A window with the night outside.
WX0, WY0, WX1, WY1 = 222, 56, 252, 98
fill(box(WX0 - 3, WY0 - 3, WX1 + 3, WY1 + 4), "dark", 0.05)
shade(box(WX0 - 3, WY1 + 2, WX1 + 3, WY1 + 4), 0.12)
for y in range(WY0, WY1 + 1):
    for x in range(WX0, WX1 + 1):
        k = (y - WY0) / (WY1 - WY0)
        c = (14 + 10 * k, 22 + 16 * k, 46 + 22 * k)
        if BAYER[y % 4, x % 4] < 0.5 and k > 0.6:
            c = (22 + 12 * k, 34 + 16 * k, 62 + 20 * k)
        paint(x, y, tuple(int(v) for v in c))
for (sx, sy) in ((226, 60), (241, 63), (233, 71), (248, 58), (229, 81)):
    paint(sx, sy, (200, 214, 240))
for y in range(WY0 + 2, WY0 + 12):  # moon
    for x in range(WX1 - 12, WX1 - 1):
        if (x - (WX1 - 6.5)) ** 2 + (y - (WY0 + 6.5)) ** 2 <= 20:
            paint(x, y, (220, 226, 214) if x + y < WX1 + WY0 + 2 else (178, 188, 196))
for y in range(WY0 + 30, WY1 + 1):  # rooftops
    for x in range(WX0, WX1 + 1):
        if y > WY0 + 34 + 5 * np.sin(x * 0.35) + (3 if x > 238 else 0):
            paint(x, y, (10, 12, 22))
paint(232, 90, (240, 180, 80)); paint(233, 90, (240, 180, 80))  # a lit window far away
fixed[WY0:WY1 + 1, (WX0 + WX1) // 2] = (*RAMPS["dark"][2], 255)
fixed[(WY0 + WY1) // 2, WX0:WX1 + 1] = (*RAMPS["dark"][2], 255)
# Barrels against the wall.
for bx, by in ((276, 108), (296, 108), (286, 90)):
    m = (((xs - bx) / 9) ** 2 <= 1) & (ys >= by) & (ys <= by + 19)
    fill(m, "wood", 0.0)
    shade(m, -0.25 * ((xs - bx) / 9) ** 2)
    for hy in (by + 3, by + 15):
        fill(m & (ys >= hy) & (ys <= hy + 1), "pewter", -0.15)
# A table with a stool.
fill(box(214, 116, 250, 118), "wood", 0.15)
shade(box(214, 116, 250, 116), 0.15)
fill(box(220, 119, 222, 136), "dark", 0.0)
fill(box(242, 119, 244, 136), "dark", 0.0)
mug(228, 115)
mug(236, 115)
# Another table at the far right, with a candle.
fill(box(338, 116, 374, 118), "wood", 0.15)
shade(box(338, 116, 374, 116), 0.15)
fill(box(344, 119, 346, 136), "dark", 0.0)
fill(box(366, 119, 368, 136), "dark", 0.0)
mug(350, 115)
prect(360, 110, 361, 115, (226, 214, 180))
paint(360, 109, (255, 210, 110))

# Barrels at the far left, behind the counter's end.
fill(box(0, 96, 12, WALL_Y), "wood", -0.1)
shade(box(0, 99, 12, 100), -0.25)
shade(box(0, 120, 12, 121), -0.25)

# ------------------------------------------------------------------ floor and rug
fill(box(0, WALL_Y, W - 1, H - 1), "floor", 0.0)
rows_ = [WALL_Y]
hgt = 3
while rows_[-1] < H:
    rows_.append(rows_[-1] + hgt)
    hgt += 1
for i, (top, bot) in enumerate(zip(rows_, rows_[1:])):
    bot = min(bot - 1, H - 1)
    shade(box(0, top, W - 1, bot), rng.uniform(-0.06, 0.06) - 0.12 * (1 - i / len(rows_)))
    shade(box(0, bot, W - 1, bot), -0.32)
    shade(box(0, top, W - 1, top), 0.06)
    step = 40 + i * 9
    x = int(rng.integers(0, step))
    while x < W:
        shade(box(x, top, x, bot - 1), -0.3)
        x += step + int(rng.integers(-8, 9))
shade(box(0, WALL_Y, W - 1, WALL_Y + 1), -0.3)  # where the wall meets the floor
shade(box(CX0, WALL_Y + 2, CX1, WALL_Y + 4), -0.2)  # shadow of the counter

# Rug in perspective (wider at the front), a border band and a diamond row.
RUG_Y0, RUG_Y1 = 134, 158


def rug_edges(y):
    k = (y - RUG_Y0) / (RUG_Y1 - RUG_Y0)
    return 86 - 8 * k, 176 + 8 * k


rug = np.zeros((H, W), bool)
for y in range(RUG_Y0, RUG_Y1 + 1):
    l, r = rug_edges(y)
    rug[y, int(round(l)):int(round(r)) + 1] = True
fill(rug, "rug", 0.0)
inner = np.zeros((H, W), bool)
for y in range(RUG_Y0 + 2, RUG_Y1 - 1):
    l, r = rug_edges(y)
    inner[y, int(round(l)) + 4:int(round(r)) - 3] = True
border = rug & ~inner
fill(border, "gold", -0.12)
shade(box(0, RUG_Y0, W, RUG_Y0), 0.1)
for y in range(RUG_Y0 + 4, RUG_Y1 - 3):
    l, r = rug_edges(y)
    cx_ = (l + r) / 2
    for x in range(int(l) + 6, int(r) - 5):
        if abs(((x - cx_) % 16) - 8) + abs(y - (RUG_Y0 + RUG_Y1) / 2) * 1.6 < 5:
            mat[y, x], base[y, x] = MATS.index("gold"), -0.05
        elif abs(((x - cx_) % 16) - 8) + abs(y - (RUG_Y0 + RUG_Y1) / 2) * 1.6 < 6.5:
            base[y, x] = -0.25
for x in range(int(rug_edges(RUG_Y1)[0]), int(rug_edges(RUG_Y1)[1]) + 1, 2):  # fringe
    fill(box(x, RUG_Y1 + 1, x, RUG_Y1 + 2), "gold", 0.05)

# Stools in front of the counter.
for sx in (36, 78):
    fill(box(sx - 7, 120, sx + 7, 122), "dark", 0.18)
    shade(box(sx - 7, 120, sx + 7, 120), 0.15)
    for lx in (sx - 6, sx + 5):
        fill(box(lx, 123, lx + 1, 140), "dark", 0.0)
    fill(box(sx - 5, 132, sx + 5, 132), "dark", -0.05)
    shade(box(sx - 9, 141, sx + 9, 142), -0.3)

# ------------------------------------------------------------------ lanterns (fixed colours)
for lx, ly in LANTERNS:
    fixed[BEAM_Y + 6:ly - 5, lx] = (*RAMPS["pewter"][2], 255)
    g = RAMPS["gold"]
    prect(lx - 2, ly - 5, lx + 2, ly - 4, g[3])
    prect(lx - 3, ly - 3, lx + 3, ly + 4, g[2])
    prect(lx - 2, ly - 3, lx + 2, ly + 3, (255, 214, 120))
    prect(lx - 1, ly - 1, lx + 1, ly + 1, (255, 246, 200))
    prect(lx, ly - 3, lx, ly + 3, g[1])
    prect(lx - 3, ly + 5, lx + 3, ly + 5, g[3])
    paint(lx, ly + 6, g[2])


# ------------------------------------------------------------------ light and colour
def light_at():
    lit = np.full((H, W), 0.12)
    d = np.hypot(xs - FIRE[0], (ys - FIRE[1]) * 1.25)
    lit += 0.95 * np.exp(-d / 46)
    for lx, ly in LANTERNS:
        lit += 0.55 * np.exp(-np.hypot(xs - lx, ys - ly) / 30)
    lit += 0.35 * np.exp(-np.hypot(xs - CANDLE[0], ys - CANDLE[1]) / 18)
    lit -= 0.15 * (ys < BEAM_Y)  # the ceiling stays dark
    return lit


def render():
    lit = light_at()
    level = np.clip(base + lit, 0, 1)
    out = np.zeros((H, W, 4), np.uint8)
    out[..., 3] = 255
    for i, name in enumerate(MATS):
        ramp = np.array(RAMPS[name])
        n = len(ramp)
        idx = np.floor(level * (n - 1) + 0.5 + (BAYER[ys % 4, xs % 4] - 0.5) * 0.3).astype(int)
        idx = np.clip(idx, 0, n - 1)
        m = mat == i
        out[m, :3] = ramp[idx[m]]
    m = fixed[..., 3] > 0
    out[m] = fixed[m]
    return out


def main():
    img = render()[:, CROP:]
    Image.fromarray(img, "RGBA").save(OUT)
    print("saved", OUT)
    if "--preview" in sys.argv:
        Image.fromarray(img, "RGBA").resize((img.shape[1] * 4, H * 4), Image.NEAREST).save(PREVIEW)
        print("preview", PREVIEW)


if __name__ == "__main__":
    main()

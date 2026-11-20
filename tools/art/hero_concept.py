"""Concept of the detailed hero (woman and man, base body in plain underwear), drawn by code for
review BEFORE it replaces the game parts. Writes preview images only.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\hero_concept.py <out dir>

What makes it more detailed than hero.py:
  - a contrapposto idle pose (weight on one leg, hips and shoulders tilted, the woman's far hand
    on her hip);
  - hair built from separate tapered locks, each with its own dark line, shadow side and shine;
  - anatomy marks: deltoids, biceps, chest, abs, hip bones, knees, calves, fingers, toes;
  - a face placed pixel by pixel.
Same marker colours as hero.py, so the result can become game parts once approved.
"""
import math
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(__file__))
from hero import (CLOTH, EMPTY, HAIR, H, IRIS, LINE, SKIN, W, WHITE, Canvas, chain, edge, ellipse,  # noqa: E402
                  poly, px, py, shade, shift, xs, ys)

# ------------------------------------------------------------------ hair locks
def lock(root, ctrl, tip, w0, w1):
    """A tapered lock of hair along a quadratic curve. Returns (mask, t, side): t runs 0 at the
    root to 1 at the tip, side is the signed distance from the centre line (+ = right of it
    when walking from root to tip)."""
    best_d = np.full((H, W), 1e9)
    t_at = np.zeros((H, W))
    side = np.zeros((H, W))
    for t in np.linspace(0, 1, 40):
        bx = (1 - t) ** 2 * root[0] + 2 * (1 - t) * t * ctrl[0] + t * t * tip[0]
        by = (1 - t) ** 2 * root[1] + 2 * (1 - t) * t * ctrl[1] + t * t * tip[1]
        tx = 2 * (1 - t) * (ctrl[0] - root[0]) + 2 * t * (tip[0] - ctrl[0])
        ty = 2 * (1 - t) * (ctrl[1] - root[1]) + 2 * t * (tip[1] - ctrl[1])
        n = math.hypot(tx, ty) or 1
        r = w0 + (w1 - w0) * t
        d = np.hypot(px - bx, py - by) / max(r, 0.01)
        closer = d < best_d
        best_d[closer] = d[closer]
        t_at[closer] = t
        # cross product of the tangent with the vector to the pixel
        side[closer] = (((px - bx) * ty - (py - by) * tx) / n / max(r, 0.01))[closer]
    return best_d <= 1.0, t_at, side


def paint_locks(c, locks, base=1, line=True):
    """Paints locks in order (back to front). Light comes from the top left, so the side of a
    lock facing right/down is in shadow; a short shine sits near the root on the lit side."""
    for spec in locks:
        root, ctrl, tip, w0, w1 = spec[:5]
        extra = spec[5] if len(spec) > 5 else 0
        m, t, side = lock(root, ctrl, tip, w0, w1)
        m &= ~c.keep_out if hasattr(c, "keep_out") else m
        # Which side is lit depends on the lock's direction: compare with the light vector.
        dx, dy = tip[0] - root[0], tip[1] - root[1]
        lit_sign = 1 if (dy * -1 - dx * -1) < 0 else -1  # side sign that faces the top left
        lv = np.full((H, W), base + extra, np.int8)
        lv[(side * -lit_sign) > 0.25] = min(3, base + extra + 1)
        lv[(t > 0.78)] = np.maximum(lv[(t > 0.78)], min(3, base + extra + 1))
        shine = (t > 0.12) & (t < 0.38) & ((side * lit_sign) > 0.05) & ((side * lit_sign) < 0.75)
        if extra == 0:
            lv[shine] = 0
        c.paint(m, HAIR, lv, line=line)


# ------------------------------------------------------------------ bodies
WOMAN = dict(
    head=(25.0, 13.8, 5.6, 6.0),
    jaw=[(19.6, 14), (30.8, 14), (31.0, 17), (29.6, 19.8), (27.4, 21.2), (25.6, 21.0), (22.8, 19.4), (20.2, 17)],
    torso=[(18.6, 24.8), (23.5, 23.4), (28, 23.2), (31.8, 23.8), (32.4, 25.8), (31.4, 30.5), (30.0, 34.5),
           (31.8, 39.0), (31.6, 42.0), (26.0, 44.0), (20.4, 42.0), (19.0, 38.2), (20.4, 34.5), (19.2, 30.8),
           (17.8, 26.8)],
    near_arm=([(19.6, 26.4), (17.6, 33.6), (17.4, 40.4)], (2.3, 1.8, 1.4)),
    near_hand=(17.6, 42.6),
    far_arm=([(31.2, 25.8), (35.4, 31.4), (32.4, 37.2)], (2.1, 1.7, 1.4)),
    near_leg=([(23.4, 40.0), (22.8, 52.0), (22.6, 56.0), (22.8, 64.8)], (4.0, 2.4, 2.5, 1.4)),
    far_leg=([(28.8, 40.6), (31.4, 51.4), (31.8, 55.2), (32.8, 63.6)], (3.6, 2.2, 2.3, 1.3)),
)
MAN = dict(
    head=(25.0, 13.6, 5.8, 6.2),
    jaw=[(19.4, 14), (31.0, 14), (31.4, 17.4), (30.0, 20.4), (27.8, 21.8), (25.4, 21.6), (22.4, 19.8), (19.9, 17)],
    torso=[(16.6, 24.4), (23.0, 22.8), (28.0, 22.8), (33.4, 23.6), (34.6, 26.0), (33.0, 31.0), (31.4, 35.4),
           (31.4, 39.0), (30.8, 42.0), (26.0, 43.6), (21.0, 42.0), (19.8, 39.0), (19.8, 35.4), (17.8, 31.0),
           (15.8, 26.4)],
    near_arm=([(17.8, 26.2), (15.8, 33.6), (16.2, 40.6)], (3.1, 2.4, 1.9)),
    near_hand=(16.4, 43.0),
    far_arm=([(32.8, 25.8), (34.8, 33.0), (35.0, 39.6)], (2.8, 2.1, 1.7)),
    far_hand=(35.2, 42.0),
    near_leg=([(23.0, 40.4), (20.8, 52.0), (20.4, 56.0), (20.0, 64.8)], (4.0, 2.8, 2.8, 1.7)),
    far_leg=([(29.0, 40.0), (30.4, 51.6), (30.6, 55.6), (31.0, 63.8)], (3.7, 2.6, 2.6, 1.6)),
)


def foot(ax, ay, big=False):
    s = 1.15 if big else 1.0
    return poly([(ax - 1.6 * s, ay - 1), (ax + 1.2 * s, ay - 1), (ax + 3.4 * s, ay + 2.4), (ax + 3.0 * s, ay + 3.9),
                 (ax - 1.4 * s, ay + 3.9), (ax - 2.0 * s, ay + 2.0)])


def draw_figure(b, man):
    c = Canvas()
    # ---- far leg (behind) ----
    pts, radii = b["far_leg"]
    leg = chain(pts, radii)
    c.paint(leg, SKIN, shade(leg, split=0.42, deep=0.85))
    ax, ay = pts[-1]
    f = foot(ax, ay, man)
    c.paint(f, SKIN, np.where(edge(f, 0, 1, 1), 3, 2))
    # knee of the bent far leg
    kx, ky = pts[1]
    c.set(round(kx - 0.5), round(ky - 1), SKIN, 1)
    c.set(round(kx + 0.5), round(ky), SKIN, 3)

    # ---- far arm (behind the torso) ----
    pts, radii = b["far_arm"]
    arm = chain(pts, radii)
    c.paint(arm, SKIN, shade(arm, split=0.38, deep=0.88))
    if man:
        hx, hy = b["far_hand"]
        hand = ellipse(hx, hy, 1.9, 2.3)
        c.paint(hand, SKIN, np.where(edge(hand, 1, 0, 1) | edge(hand, 0, 1, 1), 3, 2))

    # ---- near leg ----
    pts, radii = b["near_leg"]
    leg = chain(pts, radii)
    lv = shade(leg, split=0.6, hl=0.22, deep=0.9)
    c.paint(leg, SKIN, lv, line=True)
    kx, ky = pts[1]
    # kneecap: a lit dome with a shadow under it
    for dx in (-1, 0, 1):
        c.set(round(kx) + dx, round(ky) + 1, SKIN, 2)
    c.set(round(kx) - 1, round(ky) - 1, SKIN, 0)
    c.set(round(kx), round(ky) - 1, SKIN, 0)
    # calf bulge on the shadow side, shin light
    cx_, cy_ = pts[2]
    for yy in range(round(cy_) - 2, round(cy_) + 4):
        row = np.nonzero(leg[yy])[0]
        if len(row):
            c.set(int(row.max()) - 1, yy, SKIN, 3)
    ax, ay = pts[-1]
    f = foot(ax, ay, man)
    c.paint(f, SKIN, shade(f, split=0.66, deep=0.9))
    fy = int(np.nonzero(f.any(axis=1))[0].max())
    cols = np.nonzero(f[fy])[0]
    for x in cols[2::2]:  # toes
        c.fixed(int(x), fy, LINE) if x == cols[-1] else c.set(int(x), fy, SKIN, 3)
    c.set(int(round(ax)), int(round(ay)) + 1, SKIN, 2)  # ankle bone

    # ---- torso and neck ----
    torso = poly(b["torso"])
    tl = shade(torso, split=0.66, hl=0.14, hl_rows=33, deep=0.94)
    c.paint(torso, SKIN, tl, line=True)
    neck = poly([(22.6, 18), (27.6, 18), (28.0, 24.6), (22.2, 24.6)])
    c.paint(neck, SKIN, np.where(xs <= 23, 1, 2))
    for x in range(23, 28):  # shadow under the jaw
        c.set(x, 22, SKIN, 3)
    c.set(27, 23, SKIN, 3)

    def dots(points, level):
        for x, y in points:
            c.set(x, y, SKIN, level)

    # collarbones and the pit of the neck
    dots([(20, 25), (21, 25), (22, 26), (23, 26), (28, 26), (29, 25), (30, 25)], 2)
    dots([(20, 24), (21, 24), (29, 24)], 0)
    c.set(25, 26, SKIN, 3)
    if man:
        # chest: two plates with a lit top edge and a shadow line under them
        dots([(20, 27), (21, 27), (22, 27), (23, 27), (27, 27), (28, 27)], 0)
        dots([(20, 31), (21, 32), (22, 32), (23, 32), (24, 31), (27, 31), (28, 32), (29, 32), (30, 31)], 3)
        dots([(25, 28), (25, 29), (25, 30)], 2)
        # abs: a centre line and three rows
        for y in range(33, 41):
            c.set(26, y, SKIN, 2)
        for y in (34, 37, 40):
            dots([(24, y), (25, y), (27, y), (28, y)], 2)
        dots([(24, 33), (24, 36), (24, 39), (27, 33), (27, 36), (27, 39)], 0)
        # obliques and the V of the hips
        dots([(21, 35), (21, 36), (22, 38), (22, 39), (23, 40), (24, 41), (30, 36), (30, 38), (29, 40), (28, 41)], 2)
        dots([(31, 33), (31, 34)], 3)
    else:
        # chest under the top, waist, navel, hip bones
        dots([(21, 35), (21, 36), (30, 35)], 2)
        dots([(26, 37), (26, 38)], 2)
        dots([(26, 39)], 3)
        dots([(22, 39), (23, 40), (29, 40), (30, 39)], 2)
        dots([(22, 35), (22, 36), (23, 37)], 0)

    # ---- near arm (in front) ----
    pts, radii = b["near_arm"]
    arm = chain(pts, radii)
    lv = shade(arm, split=0.58, hl=0.3, hl_rows=36, deep=0.92)
    c.paint(arm, SKIN, lv, line=True)
    (sx, sy), (ex, ey), (wx, wy) = pts
    # deltoid line, biceps shadow, elbow, forearm
    if man:
        dots([(round(sx) + 1, round(sy) + 3), (round(sx) + 2, round(sy) + 4)], 3)
        dots([(round(sx) - 1, round(sy) - 1), (round(sx) - 2, round(sy))], 0)
        dots([(round(ex) + 1, round(ey) - 3), (round(ex) + 1, round(ey) - 2)], 2)
    c.set(round(ex) + 1, round(ey), SKIN, 3)
    c.set(round(ex) - 1, round(ey) + 1, SKIN, 0)
    hx, hy = b["near_hand"]
    hand = ellipse(hx, hy, 2.0 if man else 1.7, 2.6 if man else 2.3)
    c.paint(hand, SKIN, shade(hand, split=0.55, deep=0.9))
    # fingers: dark gaps across the bottom of the hand, the thumb on the front
    hb = int(np.nonzero(hand.any(axis=1))[0].max())
    cols = np.nonzero(hand[hb - 1])[0]
    for x in cols[1::2]:
        c.set(int(x), hb - 1, SKIN, 3)
    c.set(int(cols.max()), hb - 3, SKIN, 3)
    c.set(int(cols.max()) - 1, hb - 3, SKIN, 0)

    # ---- head ----
    cx, cy, rx, ry = b["head"]
    head = ellipse(cx, cy, rx, ry) | poly(b["jaw"])
    c.paint(head, SKIN, shade(head, split=0.8, deep=0.96))
    jaw_edge = edge(poly(b["jaw"]), 0, 1, 1) & head
    c.darken(jaw_edge, 1)
    # the far cheek in shadow under the cheekbone
    dots([(30, 17), (30, 18), (29, 19)], 2)
    ear = ellipse(20.4, 16.4, 1.4, 2.1)
    c.paint(ear, SKIN, 2, line=True)
    dots([(20, 16), (20, 17)], 3)
    dots([(19, 15)], 1)
    draw_face(c, man)
    return c


def draw_face(c, man):
    K = lambda x, y: c.fixed(x, y, LINE)
    Wt = lambda x, y: c.fixed(x, y, WHITE)
    I = lambda x, y, l: c.set(x, y, IRIS, l)
    S = lambda x, y, l: c.set(x, y, SKIN, l)
    if man:
        # near eye: heavy upper lid, narrow
        for x in (20, 21, 22, 23, 24):
            K(x, 15)
        Wt(21, 16); I(22, 16, 2); I(23, 16, 3); K(24, 16)
        I(22, 17, 1); I(23, 17, 2)
        S(21, 17, 2); S(24, 17, 2)
        # far eye
        K(28, 15); K(29, 15); K(30, 15)
        I(28, 16, 3); Wt(29, 16)
        I(28, 17, 1)
        # brows: thick, angled
        for x, y in [(20, 13), (21, 13), (22, 13), (23, 12), (24, 12), (28, 12), (29, 12), (30, 13)]:
            c.set(x, y, HAIR, 3)
        # nose bridge and tip, mouth, chin
        S(29, 17, 2); S(30, 18, 3); S(29, 19, 2)
        S(26, 20, 3); S(27, 20, 3); S(28, 20, 2)
        S(27, 21, 2)
    else:
        # near eye: big lashes, flick at the outer corner
        K(20, 14); K(21, 14); K(22, 14); K(23, 14); K(24, 14)
        K(19, 15)
        Wt(21, 15); I(22, 15, 3); I(23, 15, 3); K(24, 15)
        Wt(21, 16); I(22, 16, 2); Wt(23, 16); I(24, 16, 2)
        I(22, 17, 1); I(23, 17, 0)
        S(21, 17, 2); S(24, 17, 2)
        # far eye
        K(28, 14); K(29, 14); K(30, 14); K(31, 15)
        I(28, 15, 3); I(29, 15, 3); Wt(30, 15)
        I(28, 16, 2); I(29, 16, 1)
        I(28, 17, 0)
        # brows: thin
        for x, y in [(20, 12), (21, 12), (22, 12), (23, 12), (28, 12), (29, 12)]:
            c.set(x, y, HAIR, 2)
        # small nose, lips, blush
        S(30, 18, 2); S(29, 18, 3)
        S(27, 20, 3); S(28, 20, 2)
        S(27, 21, 0)
        S(21, 18, 0); S(22, 18, 0)


def draw_underwear(b, man):
    c = Canvas()
    torso = poly(b["torso"])
    near = chain(*b["near_leg"])
    far = chain(*b["far_leg"])
    if man:
        shorts = torso & (ys >= 37)
        for leg, hem in ((far, 47), (near, 49)):
            thigh = leg & (ys <= hem) & (ys >= 38)
            shorts |= thigh | (shift(thigh, -1, 0) & (ys >= 42))
        lv = shade(shorts, split=0.6, hl=0.16, hl_rows=46, deep=0.92)
        c.paint(shorts, CLOTH, lv)
        # waistband with its own light and shadow, the fly, folds at the crotch and hems
        top = edge(shorts, 0, -1, 2)
        lv2 = np.where(edge(shorts, 0, -1, 1), 0, 2)
        for y, x in zip(*np.nonzero(top)):
            c.set(x, y, CLOTH, int(lv2[y, x]))
        for y in range(40, 45):
            c.set(26, y, CLOTH, 3)
        for x, y in [(25, 45), (24, 46), (27, 45), (28, 46), (22, 44), (21, 45), (30, 43)]:
            c.set(x, y, CLOTH, 3)
        for y, x in zip(*np.nonzero(edge(shorts, 0, 1, 1))):
            c.set(x, y, CLOTH, 3)
    else:
        hips = torso & (ys >= 38)
        cut = poly([(18.5, 38), (32.5, 38), (30.4, 43.4), (26.0, 45.6), (21.6, 44.4)])
        briefs = hips | ((near | far) & cut & (ys >= 38))
        lv = shade(briefs, split=0.62, hl=0.16, deep=0.92)
        c.paint(briefs, CLOTH, lv)
        for y, x in zip(*np.nonzero(edge(briefs, 0, -1, 1))):
            c.set(x, y, CLOTH, 2)
        for y, x in zip(*np.nonzero(edge(briefs, 0, 1, 1))):
            c.set(x, y, CLOTH, 3)
        # sports top: the band, straps, a centre seam and the shading under the chest
        band = torso & (ys >= 27) & (ys <= 32)
        cups = (ellipse(23.0, 29.4, 3.6, 2.9) | ellipse(29.0, 29.4, 2.8, 2.8)) & (ys >= 26)
        straps = torso & (ys >= 23) & (ys < 27) & (((xs >= 21) & (xs <= 22)) | ((xs >= 28) & (xs <= 29)))
        top = band | (cups & torso) | straps
        lv = shade(top, split=0.64, hl=0.2, hl_rows=30, deep=0.94)
        c.paint(top, CLOTH, lv)
        for y, x in zip(*np.nonzero(edge(top & (ys >= 30), 0, 1, 1))):
            c.set(x, y, CLOTH, 3)
        for y in range(28, 32):
            c.set(26, y, CLOTH, 3)
        for x, y in [(21, 28), (22, 28), (27, 28)]:
            c.set(x, y, CLOTH, 0)
    return c


def draw_hair_woman(c_under, c_over):
    # Behind the body: the long fall of hair behind the back and the near shoulder.
    back_locks = [
        ((22, 8), (15, 16), (14.6, 36), 3.0, 1.4, 1),
        ((24, 8), (18, 20), (18.0, 42), 3.4, 1.2, 1),
        ((26, 9), (22, 24), (21.6, 44), 3.0, 1.0, 1),
        ((28, 9), (29, 22), (27.6, 40), 2.6, 1.0, 1),
    ]
    paint_locks(c_under, back_locks, base=1)
    # The head: a crown, then locks over it from the back to the front.
    crown = ellipse(24.6, 12.6, 7.0, 6.8) & (ys <= 14)
    c_over.paint(crown, HAIR, 2)
    over = [
        ((22, 6), (16, 9), (16.4, 20), 3.0, 1.6),       # over the back of the head
        ((22, 6), (17, 9), (17.4, 28), 2.6, 1.0),       # near side, falling over the shoulder
        ((25, 5), (21, 8), (20.4, 13.4), 2.6, 0.8),       # fringe
        ((26, 5), (25, 9), (23.6, 13.4), 2.4, 0.7),
        ((27, 5), (28, 9), (27.0, 13.2), 2.4, 0.7),
        ((28, 6), (31, 9), (31.0, 14.0), 2.4, 0.8),
        ((29, 7), (33.4, 11), (33.0, 27), 2.2, 1.0),      # far side lock in front of the shoulder
        ((24, 5), (27, 4), (31.0, 8.0), 2.2, 1.0),      # top, sweeping right
    ]
    paint_locks(c_over, over, base=1)


def draw_hair_man(c_over):
    crown = ellipse(24.8, 12.4, 7.2, 6.8) & (ys <= 14)
    c_over.paint(crown, HAIR, 2)
    spikes = [
        ((22, 9), (17, 9), (12.6, 8.0), 3.0, 0.5),      # back, sticking out to the left
        ((22, 8), (17, 5), (14.4, 2.6), 3.0, 0.5),
        ((24, 8), (21, 3), (19.6, 0.4), 3.0, 0.5),
        ((26, 8), (26, 3), (25.6, 0.0), 2.8, 0.5),
        ((27, 8), (30, 4), (32.0, 2.0), 2.6, 0.5),
        ((28, 9), (33, 7), (35.6, 7.0), 2.4, 0.5),
        ((21, 11), (18, 14), (18.0, 19.0), 2.4, 0.6),   # nape, over the ear
        ((24, 9), (22, 12), (21.4, 14.0), 2.2, 0.5),    # fringe
        ((26, 9), (25.6, 12), (24.6, 14.2), 2.2, 0.5),
        ((28, 9), (29, 12), (28.4, 14.0), 2.2, 0.5),
        ((29, 9), (32.4, 11), (32.0, 16.0), 2.0, 0.5),
    ]
    paint_locks(c_over, spikes, base=1)


# ------------------------------------------------------------------ preview
PALETTES = {
    "woman": dict(skin=["#ffe9d6", "#f7d0b0", "#dc9f80", "#a8644f"], hair=["#ffd0a0", "#e8783c", "#b44a22", "#6e2414"],
                  cloth=["#ffffff", "#dfe6f0", "#a8b4c8", "#6c7890"], iris=["#b8f0d0", "#3cb878", "#1e7a4c", "#0c3e26"]),
    "man": dict(skin=["#f6d2ae", "#e2b088", "#b97b58", "#80492f"], hair=["#8a9ab8", "#3e4a66", "#262e44", "#141826"],
                cloth=["#9aa0a8", "#6c727c", "#4a4f58", "#2c3038"], iris=["#ffd890", "#d89a2a", "#94601a", "#4e300c"]),
}
OUTLINE = np.array((18, 12, 20))


def recolour(a, pal):
    from hero import LEVELS
    out = a.copy()
    r, g, b = a[..., 0].astype(int), a[..., 1].astype(int), a[..., 2].astype(int)
    hexrgb = lambda s: tuple(int(s[i:i + 2], 16) for i in (1, 3, 5))
    for lv, v in enumerate(LEVELS):
        for mask, key in (((r == v) & (g == 0) & (b == v), "skin"), ((r == 0) & (g == v) & (b == v), "hair"),
                          ((r == v) & (g == v) & (b == 0), "cloth"), ((r == 0) & (g == 0) & (b == v), "iris")):
            out[mask & (a[..., 3] > 0), :3] = hexrgb(pal[key][lv])
    return out


def outline(a):
    op = a[..., 3] > 0
    out = a.copy()
    for y in range(a.shape[0]):
        for x in range(a.shape[1]):
            if op[y, x]:
                continue
            nb = [a[y + dy, x + dx][:3] for dx, dy in ((0, 1), (1, 0), (-1, 0), (0, -1))
                  if 0 <= y + dy < a.shape[0] and 0 <= x + dx < a.shape[1] and op[y + dy, x + dx]]
            if nb:
                out[y, x] = (*(np.mean(nb, axis=0) * 0.15 + OUTLINE * 0.85).astype(np.uint8), 255)
    return out


def stack(layers):
    img = np.zeros((H, W, 4), np.uint8)
    for c in layers:
        m = c.rgba[..., 3] > 0
        img[m] = c.rgba[m]
    return img


def build():
    out = {}
    under, over = Canvas(), Canvas()
    draw_hair_woman(under, over)
    out["woman"] = stack([under, draw_figure(WOMAN, False), draw_underwear(WOMAN, False), over])
    over = Canvas()
    draw_hair_man(over)
    out["man"] = stack([draw_figure(MAN, True), draw_underwear(MAN, True), over])
    return out


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    d = sys.argv[1]
    os.makedirs(d, exist_ok=True)
    figs = build()
    for name, img in figs.items():
        col = outline(recolour(img, PALETTES[name]))
        Image.fromarray(col).save(os.path.join(d, f"mine_{name}.png"))
        bg = np.zeros_like(col)
        bg[...] = (176, 152, 124, 255)
        m = col[..., 3] > 0
        bg[m] = col[m]
        Image.fromarray(bg).resize((W * 8, H * 8), Image.NEAREST).save(os.path.join(d, f"mine_{name}_x8.png"))
    print("written to", d)


if __name__ == "__main__":
    main()

"""The hero at the 64 px scale, drawn by code from shapes, written as marker-colour part strips to
data/sprites/characters/parts/*.png.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\hero.py [--preview out_dir]

Careful: writing deletes every part, and the male in the game now comes from PixelLab
(tools/art/pixellab_hero.py ... --install). Run that one again after this.

Style: three-quarter view, about five heads tall, black outline plus dark inner lines where one
part overlaps another, hard cel shading (light from the top left, a wide shadow side), small eyes.
Views: "front" faces down-right, "back" faces up-right; the game mirrors both for the left.

Every part (body, underwear, hair) is drawn once per POSE, not cut and shifted: the walk cycle
re-draws the limbs where they are in that frame, so lines and shading stay right. A part file is a
strip of FRAMES frames, W x H each:

  frame 0, 1   idle (1 = breathing in: shoulders and head one pixel lower)
  frame 2..9   walk cycle

Marker colours (the game recolours them with data/sprites/characters/appearance.lua):
  skin (v,0,v)  hair (0,v,v)  cloth (v,v,0)  iris (0,0,v)   v = 255, 204, 153, 102 for the
  shades 0..3 (0 highlight, 1 base, 2 shadow, 3 deep shadow). Other colours stay as they are
  (eye white, line colour). The game adds the outline around the finished character.
Hair has an extra "under" layer drawn behind the body (long hair behind the back).
"""
import math
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image, ImageDraw

W, H = 48, 72
FOOT_X, FOOT_Y = 25, 69
FRAMES = 10
OUT = os.path.join(os.path.dirname(__file__), "..", "..", "data", "sprites", "characters", "parts")

LEVELS = (255, 204, 153, 102)
SKIN, HAIR, CLOTH, IRIS = 1, 2, 3, 4
LINE = (24, 18, 26)
WHITE = (250, 247, 242)

ys, xs = np.mgrid[0:H, 0:W]
px, py = xs + 0.5, ys + 0.5  # pixel centres
EMPTY = np.zeros((H, W), bool)


def marker(mat, level):
    v = LEVELS[level]
    return {SKIN: (v, 0, v), HAIR: (0, v, v), CLOTH: (v, v, 0), IRIS: (0, 0, v)}[mat]


# ------------------------------------------------------------------ shapes (boolean masks)
def ellipse(cx, cy, rx, ry):
    return ((px - cx) / rx) ** 2 + ((py - cy) / ry) ** 2 <= 1


def poly(points):
    img = Image.new("L", (W, H))
    ImageDraw.Draw(img).polygon([(x, y) for x, y in points], fill=1)
    return np.array(img, bool)


def rect(x0, y0, x1, y1):
    """Inclusive pixel columns/rows."""
    return (xs >= x0) & (xs <= x1) & (ys >= y0) & (ys <= y1)


def capsule(x0, y0, x1, y1, r0, r1):
    """A tapered limb from (x0, y0) radius r0 to (x1, y1) radius r1."""
    dx, dy = x1 - x0, y1 - y0
    t = np.clip(((px - x0) * dx + (py - y0) * dy) / max(1e-6, dx * dx + dy * dy), 0, 1)
    d = np.hypot(px - (x0 + t * dx), py - (y0 + t * dy))
    return d <= r0 + (r1 - r0) * t


def chain(points, radii):
    m = EMPTY.copy()
    for (a, b), (r0, r1) in zip(zip(points, points[1:]), zip(radii, radii[1:])):
        m |= capsule(*a, *b, r0, r1)
    return m


def shift(m, dx, dy):
    out = np.zeros_like(m)
    sy0, sy1 = max(0, -dy), min(H, H - dy)
    sx0, sx1 = max(0, -dx), min(W, W - dx)
    out[sy0 + dy:sy1 + dy, sx0 + dx:sx1 + dx] = m[sy0:sy1, sx0:sx1]
    return out


def edge(m, dx, dy, width=1):
    """Pixels of m within `width` of its border in direction (dx, dy)."""
    out = np.zeros_like(m)
    for k in range(1, width + 1):
        out |= m & ~shift(m, -dx * k, -dy * k)
    return out


def shade(m, split=0.6, hl=0.0, hl_rows=None, deep=None):
    """Hard cel shading across each row of the shape: the part right of `split` (0..1 across the
    row) is in shadow, left of `hl` is highlighted (only on rows < hl_rows when given), right of
    `deep` is deep shadow."""
    lv = np.full((H, W), 1, np.int8)
    for y in np.nonzero(m.any(axis=1))[0]:
        cols = np.nonzero(m[y])[0]
        x0, x1 = cols.min(), cols.max()
        u = (cols - x0 + 0.5) / (x1 - x0 + 1)
        row = np.ones(len(cols), np.int8)
        row[u > split] = 2
        if deep is not None:
            row[u > deep] = 3
        if hl > 0 and (hl_rows is None or y < hl_rows):
            row[u < hl] = 0
        lv[y, cols] = row
    return lv


# ------------------------------------------------------------------ canvas
class Canvas:
    def __init__(self, mirrored=False):
        self.rgba = np.zeros((H, W, 4), np.uint8)
        self.mat = np.zeros((H, W), np.int8)   # marker material per pixel (0 = other / empty)
        self.lvl = np.zeros((H, W), np.int8)
        self.mirrored = mirrored                # the back view: the front build mirrored

    def m(self, mask):
        return mask[:, ::-1] if self.mirrored else mask

    def x(self, x):
        return W - 1 - x if self.mirrored else x

    @property
    def opaque(self):
        return self.rgba[..., 3] > 0

    def paint(self, mask, mat, lv, line=False):
        """Paints a shape. With line, a dark line is drawn where its edge crosses parts painted
        before (an arm in front of the torso)."""
        if line:
            ring = (shift(mask, 0, 1) | shift(mask, 1, 0) | shift(mask, -1, 0) | shift(mask, 0, -1)) & ~mask & self.opaque
            for y, x in zip(*np.nonzero(ring)):
                self.fixed(x, y, LINE)
        lv = np.broadcast_to(np.asarray(lv, np.int8), (H, W))
        for y, x in zip(*np.nonzero(mask)):
            self.set(x, y, mat, int(lv[y, x]))

    def set(self, x, y, mat, level):
        if not (0 <= x < W and 0 <= y < H):
            return
        self.mat[y, x], self.lvl[y, x] = mat, level
        self.rgba[y, x] = (*marker(mat, level), 255)

    def fixed(self, x, y, rgb):
        if 0 <= x < W and 0 <= y < H:
            self.mat[y, x] = 0
            self.lvl[y, x] = 0
            self.rgba[y, x] = (*rgb, 255)

    def darken(self, mask, by=1, mat=None):
        for y, x in zip(*np.nonzero(mask & (self.mat > 0))):
            if mat is None or self.mat[y, x] == mat:
                self.set(x, y, self.mat[y, x], min(3, self.lvl[y, x] + by))


# ------------------------------------------------------------------ the build (front view, facing down-right)
# Image left is the near side (the back of the head, the near arm and leg); the face, the far arm
# and the far leg are on the right.
BODY = {
    "male": dict(
        head=(25.0, 14.0, 5.8, 6.2),
        jaw=[(19.4, 14), (31, 14), (31.2, 17), (29.8, 20.2), (27.6, 21.6), (25.6, 21.4), (22.6, 19.6), (20, 17)],
        torso=[(17, 23.5), (23, 22.5), (28, 22.5), (33, 23.8), (34, 26), (32.6, 31), (31.2, 35), (31.6, 39),
               (30.8, 42), (26, 43.5), (21, 42), (19.6, 39), (19.8, 35), (17.8, 31), (16, 26)],
        near_arm=([(18, 25.5), (16.6, 33), (17, 40)], (2.9, 2.3, 1.8), (17.2, 42.2, 1.9, 2.4)),
        far_arm=([(32.2, 25.5), (33.8, 32.8), (34.2, 39.5)], (2.6, 2.1, 1.7), (34.4, 41.7, 1.7, 2.2)),
        near_leg=([(23, 40), (21.2, 52), (20.8, 56), (20.4, 64.8)], (3.8, 2.6, 2.6, 1.6)),
        far_leg=([(29, 40), (30.8, 51.4), (31.2, 55.4), (31.8, 63.8)], (3.5, 2.4, 2.4, 1.5)),
    ),
    "female": dict(
        head=(25.0, 14.2, 5.6, 6.0),
        jaw=[(19.6, 14), (30.8, 14), (31, 17), (29.6, 20), (27.4, 21.3), (25.6, 21), (22.8, 19.4), (20.2, 17)],
        torso=[(18.5, 23.8), (23.5, 23), (28, 23), (31.8, 24), (32.4, 26), (31.4, 30.5), (30, 34.5), (31.4, 38.5),
               (31, 41.5), (26, 43.5), (20.5, 42), (19.4, 38.5), (20.4, 34.5), (19.2, 30.5), (17.8, 26)],
        near_arm=([(19.4, 25.6), (18.2, 33), (18.4, 39.8)], (2.3, 1.9, 1.5), (18.6, 42, 1.7, 2.2)),
        far_arm=([(31, 25.6), (32.6, 32.8), (33, 39.6)], (2.1, 1.8, 1.4), (33.2, 41.8, 1.5, 2.0)),
        near_leg=([(23.2, 40), (21.6, 52), (21.2, 56), (20.8, 64.8)], (3.9, 2.3, 2.4, 1.4)),
        far_leg=([(28.6, 40), (30.2, 51.4), (30.6, 55.4), (31.2, 63.8)], (3.6, 2.2, 2.2, 1.3)),
    ),
}


def pose_for(frame, back=False):
    """Offsets for one frame. Walking moves along the down-right diagonal: the stride of a foot
    is (3, 1) px per unit, the passing leg lifts, the arms swing against the legs. The back view
    is drawn mirrored and walks away, so its stride runs the other way."""
    p = dict(bob=0, breath=0, stride=(0.0, 0.0), lift=(0.0, 0.0), swing=(0.0, 0.0), lag=0, sway=0)
    if frame == 1:
        p["breath"] = 1
    elif frame >= 2:
        t = (frame - 2) / 8 * 2 * math.pi
        s, c = math.sin(t), math.cos(t)
        d = -1 if back else 1
        p["stride"] = (d * s, -d * s)               # near, far: +1 = foot forward (down-right)
        p["lift"] = (max(0.0, c) * 2.4, max(0.0, -c) * 2.4)
        p["bob"] = -1 if abs(s) < 0.45 else 0       # up while the legs pass each other
        p["swing"] = (-d * s, d * s)                # arms against the legs
        p["lag"] = 1 if abs(s) > 0.8 else 0         # hair settles after the body
        p["sway"] = round(math.sin(t - 0.9) * 1.2)
    return p


def leg_mask(b, which, p):
    pts, radii = b[which]
    i = 0 if which == "near_leg" else 1
    st, lift = p["stride"][i], p["lift"][i]
    fx, fy = st * 3.0, st * 1.0 - lift            # foot offset
    kx, ky = fx * 0.5, fy * 0.4 - lift * 0.4      # knee follows half way
    (hx, hy), (kx0, ky0), (cx0, cy0), (ax0, ay0) = pts
    leg_pts = [(hx, hy), (kx0 + kx, ky0 + ky), (cx0 + (kx + fx) / 2, cy0 + (ky + fy) / 2), (ax0 + fx, ay0 + fy)]
    leg = chain(leg_pts, radii)
    ax, ay = leg_pts[-1]
    # Bare foot pointing down-right (towards the camera and the walking direction).
    foot = poly([(ax - 1.5, ay - 1), (ax + 1.2, ay - 1), (ax + 3.2, ay + 2.4), (ax + 2.8, ay + 3.8),
                 (ax - 1.4, ay + 3.8), (ax - 1.9, ay + 2.0)])
    return leg, foot


def arm_mask(b, which, p):
    pts, radii, hand = b[which]
    i = 0 if which == "near_arm" else 1
    sw = p["swing"][i]
    dx, dy = sw * 2.2, sw * 0.8                    # hand offset: forward = down-right
    (sx, sy), (ex, ey), (wx, wy) = pts
    arm = chain([(sx, sy), (ex + dx * 0.45, ey + dy * 0.45), (wx + dx, wy + dy)], radii)
    hx, hy, hrx, hry = hand
    return arm, ellipse(hx + dx, hy + dy, hrx, hry)


def head_mask(b):
    cx, cy, rx, ry = b["head"]
    return ellipse(cx, cy, rx, ry) | poly(b["jaw"])


def draw_body(body, view, frame):
    b = BODY[body]
    back = view == "back"
    p = pose_for(frame, back)
    c = Canvas(mirrored=back)
    M = c.m
    up = p["bob"]
    upper = up + p["breath"]

    # Far side first: far leg, far arm (behind the torso).
    leg, foot = leg_mask(b, "far_leg", p)
    leg, foot = M(shift(leg, 0, 0)), M(foot)
    c.paint(leg, SKIN, shade(leg, split=0.45))
    c.paint(foot, SKIN, 2)
    arm, hand = arm_mask(b, "far_arm", p)
    arm, hand = M(shift(arm, 0, upper)), M(shift(hand, 0, upper))
    c.paint(arm, SKIN, shade(arm, split=0.35))
    c.paint(hand, SKIN, 2)

    # Near leg over the far one.
    leg, foot = leg_mask(b, "near_leg", p)
    leg, foot = M(leg), M(foot)
    c.paint(leg, SKIN, shade(leg, split=0.62, hl=0.22, hl_rows=50), line=True)
    c.paint(foot, SKIN, shade(foot, split=0.7))
    if not back:  # toe line
        fy = np.nonzero(foot.any(axis=1))[0].max()
        cols = np.nonzero(foot[fy])[0]
        if len(cols) > 3:
            c.set(int(cols[-2]), int(fy - 1), SKIN, 2)

    # Torso and neck.
    torso = M(shift(poly(b["torso"]), 0, up))
    neck = M(shift(poly([(22.6, 18), (27.6, 18), (27.8, 24.5), (22.4, 24.5)]), 0, upper))
    tl = shade(torso, split=0.64, hl=0.16, hl_rows=31 + up)
    c.paint(torso, SKIN, tl, line=True)
    c.paint(neck, SKIN, np.where(M(shift(rect(0, 0, 23, H), 0, 0)), 1, 2))
    if not back:
        # Collarbones, chest, waist and navel (the body's centre line sits right of the middle).
        for x, y in [(21, 25), (22, 25), (23, 26), (28, 26), (29, 25), (30, 25)]:
            c.set(c.x(x), y + upper, SKIN, 2)
        if body == "male":
            for x, y in [(21, 31), (22, 32), (23, 32), (24, 32), (25, 31), (26, 32), (27, 32), (28, 32), (29, 31),
                         (26, 34), (26, 36), (26, 38), (25, 35), (27, 35), (25, 37), (27, 37)]:
                c.set(c.x(x), y + up, SKIN, 2)
            for x, y in [(26, 33), (26, 35), (26, 37)]:
                c.set(c.x(x), y + up, SKIN, 1)
        else:
            c.darken(M(shift((ellipse(23.2, 29.6, 3.2, 2.4) & ~ellipse(23.2, 28.8, 3.2, 2.4)) |
                             (ellipse(29.0, 29.6, 2.4, 2.4) & ~ellipse(29.0, 28.8, 2.4, 2.4)), 0, up)) & torso)
        c.set(c.x(26), 38 + up, SKIN, 3)  # navel
    else:
        for y in range(27, 40):  # spine
            c.set(c.x(25), y + up, SKIN, 2)
        c.darken(M(shift(rect(20, 29, 22, 29) | rect(28, 29, 30, 29), 0, up)) & torso)

    # Near arm in front of the torso.
    arm, hand = arm_mask(b, "near_arm", p)
    arm, hand = M(shift(arm, 0, upper)), M(shift(hand, 0, upper))
    c.paint(arm, SKIN, shade(arm, split=0.55, hl=0.3, hl_rows=34 + upper), line=True)
    c.paint(hand, SKIN, shade(hand, split=0.5))

    # Head.
    head = M(shift(head_mask(b), 0, upper))
    hl = shade(head, split=0.8 if not back else 0.6)
    c.darken(M(shift(shift(head_mask(b), 0, 1) & ~head_mask(b), 0, upper)), by=2)  # the jaw's shadow on the neck
    c.paint(head, SKIN, hl)
    c.darken(M(shift(edge(head_mask(b), 0, 1, 1), 0, upper)) & head)  # under the jaw
    ear = M(shift(ellipse(20.4, 16.4, 1.3, 2.0), 0, upper))
    c.paint(ear, SKIN, 2, line=True)
    c.set(c.x(20), 16 + upper, SKIN, 3)
    if not back:
        draw_face(c, body, upper)
    return c


def draw_face(c, body, dy):
    """Three-quarter face: a 3 px near eye, a 2 px far eye, nose on the right, a small mouth."""
    y = 15 + dy
    k = lambda x, yy: c.fixed(x, yy, LINE)
    # Near eye (lash line overhangs the outer corner).
    for x in (21, 22, 23, 24):
        k(x, y)
    c.fixed(22, y + 1, WHITE)
    c.set(23, y + 1, IRIS, 2)
    c.set(24, y + 1, IRIS, 3)
    c.set(23, y + 2, IRIS, 1)
    c.set(24, y + 2, IRIS, 2)
    # Far eye.
    for x in (28, 29):
        k(x, y)
    c.set(28, y + 1, IRIS, 3)
    c.fixed(29, y + 1, WHITE)
    c.set(28, y + 2, IRIS, 1)
    if body == "female":
        k(20, y - 1 + 1)        # outer lash flick
        k(30, y)
    # Brows (hair colour, mostly under the fringe).
    for x in (21, 22, 23, 24):
        c.set(x, y - 2, HAIR, 3)
    c.set(28, y - 2, HAIR, 3)
    c.set(29, y - 2, HAIR, 3)
    # Nose: its tip shades the cheek on the right.
    c.set(29, 18 + dy, SKIN, 2)
    c.set(30, 18 + dy, SKIN, 2)
    # Mouth.
    c.set(27, 20 + dy, SKIN, 3)
    c.set(28, 20 + dy, SKIN, 3 if body == "male" else 2)
    if body == "female":
        c.set(22, 18 + dy, SKIN, 0)  # cheek light


# ------------------------------------------------------------------ underwear
def draw_underwear(body, view, frame):
    b = BODY[body]
    back = view == "back"
    p = pose_for(frame, back)
    c = Canvas(mirrored=back)
    M = c.m
    up = p["bob"]
    upper = up + p["breath"]
    torso = shift(poly(b["torso"]), 0, up)
    far, _ = leg_mask(b, "far_leg", p)
    near, _ = leg_mask(b, "near_leg", p)
    if body == "female":
        # Briefs: hips and the tops of the thighs.
        hips = torso & (ys >= 38 + up)
        far_b = far & (ys <= 43 + up) & (ys >= 38)
        near_b = near & (ys <= 44 + up) & (ys >= 38)
        cut = poly([(19, 38 + up), (32, 38 + up), (30, 43 + up), (26, 45 + up), (21.5, 44 + up)])
        briefs = M(hips | ((far_b | near_b) & cut))
        lv = shade(briefs, split=0.62)
        lv[edge(briefs, 0, -1, 1)] = 2  # waistband
        c.paint(briefs, CLOTH, lv)
        # Sports top: a band over the chest with straps.
        band = torso & (ys >= 27 + upper) & (ys <= 32 + upper)
        straps = torso & (ys >= 23 + upper) & (ys < 27 + upper) & (((xs >= 21) & (xs <= 22)) | ((xs >= 28) & (xs <= 29)))
        top = M(band | straps)
        lv = shade(top, split=0.62, hl=0.2, hl_rows=30 + upper)
        lv[M(edge(band, 0, 1, 1))] = 3  # the elastic hem
        if not back:
            lv[M((xs == 26) & (ys >= 28 + upper) & (ys <= 31 + upper)) & top] = 3  # between the cups
        c.paint(top, CLOTH, lv)
    else:
        # Boxers: waist to mid thigh, each leg hole follows its leg.
        shorts = torso & (ys >= 37 + up)
        for leg, hem in ((far, 47), (near, 48)):
            thigh = leg & (ys <= hem + up) & (ys >= 38)
            shorts |= thigh | (shift(thigh, -1, 0) & (ys >= 41))
        shorts = M(shorts)
        lv = shade(shorts, split=0.6, hl=0.18, hl_rows=44 + up)
        lv[edge(shorts, 0, -1, 2)] = 2
        lv[edge(shorts, 0, -1, 1)] = 1   # waistband
        lv[edge(shorts, 0, 1, 1)] = 2    # hems
        c.paint(shorts, CLOTH, lv)
        # The fly / centre seam and the crease between the legs.
        for y in range(40, 46):
            c.set(c.x(26), y + up, CLOTH, 3)
        c.set(c.x(25), 46 + up, CLOTH, 3)
    return c


# ------------------------------------------------------------------ hair
def partings(c, region, lines, level=3):
    """Strand partings: each line is a list of (x, y) in front-view coordinates."""
    for line in lines:
        for x, y in line:
            xx = c.x(x)
            if 0 <= xx < W and 0 <= y < H and region[y, xx]:
                c.set(xx, y, HAIR, level)


def ray(x0, y0, x1, y1):
    n = int(max(abs(x1 - x0), abs(y1 - y0))) + 1
    return [(round(x0 + (x1 - x0) * i / max(1, n - 1)), round(y0 + (y1 - y0) * i / max(1, n - 1))) for i in range(n)]


def spikes(base_y, tips, half=2.6):
    """Triangles from a base row to each tip: tufts of hair."""
    m = EMPTY.copy()
    for tx, ty, bx in tips:
        m |= poly([(bx - half, base_y), (tx, ty), (bx + half, base_y)])
    return m


def hair_shading(m, top_y):
    lv = shade(m, split=0.66, hl=0.0)
    # A broken band of highlight across the crown, light from the top left.
    ring = (np.abs(np.hypot((px - 24.0) / 7.0, (py - 13.0 - top_y) / 7.0) - 0.82) < 0.1) & (py < 12 + top_y) & m & (px < 28)
    lv[ring] = 0
    lv[edge(m, 0, 1, 1)] = np.maximum(lv[edge(m, 0, 1, 1)], 2)
    return lv


def draw_hair(style, view, layer, frame):
    """layer "over" is drawn above the body, "under" behind it."""
    p = pose_for(frame)
    dy = p["bob"] + p["breath"]
    lag, sw = p["lag"], p["sway"]
    back = view == "back"
    c = Canvas(mirrored=back)
    M = c.m
    S = lambda mask: M(shift(mask, 0, dy))

    crown = ellipse(24.6, 13.2, 7.0, 6.6) & (ys <= 14)
    # Behind the ear on the near side, the back of the head; on the far side the temple.
    nape = poly([(17.6, 12), (21.6, 12), (21.2, 14.2), (20.6, 18.2), (18.4, 20.2), (17.6, 17)])
    face_hole = poly([(21.6, 14.2), (31.2, 14.2), (31.2, 24), (21.6, 24)])  # never cover the face
    if back:
        full = ellipse(25.0, 14.0, 6.6, 7.0) | crown | nape
    else:
        full = None

    if style in ("short", "spiky", "buzz"):
        if layer == "under":
            return c
        if style == "buzz":
            m = (ellipse(25.0, 14.0, 6.3, 6.7) & (ys <= 13)) | (nape & (ys <= 17) & (xs <= 20))
            if back:
                m = ellipse(25.0, 14.0, 6.3, 6.7) & (ys <= 20)
            m = S(m)
            lv = shade(m, split=0.6)
            lv[(lv == 1) & (((xs + ys) % 3) == 0)] = 2  # stubble
            c.paint(m, HAIR, lv)
            return c
        if style == "spiky":
            tufts = spikes(10.5, [(13.0, 6.0, 19.0), (15.5, 1.5, 20.5), (20.0, 0.0, 23.0), (25.0, 0.5, 26.0),
                                  (30.0, 2.5, 28.5), (33.8, 7.5, 30.0)], half=3.0)
            fringe = poly([(19.8, 11), (32.6, 11), (33.0, 16.5), (31.2, 14.6), (30.6, 17.0), (29.0, 14.2),
                           (27.4, 16.4), (26.4, 13.6), (24.4, 15.4), (23.6, 13.0), (21.6, 14.4)])
            crown2 = ellipse(24.6, 12.8, 7.6, 7.0) & (ys <= 14)
            m = crown2 | tufts | fringe | nape | spikes(14, [(14.6, 17.0, 18.6)], half=2.0)
        else:
            tufts = spikes(10, [(16.0, 5.0, 19.5), (19.5, 3.4, 22.0), (24.0, 3.0, 25.0), (28.5, 4.4, 28.0)], half=2.6)
            fringe = poly([(19.8, 10.5), (32.0, 10.5), (32.2, 14.2), (30.6, 13.2), (29.8, 15.0), (28.2, 13.0),
                           (27.0, 14.8), (25.8, 12.6), (24.0, 14.0), (23.0, 12.4), (21.4, 13.6)])
            m = crown | tufts | fringe | nape
        if back:
            m = m | full | poly([(18.6, 18), (31.4, 18), (30.6, 22.4), (27.0, 23.2), (24.0, 22.4), (20.0, 22.6)])
        m = S(m & ~(face_hole if not back else EMPTY))
        c.paint(m, HAIR, hair_shading(m, dy))
        partings(c, m, [ray(21, 6 + dy, 23, 12 + dy), ray(25, 5 + dy, 26, 12 + dy), ray(28, 7 + dy, 29, 12 + dy),
                        ray(19, 12 + dy, 19, 17 + dy)])
        if back:
            partings(c, m, [ray(22, 14 + dy, 22, 21 + dy), ray(26, 14 + dy, 27, 21 + dy)], level=2)
        return c

    # ---- longer styles ----
    if layer == "under":
        if style == "long":
            m = poly([(17.0, 12), (27.0, 12), (28.0, 22), (26.5, 34 + lag), (23.0, 42 + lag), (19.0, 44 + lag),
                      (15.0, 41 + lag), (15.6, 30), (15.0, 20)])
            if back:
                return c  # the back view shows all of it in the over layer
            m = S(m)
            c.paint(m, HAIR, np.where(edge(m, 1, 0, 2), 3, 2))
        if style == "ponytail" and not back:
            m = S(poly([(19.0, 9.0), (17.0, 11.0), (14.0 + sw, 20.0), (12.6 + sw, 30.0 + lag), (14.6 + sw, 26.0),
                        (16.4 + sw, 20.0), (19.6, 13.0)]))
            c.paint(m, HAIR, np.where(edge(m, 1, 0, 1), 3, 2))
        return c

    fringe = poly([(19.6, 10.5), (32.0, 10.5), (32.4, 15.4), (31.0, 13.6), (30.2, 15.6), (28.6, 13.2),
                   (27.2, 15.0), (26.0, 12.8), (24.4, 14.4), (23.2, 12.6), (21.6, 14.0)])
    side_len = {"long": 30, "ponytail": 18, "bob": 22}[style]
    # A lock falling in front of the far shoulder, and the mass over the near ear.
    lock = poly([(30.2, 12), (32.6, 12), (33.2, 18), (33.0, side_len - 2 + lag), (31.6, side_len + lag),
                 (31.0, side_len - 3 + lag), (31.2, 16)])
    near_len = {"long": 26, "ponytail": 16, "bob": 22}[style]
    near = poly([(17.0, 10.5), (22.0, 11.0), (21.8, 14.4), (21.4, 19.0), (20.6, near_len - 1 + lag),
                 (18.6, near_len + lag), (16.6, near_len - 2 + lag), (16.4, 16)])
    m = crown | fringe | lock | near
    if style == "bob":
        m |= poly([(16.4, 18), (21.6, 18), (21.4, near_len + 1), (16.0, near_len + 0.5)])
    if back:
        if style == "long":
            m |= full | poly([(17.0, 14), (33.0, 14), (34.0, 26), (33.0, 38 + lag), (29.0, 44 + lag), (25.0, 42 + lag),
                              (21.0, 44 + lag), (17.0, 40 + lag), (16.0, 26)])
        elif style == "bob":
            m |= full | poly([(17.0, 14), (33.0, 14), (33.6, 21), (32.4, 23.2), (25.0, 22.4), (17.6, 23.2), (16.4, 21)])
        else:
            m |= full
            tail = poly([(22.8, 10.0), (26.6, 10.0), (27.4 + sw, 18.0), (26.6 + sw, 28.0 + lag), (24.6 + sw, 32.0 + lag),
                         (22.6 + sw, 28.0 + lag), (22.0 + sw, 18.0)])
            m |= tail
    m = S(m & ~(face_hole if not back else EMPTY))
    c.paint(m, HAIR, hair_shading(m, dy))
    partings(c, m, [ray(22, 6 + dy, 23, 12 + dy), ray(26, 5 + dy, 27, 12 + dy), ray(29, 7 + dy, 30, 12 + dy),
                    ray(19, 12 + dy, 19, near_len - 2 + dy), ray(32, 14 + dy, 32, side_len - 2 + dy)])
    if back:
        partings(c, m, [ray(21, 14 + dy, 21, 40 + dy), ray(25, 14 + dy, 25, 40 + dy), ray(29, 14 + dy, 29, 40 + dy)], level=2)
    if style == "ponytail":
        tie = S(rect(18, 10, 19, 11) if not back else rect(23, 9, 26, 10))
        c.paint(tie, CLOTH, 2)
    return c


# ------------------------------------------------------------------ output
def strip(draw, *args):
    out = np.zeros((H, W * FRAMES, 4), np.uint8)
    for f in range(FRAMES):
        out[:, f * W:(f + 1) * W] = draw(*args, f).rgba
    return out


def write_png(path, a):
    h, w = a.shape[:2]
    raw = b"".join(b"\x00" + a[y].tobytes() for y in range(h))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


HAIR_STYLES = {"male": ["short", "spiky", "buzz"], "female": ["long", "ponytail", "bob"]}


def build_parts():
    parts = {}
    for body in ("male", "female"):
        for view in ("front", "back"):
            parts[f"{body}_body_{view}"] = strip(draw_body, body, view)
            parts[f"{body}_underwear_{view}"] = strip(draw_underwear, body, view)
    for styles in HAIR_STYLES.values():
        for style in styles:
            for view in ("front", "back"):
                parts[f"hair_{style}_{view}"] = strip(draw_hair, style, view, "over")
                under = strip(draw_hair, style, view, "under")
                if under[..., 3].any():
                    parts[f"hair_{style}_{view}_under"] = under
    return parts


# ------------------------------------------------------------------ preview (same recolouring as the game)
PREVIEW = {
    "skin": ["#fde6cf", "#f6d2b0", "#dfa483", "#b0705a"],
    "hair": [["#f8e7a8", "#e8c46a", "#b98a3e", "#7a5428"], ["#7d5a8a", "#4e3a5e", "#33263f", "#1d1626"],
             ["#ff9a5a", "#d8662e", "#a2421c", "#6a2810"]],
    "cloth": ["#8aaaf8", "#5a7fe0", "#3a56b0", "#22337a"],
    "iris": ["#a8d8ff", "#5aa0e8", "#2f62b8", "#1c3470"],
}
OUTLINE = (20, 16, 24)


def hexrgb(s):
    return tuple(int(s[i:i + 2], 16) for i in (1, 3, 5))


def recolour(a, hair_ramp):
    out = a.copy()
    r, g, b = a[..., 0].astype(int), a[..., 1].astype(int), a[..., 2].astype(int)
    for lv, v in enumerate(LEVELS):
        for mask, ramp in (((r == v) & (g == 0) & (b == v), PREVIEW["skin"]), ((r == 0) & (g == v) & (b == v), hair_ramp),
                           ((r == v) & (g == v) & (b == 0), PREVIEW["cloth"]), ((r == 0) & (g == 0) & (b == v), PREVIEW["iris"])):
            out[mask & (a[..., 3] > 0), :3] = hexrgb(ramp[lv])
    return out


def outline(a):
    """Like the game: each border pixel is nearly black, tinted by its neighbour."""
    op = a[..., 3] > 0
    out = a.copy()
    h, w = op.shape
    for y in range(h):
        for x in range(w):
            if op[y, x]:
                continue
            nb = [(y + dy, x + dx) for dx, dy in ((0, 1), (1, 0), (-1, 0), (0, -1)) if 0 <= y + dy < h and 0 <= x + dx < w and op[y + dy, x + dx]]
            if nb:
                c = np.mean([a[q][:3] for q in nb], axis=0)
                out[y, x] = (*(c * 0.18 + np.array(OUTLINE) * 0.82).astype(np.uint8), 255)
    return out


def preview(parts, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    rows = []
    looks = [("female", "long", 1), ("female", "ponytail", 0), ("female", "bob", 2),
             ("male", "short", 1), ("male", "spiky", 0), ("male", "buzz", 2)]
    for body, style, hc in looks:
        for view in ("front", "back"):
            layers = [f"hair_{style}_{view}_under", f"{body}_body_{view}", f"{body}_underwear_{view}", f"hair_{style}_{view}"]
            img = np.zeros((H, W * FRAMES, 4), np.uint8)
            for name in layers:
                if name in parts:
                    src = parts[name]
                    m = src[..., 3] > 0
                    img[m] = src[m]
            img = recolour(img, PREVIEW["hair"][hc])
            frames = [outline(img[:, f * W:(f + 1) * W]) for f in range(FRAMES)]
            rows.append(np.concatenate(frames, axis=1))
    sheet = np.concatenate(rows, axis=0)
    bg = np.zeros_like(sheet)
    bg[...] = (176, 152, 124, 255)
    m = sheet[..., 3] > 0
    bg[m] = sheet[m]
    Image.fromarray(bg).resize((bg.shape[1] * 3, bg.shape[0] * 3), Image.NEAREST).save(os.path.join(out_dir, "hero_sheet.png"))
    big = np.concatenate([bg[i * H:(i + 1) * H, 0:W] for i in range(len(rows))], axis=1)
    Image.fromarray(big).resize((big.shape[1] * 6, big.shape[0] * 6), Image.NEAREST).save(os.path.join(out_dir, "hero_closeup.png"))
    gif = []
    for f in range(2, FRAMES):
        fr = np.concatenate([bg[i * H:(i + 1) * H, f * W:(f + 1) * W] for i in range(len(rows))], axis=1)
        gif.append(Image.fromarray(fr).resize((fr.shape[1] * 4, fr.shape[0] * 4), Image.NEAREST).convert("RGB"))
    gif[0].save(os.path.join(out_dir, "hero_walk.gif"), save_all=True, append_images=gif[1:], duration=110, loop=0)


def main():
    parts = build_parts()
    if "--preview" in sys.argv:
        preview(parts, sys.argv[sys.argv.index("--preview") + 1])
        print("preview written")
        return
    os.makedirs(OUT, exist_ok=True)
    for f in os.listdir(OUT):
        if f.endswith(".png"):
            os.remove(os.path.join(OUT, f))
    for name, a in parts.items():
        write_png(os.path.join(OUT, name + ".png"), a)
    print(f"{len(parts)} parts ({W}x{H}, {FRAMES} frames) written to {os.path.normpath(OUT)}")


if __name__ == "__main__":
    main()

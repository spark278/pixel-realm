"""Paints the world sprites for 64x32 iso tiles, in the hero's pixel size (the hero is about 64 px tall):
ground tiles, trees, rock, berry bush, wooden wall, campfire, the ground shadow and the tile outline.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\world_art.py [--install]

Without --install the sprites go to art_prototype/world_64/ with a 4x preview sheet; with it, into
data/sprites (sizes and feet must match data/sprites/sprites.lua).

How: a round thing (crown, rock, bush) is a height field, the union of many small domes. Light from
the top-left on the normals of that field, darkening low down and a little noise pick a colour of a
5-tone ramp, so clumps of leaves and rock facets come out on their own. Then a dark coloured outline.
"""
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(__file__))
from ground import diamond_mask, forest_tile, grass_tile, rocky_tile, sand_tile, water_tile  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", ".."))
TILE_W, TILE_H = 64, 32
LIGHT = np.array([-0.55, -0.7, 0.75])
LIGHT = LIGHT / np.linalg.norm(LIGHT)

RAMPS = {
    "leaf": [(24, 58, 30), (38, 88, 40), (58, 124, 50), (88, 158, 64), (132, 194, 88)],
    "pine": [(16, 44, 34), (26, 70, 48), (40, 98, 60), (62, 128, 74), (98, 160, 92)],
    "bark": [(44, 28, 18), (70, 46, 28), (98, 66, 40), (126, 88, 54), (150, 110, 70)],
    "stone": [(58, 56, 54), (88, 85, 80), (120, 116, 108), (152, 148, 138), (186, 182, 170)],
    "bush": [(26, 62, 30), (40, 94, 40), (60, 132, 52), (90, 166, 66), (130, 198, 88)],
    "plank": [(66, 42, 22), (104, 70, 38), (140, 98, 54), (172, 126, 72), (200, 156, 96)],
}
OUTLINE = {"leaf": (16, 36, 20), "pine": (10, 30, 24), "bark": (30, 18, 12), "stone": (38, 36, 34),
           "bush": (16, 38, 20), "plank": (44, 26, 14)}


class Canvas:
    def __init__(self, w, h, seed):
        self.w, self.h = w, h
        self.px = np.zeros((h, w, 4), np.uint8)
        self.ys, self.xs = np.mgrid[0:h, 0:w]
        self.rng = np.random.default_rng(seed)

    def put(self, mask, rgb):
        """rgb: one colour or an (h, w, 3) array."""
        self.px[mask, :3] = rgb if np.ndim(rgb) == 1 else rgb[mask]
        self.px[mask, 3] = 255

    def outline(self, colour, mask=None):
        """Dark border around everything drawn so far (or around `mask`)."""
        op = self.px[..., 3] > 0 if mask is None else mask
        ring = np.zeros_like(op)
        ring[1:] |= op[:-1]
        ring[:-1] |= op[1:]
        ring[:, 1:] |= op[:, :-1]
        ring[:, :-1] |= op[:, 1:]
        ring &= ~(self.px[..., 3] > 0)
        self.put(ring, np.array(colour, np.uint8))


def domes(cv, blobs):
    """Height field of the union of domes (cx, cy, r, lift); -inf outside."""
    hgt = np.full((cv.h, cv.w), -np.inf)
    for cx, cy, r, lift in blobs:
        d2 = (cv.xs + 0.5 - cx) ** 2 + (cv.ys + 0.5 - cy) ** 2
        s = np.sqrt(np.maximum(r * r - d2, 0)) + lift
        upd = (d2 < r * r) & (s > hgt)
        hgt[upd] = s[upd]
    return hgt


def light(hgt, mask):
    """0..1 from the normals of a height field (light from the top-left, towards the viewer)."""
    h = np.where(mask, hgt, np.nan)
    h = np.where(mask, h, np.nanmin(h[mask]) - 2)
    gy, gx = np.gradient(h)
    n = np.dstack([-gx, -gy, np.ones_like(h)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    return np.clip(n @ LIGHT, 0, 1)


def ramp(name, v, noise=0.0, rng=None):
    """Colour per pixel from value 0..1 with a little random noise (leafy speckle)."""
    tones = np.array(RAMPS[name], np.uint8)
    if noise and rng is not None:
        v = v + rng.uniform(-noise, noise, v.shape)
    idx = np.clip(np.round(v * (len(tones) - 1)), 0, len(tones) - 1).astype(int)
    return tones[idx]


def scatter(rng, cx, cy, rx, ry, n, rmin, rmax):
    """n dome centres spread inside an ellipse; lower ones (nearer the viewer) stand out more."""
    out = []
    while len(out) < n:
        x, y = rng.uniform(-1, 1, 2)
        if x * x + y * y > 1:
            continue
        r = rng.uniform(rmin, rmax)
        out.append((cx + x * rx, cy + y * ry, r, (y + 1) * 3 + rng.uniform(0, 2)))
    return out


def foliage(cv, blobs, name, top, bottom, noise=0.12):
    hgt = domes(cv, blobs)
    mask = np.isfinite(hgt)
    v = 0.15 + 0.85 * light(hgt, mask)
    # Crevices between clumps and the underside of the crown are darker.
    v -= 0.22 * np.clip((cv.ys - top) / max(1, bottom - top), 0, 1) ** 2
    hn = (hgt - np.nanmin(np.where(mask, hgt, np.nan))) / max(1e-6, np.nanmax(np.where(mask, hgt, np.nan)) - np.nanmin(np.where(mask, hgt, np.nan)))
    v += 0.18 * (np.where(mask, hn, 0) - 0.5)
    cv.put(mask, ramp(name, v, noise, cv.rng))
    return mask


def trunk(cv, cx, y0, y1, half, flare=3):
    """Round bark trunk with vertical grain, wider at the roots."""
    t = np.clip((cv.ys - (y1 - 6)) / 6, 0, 1)
    hw = half + flare * t ** 2
    mask = (np.abs(cv.xs + 0.5 - cx) <= hw) & (cv.ys >= y0) & (cv.ys <= y1)
    u = (cv.xs + 0.5 - cx) / np.maximum(hw, 1)
    v = 0.7 - 0.45 * u - 0.25 * np.abs(u) ** 3
    grain = cv.rng.random(cv.w) < 0.3
    v -= 0.22 * grain[cv.xs] * (cv.rng.random((cv.h, cv.w)) < 0.75)
    cv.put(mask, ramp("bark", v))
    return mask


# ------------------------------------------------------------------ objects
def tree_oak():
    cv = Canvas(76, 108, 11)
    cx = 38
    trunk(cv, cx, 52, 104, 5, flare=4)
    # Two limbs going up into the crown.
    for sx in (-1, 1):
        for k in range(16):
            x, y = cx + sx * (2 + k * 0.7), 62 - k
            m = (np.abs(cv.xs + 0.5 - x) <= 2) & (cv.ys == int(y))
            cv.put(m, np.array(RAMPS["bark"][1 if sx > 0 else 2], np.uint8))
    blobs = scatter(cv.rng, cx, 40, 26, 22, 48, 7, 11)
    blobs += [(cx - 19, 58, 9, 4), (cx + 18, 59, 9, 4), (cx - 4, 64, 9, 6), (cx + 6, 63, 8, 6)]
    foliage(cv, blobs, "leaf", 8, 74)
    cv.outline(OUTLINE["leaf"])
    return cv.px, (cx, 104)


def tree_pine():
    cv = Canvas(60, 120, 12)
    cx = 30
    trunk(cv, cx, 92, 116, 3, flare=3)
    tiers = [(68, 100, 27), (48, 82, 22), (30, 63, 17), (14, 45, 12), (2, 27, 7)]  # top, bottom, half width
    for top, bottom, half in tiers:  # bottom tier first: upper tiers cover it
        frac = np.clip((cv.ys - top) / (bottom - top), 0, 1)
        hw = 1 + half * frac
        teeth = 3 * np.abs(((cv.xs + 0.5 - cx) / 5) % 2 - 1)  # saw-tooth hem
        mask = (cv.ys >= top) & (np.abs(cv.xs + 0.5 - cx) <= hw) & (cv.ys <= bottom - teeth)
        u = (cv.xs + 0.5 - cx) / np.maximum(hw, 1)
        v = 0.62 - 0.42 * u - 0.3 * frac ** 2 + 0.15 * (frac < 0.25)
        # Needle strokes: short diagonal streaks lighter on the left side, darker on the right.
        streak = ((cv.xs + cv.ys * (np.sign(cv.xs + 0.5 - cx))) % 4 == 0) & (cv.rng.random((cv.h, cv.w)) < 0.5)
        v -= 0.16 * streak
        cv.put(mask, ramp("pine", v, 0.06, cv.rng))
        # Shadow this tier throws onto the one below.
        below = (cv.ys > bottom - teeth) & (cv.ys <= bottom - teeth + 3) & (np.abs(cv.xs + 0.5 - cx) <= hw + 2)
        below &= cv.px[..., 3] > 0
        cv.put(below & (cv.ys > bottom - 1), np.array(RAMPS["pine"][0], np.uint8))
    cv.outline(OUTLINE["pine"])
    return cv.px, (cx, 116)


def rock():
    cv = Canvas(48, 34, 13)
    blobs = [(18, 20, 12, 3), (29, 18, 13, 5), (24, 24, 11, 2), (35, 24, 9, 1), (13, 25, 8, 0)]
    hgt = domes(cv, blobs)
    hgt[cv.ys > 29] = -np.inf  # flat underside where it sits on the ground
    mask = np.isfinite(hgt)
    v = 0.1 + 0.9 * light(hgt, mask)
    v = np.floor(v * 4) / 4 + 0.08  # few flat tones: facets
    cv.put(mask, ramp("stone", v))
    # Cracks and moss.
    for x, y, steps in ((22, 12, 7), (31, 17, 6)):
        for k in range(steps):
            m = (cv.xs == x + k // 2) & (cv.ys == y + k)
            cv.put(m & mask, np.array(RAMPS["stone"][0], np.uint8))
    moss = mask & (v > 0.7) & (cv.rng.random((cv.h, cv.w)) < 0.22) & (cv.ys < 18)
    cv.put(moss, np.array((104, 140, 70), np.uint8))
    cv.outline(OUTLINE["stone"])
    return cv.px, (24, 30)


def berry_bush():
    cv = Canvas(46, 36, 14)
    blobs = scatter(cv.rng, 23, 19, 15, 8, 22, 5, 8)
    mask = foliage(cv, blobs, "bush", 4, 32, noise=0.14)
    # Berries on the lit, outer clumps: 2x2, a light glint top-left.
    placed = []
    for _ in range(400):
        if len(placed) >= 11:
            break
        x, y = int(cv.rng.integers(5, 40)), int(cv.rng.integers(6, 28))
        if not (mask[y:y + 2, x:x + 2].all()) or any(abs(x - px) < 4 and abs(y - py) < 3 for px, py in placed):
            continue
        placed.append((x, y))
        cv.put((cv.xs >= x) & (cv.xs <= x + 1) & (cv.ys >= y) & (cv.ys <= y + 1), np.array((196, 40, 46), np.uint8))
        cv.put((cv.xs == x + 1) & (cv.ys == y + 1), np.array((130, 24, 34), np.uint8))
        cv.put((cv.xs == x) & (cv.ys == y), np.array((255, 140, 130), np.uint8))
    cv.outline(OUTLINE["bush"])
    return cv.px, (23, 31)


def wood_wall():
    """A block of the tile's size: a diamond top and two side faces of horizontal planks, 32 px high."""
    side = 32
    cv = Canvas(TILE_W, TILE_H + side + 1, 15)
    top = diamond_mask(TILE_W, TILE_H)
    lowest = np.array([np.nonzero(top[:, x])[0].max() if top[:, x].any() else -1 for x in range(TILE_W)])
    face = np.zeros((cv.h, cv.w), bool)
    depth = np.zeros((cv.h, cv.w), int)  # rows below the top face's edge
    for x in range(TILE_W):
        if lowest[x] < 0:
            continue
        face[lowest[x] + 1:lowest[x] + 1 + side, x] = True
        depth[:, x] = cv.ys[:, x] - lowest[x]
    left = cv.xs < TILE_W // 2
    v = np.where(left, 0.38, 0.62).astype(float)
    seam = depth % 8 == 0
    v = v - 0.3 * seam + 0.1 * ((depth % 8) == 1)
    v -= 0.08 * (cv.rng.random((cv.h, cv.w)) < 0.25)  # grain
    joints = (((cv.xs + 7 * (depth // 8)) % 21) == 0) & ~seam
    v -= 0.25 * joints
    corner = (cv.xs == TILE_W // 2) | (cv.xs == TILE_W // 2 - 1)
    v = np.where(corner, 0.2, v)
    cv.put(face, ramp("plank", v))
    # Top: end grain of the planks, lighter, with seams running along the diamond.
    tmask = np.zeros((cv.h, cv.w), bool)
    tmask[:TILE_H, :] = top
    k = (cv.xs // 2 + cv.ys) % 8
    tv = 0.82 - 0.3 * (k == 0) - 0.06 * (cv.rng.random((cv.h, cv.w)) < 0.2)
    cv.put(tmask, ramp("plank", tv))
    cv.outline(OUTLINE["plank"])
    return cv.px, (TILE_W // 2, TILE_H // 2 + side)


def campfire_frame(frame):
    cv = Canvas(44, 46, 16)
    cx, cy = 22, 37
    stones = [(cx + 15 * np.cos(a), cy + 6 * np.sin(a)) for a in np.linspace(0, 2 * np.pi, 9)[:-1]]

    def stone(x, y):
        hgt = domes(cv, [(x, y, 3.6, 0), (x + 1.2, y + 0.5, 3, 0.5)])
        m = np.isfinite(hgt) & ~(cv.px[..., 3] > 0)
        v = np.floor((0.15 + 0.85 * light(hgt, np.isfinite(hgt))) * 4) / 4 + 0.08
        cv.put(m, ramp("stone", v))

    for x, y in stones:  # back half of the ring
        if y < cy:
            stone(x, y)
    ash = ((cv.xs + 0.5 - cx) / 12) ** 2 + ((cv.ys + 0.5 - cy) / 4.5) ** 2 <= 1
    cv.put(ash, np.array((52, 40, 34), np.uint8))
    cv.put(ash & (cv.rng.random((cv.h, cv.w)) < 0.2), np.array((90, 60, 40), np.uint8))
    for a, b in (((cx - 10, cy + 2), (cx + 8, cy - 3)), ((cx - 8, cy - 3), (cx + 10, cy + 2))):  # logs
        for t in np.linspace(0, 1, 40):
            x, y = a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t
            m = (np.abs(cv.xs + 0.5 - x) <= 1.0) & (np.abs(cv.ys + 0.5 - y) <= 1.6)
            cv.put(m, np.array(RAMPS["bark"][2], np.uint8))
            cv.put(m & (cv.ys + 0.5 < y - 0.6), np.array(RAMPS["bark"][4], np.uint8))
        cv.put((cv.xs == int(b[0])) & (cv.ys == int(b[1])), np.array((230, 150, 60), np.uint8))  # glowing end
    # Flame: a teardrop that sways between frames, yellow core, orange, red rim.
    sway = 1.5 if frame == 0 else -1.5
    for y in range(8, cy + 1):
        t = (y - 8) / (cy - 8)
        hw = 7.5 * np.sin(t * 2.6) ** 1.2
        off = sway * (1 - t) ** 2
        m = (cv.ys == y) & (np.abs(cv.xs + 0.5 - cx - off) <= hw)
        e = np.abs(cv.xs + 0.5 - cx - off) / max(hw, 0.5)
        col = np.where((e < 0.35)[..., None] & (t > 0.35), np.array((255, 232, 120), np.uint8),
                       np.where((e < 0.7)[..., None], np.array((255, 154, 40), np.uint8), np.array((222, 72, 28), np.uint8)))
        cv.put(m, col)
    tongue = 5 if frame == 0 else -5  # a second small tongue on alternating sides
    for y in range(14, 30):
        t = (y - 14) / 16
        hw = 2.5 * np.sin(t * 2.8)
        m = (cv.ys == y) & (np.abs(cv.xs + 0.5 - cx - tongue) <= hw)
        cv.put(m & ~(cv.px[..., 3] > 0), np.array((255, 120, 30), np.uint8))
    for x, y in ((cx - 4, 4), (cx + 6, 2)) if frame == 0 else ((cx + 3, 3), (cx - 7, 6)):  # sparks
        cv.put((cv.xs == x) & (cv.ys == y), np.array((255, 220, 120), np.uint8))
    for x, y in stones:  # front half of the ring
        if y >= cy:
            stone(x, y)
    body = cv.px[..., 3] > 0
    spark = np.zeros_like(body)
    spark[:7] = body[:7]
    cv.outline((40, 22, 14), body & ~spark)
    return cv.px


def campfire():
    return np.concatenate([campfire_frame(0), campfire_frame(1)], axis=1), (22, 38)


def shadow():
    w, h = 32, 12
    img = np.zeros((h, w, 4), np.uint8)
    ys, xs = np.mgrid[0:h, 0:w]
    m = ((xs + 0.5 - w / 2) / (w / 2)) ** 2 + ((ys + 0.5 - h / 2) / (h / 2)) ** 2 <= 1
    img[m] = (0, 0, 0, 90)
    return img


def tile_outline():
    m = diamond_mask(TILE_W, TILE_H)
    edge = m.copy()
    inner = np.zeros_like(m)
    inner[1:-1, 1:-1] = m[1:-1, 1:-1] & m[:-2, 1:-1] & m[2:, 1:-1] & m[1:-1, :-2] & m[1:-1, 2:]
    edge &= ~inner
    img = np.zeros((TILE_H, TILE_W, 4), np.uint8)
    img[edge] = (255, 255, 255, 255)
    return img


# ------------------------------------------------------------------ output
def sprites():
    """file -> image; objects also print their foot for sprites.lua."""
    out = {}
    for v in range(6):  # 0, 4, 5 plain; 1..3 with flowers
        out[f"ground/grass_{v}.png"] = grass_tile(TILE_W, TILE_H, v, flowers=1 <= v <= 3)
    for v in range(4):
        out[f"ground/forest_{v}.png"] = forest_tile(TILE_W, TILE_H, v)
        out[f"ground/sand_{v}.png"] = sand_tile(TILE_W, TILE_H, v)
        out[f"ground/rocky_{v}.png"] = rocky_tile(TILE_W, TILE_H, v)
        out[f"ground/water_{v}.png"] = np.concatenate([water_tile(TILE_W, TILE_H, v, f) for f in (0, 1)], axis=1)
    feet = {}
    for name, fn in (("tree_oak", tree_oak), ("tree_pine", tree_pine), ("rock", rock), ("berry_bush", berry_bush),
                     ("wood_wall", wood_wall), ("campfire", campfire)):
        img, foot = fn()
        out[f"objects/{name}.png"] = img
        feet[name] = foot
    out["ui/shadow.png"] = shadow()
    out["ui/tile_outline.png"] = tile_outline()
    return out, feet


def preview(out, path):
    """All sprites on a grass field, 4x, to judge every pixel."""
    field = np.zeros((300, 520, 4), np.uint8)
    tiles = [out[f"ground/grass_{v}.png"] for v in (0, 4, 5, 0, 1, 0, 4, 2, 5, 0, 3)]
    for j in range(-12, 24):
        for i in range(-12, 24):
            x, y = 260 + (i - j) * TILE_W // 2 - TILE_W // 2, 20 + (i + j) * TILE_H // 2
            if -TILE_W < x < 520 and -TILE_H < y < 300:
                blit(field, tiles[(i * 7 + j * 13) % len(tiles)], x, y)
    xs = 20
    for name in ("forest", "sand", "rocky", "water"):
        for v in range(2):
            img = out[f"ground/{name}_{v}.png"][:, :TILE_W]
            blit(field, img, xs, 250)
            xs += 66
    sh = out["ui/shadow.png"]
    hero = None
    hero_path = os.path.join(ROOT, "build", "check", "hero_front.png")
    if os.path.exists(hero_path):
        hero = np.array(Image.open(hero_path).convert("RGBA"))
    places = [("tree_oak", 60, 140), ("tree_pine", 150, 150), ("rock", 220, 120), ("berry_bush", 280, 130),
              ("wood_wall", 360, 140), ("campfire", 440, 130)]
    for name, fx, fy in places:
        img = out[f"objects/{name}.png"]
        if name == "campfire":
            img = img[:, :img.shape[1] // 2]
        foot = FEET[name]
        blit(field, sh, fx - 16, fy - 6)
        blit(field, img, fx - foot[0], fy - foot[1])
    if hero is not None:
        blit(field, sh, 230 - 16, 190 - 6)
        blit(field, hero, 230 - 25, 190 - 69)
    Image.fromarray(field).resize((520 * 4, 300 * 4), Image.NEAREST).save(path)


def blit(dst, src, x, y):
    h, w = src.shape[:2]
    x0, y0, x1, y1 = max(0, x), max(0, y), min(dst.shape[1], x + w), min(dst.shape[0], y + h)
    if x0 >= x1 or y0 >= y1:
        return
    s = src[y0 - y:y1 - y, x0 - x:x1 - x].astype(np.float32)
    d = dst[y0:y1, x0:x1].astype(np.float32)
    a = s[..., 3:4] / 255
    d[..., :3] = s[..., :3] * a + d[..., :3] * (1 - a)
    d[..., 3:4] = np.maximum(d[..., 3:4], s[..., 3:4])
    dst[y0:y1, x0:x1] = d.astype(np.uint8)


FEET = {}

if __name__ == "__main__":
    install = "--install" in sys.argv
    base = os.path.join(ROOT, "data", "sprites") if install else os.path.join(ROOT, "art_prototype", "world_64")
    images, FEET = sprites()
    for rel, img in images.items():
        p = os.path.join(base, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        Image.fromarray(img, "RGBA").save(p)
    for name, foot in FEET.items():
        h, w = images[f"objects/{name}.png"].shape[:2]
        print(f"{name}: {w}x{h} foot {foot}")
    if not install:
        preview(images, os.path.join(base, "preview.png"))
    print("written to", base)

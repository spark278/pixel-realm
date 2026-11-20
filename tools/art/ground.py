"""Isometric ground tiles of any size, drawn by code (seamless, crisp), from a small palette.

    from ground import grass_tile
    img = grass_tile(64, 32, variant=0, palette=GRASS)

The palettes are picked from the ComfyUI concepts so tiles match the objects painted from them.
"""
import random

import numpy as np

GRASS = {"base": (92, 156, 64), "dark": (70, 128, 52), "deep": (52, 100, 44), "light": (124, 186, 82),
         "tip": (160, 210, 100), "flowers": [(244, 214, 92), (240, 240, 232), (190, 130, 220)]}
FOREST = {"base": (61, 118, 50), "dark": (47, 96, 41), "deep": (34, 74, 33), "light": (82, 140, 62),
          "tip": (104, 160, 74), "litter": [(110, 84, 50), (138, 104, 60), (88, 64, 40)]}
SAND = {"base": (224, 203, 138), "dark": (208, 184, 118), "deep": (182, 156, 94), "light": (238, 222, 166),
        "pebble": (150, 136, 110)}
ROCKY = {"base": (135, 129, 117), "dark": (118, 112, 101), "deep": (92, 87, 78), "light": (158, 152, 139),
         "stone": [(170, 164, 152), (128, 122, 111), (84, 80, 72)]}
WATER = {"base": (58, 123, 213), "dark": (47, 105, 190), "deep": (38, 88, 168), "light": (110, 168, 236),
         "foam": (172, 214, 255)}


def diamond_mask(w, h):
    """Seamless iso diamond: neighbours (offset w/2, h/2) fill the gaps exactly."""
    m = np.zeros((h, w), bool)
    half_h = h // 2
    for y in range(h):
        hw = (y + 1) * (w // 2) // half_h if y < half_h else (h - 1 - y) * (w // 2) // half_h
        m[y, w // 2 - hw:w // 2 + hw] = True
    return m


def _clumps(img, mask, rnd, w, h, colours, count, rmax):
    """Soft flat blobs (twice as wide as tall, like the ground seen in iso)."""
    for _ in range(count):
        cx, cy, r = rnd.randrange(w), rnd.randrange(h), rnd.randint(1, rmax)
        col = rnd.choice(colours)
        for y in range(cy - r, cy + r + 1):
            for x in range(cx - 2 * r, cx + 2 * r + 1):
                if 0 <= x < w and 0 <= y < h and mask[y, x] and ((x - cx) / 2) ** 2 + (y - cy) ** 2 <= r * r:
                    img[y, x, :3] = col


def grass_tile(w, h, variant=0, palette=GRASS, flowers=None):
    rnd = random.Random(variant * 7919 + w)
    img = np.zeros((h, w, 4), np.uint8)
    mask = diamond_mask(w, h)
    img[mask] = (*palette["base"], 255)
    # Soft clumps of darker and lighter grass.
    _clumps(img, mask, rnd, w, h, [palette["dark"], palette["dark"], palette["light"]], w * h // 90, max(2, w // 24))
    # Blades: short vertical strokes, dark root and light tip.
    for _ in range(w * h // 40):
        x, y = rnd.randrange(w), rnd.randrange(2, h)
        length = rnd.randint(1, max(2, h // 12))
        for k in range(length + 1):
            yy = y - k
            if 0 <= yy < h and mask[yy, x]:
                img[yy, x, :3] = palette["deep"] if k == 0 else palette["tip"] if k == length else palette["light"]
    if flowers is None:
        flowers = variant > 0
    if flowers:  # a few flowers on decorated variants
        col = palette["flowers"][(variant - 1) % len(palette["flowers"])]
        for _ in range(max(2, w // 20)):
            x, y = rnd.randrange(2, w - 2), rnd.randrange(2, h - 2)
            if mask[y, x] and mask[y + 1, x]:
                img[y, x, :3] = col
                img[y + 1, x, :3] = palette["deep"]
    return img


def forest_tile(w, h, variant=0, palette=FOREST):
    """Shaded grass under trees with fallen leaves and twigs."""
    rnd = random.Random(variant * 6007 + w + 1)
    img = np.zeros((h, w, 4), np.uint8)
    mask = diamond_mask(w, h)
    img[mask] = (*palette["base"], 255)
    _clumps(img, mask, rnd, w, h, [palette["dark"], palette["dark"], palette["deep"], palette["light"]],
            w * h // 70, max(2, w // 20))
    for _ in range(w * h // 60):  # sparse blades
        x, y = rnd.randrange(w), rnd.randrange(1, h)
        if mask[y, x] and mask[y - 1, x]:
            img[y, x, :3] = palette["deep"]
            img[y - 1, x, :3] = palette["tip"]
    for _ in range(w * h // 110 + variant * 3):  # leaves: two pixels, lit on the left
        x, y = rnd.randrange(1, w - 1), rnd.randrange(h)
        col = rnd.choice(palette["litter"])
        if mask[y, x] and mask[y, x + 1]:
            img[y, x, :3] = col
            img[y, x + 1, :3] = palette["litter"][2]
    if variant >= 2:  # a twig
        x, y = rnd.randrange(w // 4, w * 3 // 4), rnd.randrange(h // 3, h * 2 // 3)
        for k in range(6):
            if mask[y + k // 3, x + k]:
                img[y + k // 3, x + k, :3] = palette["litter"][2]
    return img


def sand_tile(w, h, variant=0, palette=SAND):
    """Sand with wind ripples and a few pebbles."""
    rnd = random.Random(variant * 4241 + w + 2)
    img = np.zeros((h, w, 4), np.uint8)
    mask = diamond_mask(w, h)
    img[mask] = (*palette["base"], 255)
    _clumps(img, mask, rnd, w, h, [palette["dark"], palette["light"], palette["light"]], w * h // 120, max(2, w // 22))
    for _ in range(w * h // 160):  # ripples: short shallow strokes, dark under light
        x, y = rnd.randrange(w), rnd.randrange(1, h - 1)
        for k in range(rnd.randint(3, 7)):
            xx, yy = x + k, y + k // 4
            if 0 <= xx < w and yy + 1 < h and mask[yy, xx] and mask[yy + 1, xx]:
                img[yy, xx, :3] = palette["light"]
                img[yy + 1, xx, :3] = palette["dark"]
    for _ in range(w * h // 300 + variant):
        x, y = rnd.randrange(w), rnd.randrange(h)
        if mask[y, x]:
            img[y, x, :3] = palette["pebble"] if rnd.random() < 0.6 else palette["deep"]
    return img


def rocky_tile(w, h, variant=0, palette=ROCKY):
    """Gravelly dirt; variants 2 and 3 carry a few loose stones."""
    rnd = random.Random(variant * 3301 + w + 3)
    img = np.zeros((h, w, 4), np.uint8)
    mask = diamond_mask(w, h)
    img[mask] = (*palette["base"], 255)
    _clumps(img, mask, rnd, w, h, [palette["dark"], palette["light"], palette["dark"]], w * h // 80, max(2, w // 22))
    for _ in range(w * h // 25):  # gravel
        x, y = rnd.randrange(w), rnd.randrange(h)
        if mask[y, x]:
            img[y, x, :3] = rnd.choice([palette["deep"], palette["light"], palette["dark"]])
    for _ in range(2):  # cracks
        x, y = rnd.randrange(w // 4, w * 3 // 4), rnd.randrange(h // 4, h * 3 // 4)
        for _k in range(rnd.randint(4, 8)):
            if mask[y, x]:
                img[y, x, :3] = palette["deep"]
            x += rnd.choice([1, 1, 2])
            y += rnd.choice([-1, 0, 0, 1])
            if not (0 <= x < w and 0 <= y < h):
                break
    if variant >= 2:
        light, mid, dark = palette["stone"]
        for _ in range(variant):
            x, y = rnd.randrange(w // 4, w * 3 // 4), rnd.randrange(h // 3, h * 3 // 4)
            sw = rnd.randint(3, 5)
            for dx in range(sw):
                for dy in range(2):
                    if mask[y + dy, x + dx]:
                        img[y + dy, x + dx, :3] = light if dy == 0 and dx < sw - 1 else mid
            for dx in range(sw):  # its shadow on the ground
                if y + 2 < h and mask[y + 2, x + dx + 1]:
                    img[y + 2, x + dx + 1, :3] = dark
    return img


def water_tile(w, h, variant=0, frame=0, palette=WATER):
    """Water with short wave crests that drift right between frames."""
    rnd = random.Random(variant * 2711 + w + 4)
    img = np.zeros((h, w, 4), np.uint8)
    mask = diamond_mask(w, h)
    img[mask] = (*palette["base"], 255)
    _clumps(img, mask, rnd, w, h, [palette["dark"], palette["dark"], palette["deep"]], w * h // 150, max(2, w // 18))
    shift = frame * 3
    for _ in range(w * h // 170):
        x, y = rnd.randrange(w), rnd.randrange(1, h - 1)
        length = rnd.randint(3, 6)
        for k in range(length):
            xx = (x + k + shift) % w
            if mask[y, xx]:
                img[y, xx, :3] = palette["foam"] if 0 < k < length - 1 else palette["light"]
            if mask[y + 1, xx]:
                img[y + 1, xx, :3] = palette["dark"]
    return img

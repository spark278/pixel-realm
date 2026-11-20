"""Variants of the "new hero" place on the heroes carousel (client/hero_select.cpp), as pixel art.

Each is a 48x72 strip of one frame, like a hero part (foot at 25, 69), so the carousel draws it
exactly where a hero stands. Writes art_prototype/hero_slot/<variant>.png and a big preview sheet.

    python tools/art/hero_slot_icon.py
"""
import math
import os

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "art_prototype", "hero_slot")
W, H, FOOT_X, FOOT_Y = 48, 72, 25, 69
CX, CY = 25, 37  # the icon's centre: chest height of a hero

# The menu's colours (client/menu_style.cpp).
INK = (10, 6, 5)
BRONZE_DEEP, BRONZE_DARK, BRONZE, BRONZE_LIGHT = (58, 38, 22), (88, 60, 34), (122, 86, 48), (168, 124, 72)
GOLD_DARK, GOLD, GOLD_LIGHT = (170, 92, 36), (236, 172, 72), (255, 228, 150)
BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def ramp_pick(ramp, t, x, y):
    """t in 0..1 picks a colour of the ramp, dithered between neighbours."""
    t = max(0.0, min(1.0, t)) * (len(ramp) - 1)
    i = int(t)
    if i >= len(ramp) - 1:
        return ramp[-1]
    return ramp[i + 1] if (t - i) * 16 > BAYER[y % 4][x % 4] + 0.5 else ramp[i]


def light(x, y, r):
    """Light from the top left on a dome of radius r: 0 dark .. 1 lit."""
    dx, dy = (x - CX) / r, (y - CY) / r
    dz = math.sqrt(max(0.0, 1 - dx * dx - dy * dy))
    return max(0.0, min(1.0, 0.5 + 0.55 * (-0.55 * dx - 0.65 * dy + 0.5 * dz)))


def plus_cells(arm, half):
    """Pixels of a plus with arms `arm` long from the centre and 2*half+1 thick."""
    cells = set()
    for d in range(-arm, arm + 1):
        for t in range(-half, half + 1):
            cells.add((CX + d, CY + t))
            cells.add((CX + t, CY + d))
    return cells


def outline(img, color=INK):
    """A 1 px outline around everything opaque, like the heroes have."""
    px = img.load()
    solid = {(x, y) for y in range(H) for x in range(W) if px[x, y][3] > 0}
    for x, y in solid:
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if 0 <= nx < W and 0 <= ny < H and (nx, ny) not in solid:
                px[nx, ny] = color + (255,)


def draw_plus(px, arm, half, dark, mid, lit):
    """A raised plus: lit top/left edges, dark bottom/right edges, one outline."""
    cells = plus_cells(arm, half)
    for x, y in cells:
        c = mid
        if (x, y - 1) not in cells or (x - 1, y) not in cells:
            c = lit
        if (x, y + 1) not in cells or (x + 1, y) not in cells:
            c = dark
        px[x, y] = c + (255,)
    for x, y in cells:
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1), (x + 1, y + 1)):
            if (nx, ny) not in cells and px[nx, ny][:3] not in (INK,):
                px[nx, ny] = INK + (255,)


def medallion():
    """A bronze medallion with gold rivets and a raised gold plus: the menu's buttons."""
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    px = img.load()
    R, band = 15, 4
    for y in range(H):
        for x in range(W):
            d = math.hypot(x - CX, y - CY)
            if d > R + 0.5:
                continue
            if d > R - band + 0.5:  # the rim: a lit dome
                px[x, y] = ramp_pick([BRONZE_DEEP, BRONZE_DARK, BRONZE, BRONZE_LIGHT, GOLD_DARK], light(x, y, R), x, y) + (255,)
            elif d > R - band - 0.5:  # a groove between rim and face
                px[x, y] = INK + (255,)
            else:  # the face: dark and sunken, lit from the bottom right
                t = 1 - light(x, y, R - band)
                px[x, y] = ramp_pick([(20, 13, 11), (32, 22, 17), (46, 32, 23)], t * 0.9, x, y) + (255,)
    for a in range(4):  # rivets on the rim
        ang = a * math.pi / 2 + math.pi / 4
        rx, ry = round(CX + math.cos(ang) * (R - 2)), round(CY + math.sin(ang) * (R - 2))
        px[rx, ry] = GOLD_LIGHT + (255,)
        px[rx + 1, ry] = GOLD + (255,)
        px[rx, ry + 1] = GOLD_DARK + (255,)
    draw_plus(px, 6, 1, GOLD_DARK, GOLD, GOLD_LIGHT)
    outline(img)
    return img


def ghost():
    """The outline of a hero not made yet: a dim figure (the PixelLab body's own shape) with a
    small gold plus medallion on the chest."""
    body = Image.open(os.path.join(ROOT, "data", "sprites", "characters", "parts", "male_body_front.png")).convert("RGBA")
    body = body.crop((0, 0, W, H))
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    px, bp = img.load(), body.load()
    solid = {(x, y) for y in range(H) for x in range(W) if bp[x, y][3] > 0}
    for x, y in solid:
        edge = any((nx, ny) not in solid for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)))
        if edge:
            px[x, y] = (150, 140, 150, 230)
        else:  # dim inside, fading out towards the feet
            a = int(150 - 70 * max(0, y - 40) / 30)
            px[x, y] = ramp_pick([(36, 34, 46), (52, 50, 64)], 1 - y / H, x, y) + (a,)
    # The small medallion on the chest.
    r = 7
    for y in range(CY - r - 1, CY + r + 2):
        for x in range(CX - r - 1, CX + r + 2):
            d = math.hypot(x - CX, y - CY)
            if d <= r + 0.5:
                px[x, y] = (INK if d > r - 0.5 else ramp_pick([BRONZE_DARK, BRONZE, BRONZE_LIGHT], light(x, y, r), x, y) if d > r - 2.5 else (30, 21, 16)) + (255,)
    draw_plus(px, 3, 0, GOLD_DARK, GOLD, GOLD_LIGHT)
    return img


def rune():
    """A round stone with a plus carved into it, embers glowing in the cut: the tavern's fire."""
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    px = img.load()
    R = 15
    stone = [(40, 36, 42), (58, 53, 58), (80, 74, 78), (108, 100, 102), (140, 130, 128)]
    cut = plus_cells(7, 1)
    for y in range(H):
        for x in range(W):
            d = math.hypot(x - CX, y - CY)
            if d > R + 0.5:
                continue
            t = light(x, y, R)
            # Chips and cracks: a few darker pixels in a fixed pattern.
            if (x * 7 + y * 13) % 29 == 0 or (x - CX) == (y - CY) // 2 + 6 and y > CY + 3:
                t -= 0.3
            px[x, y] = ramp_pick(stone, t, x, y) + (255,)
    for x, y in cut:
        # The cut's lit edge faces the light, its floor glows: hottest in the middle.
        heat = 1 - math.hypot(x - CX, y - CY) / 9
        c = ramp_pick([(120, 40, 20), (210, 90, 30), (255, 150, 60), (255, 214, 130)], heat, x, y)
        if (x, y - 1) not in cut or (x - 1, y) not in cut:
            c = (24, 16, 16)  # shadow side of the groove
        px[x, y] = c + (255,)
    outline(img)
    return img


VARIANTS = {"medallion": medallion, "ghost": ghost, "rune": rune}


def main():
    os.makedirs(OUT, exist_ok=True)
    scale, pad = 6, 12
    sheet = Image.new("RGBA", (len(VARIANTS) * (W * scale + pad) + pad, H * scale + 2 * pad), (48, 32, 24, 255))
    for i, (name, make) in enumerate(VARIANTS.items()):
        img = make()
        img.save(os.path.join(OUT, name + ".png"))
        big = img.resize((W * scale, H * scale), Image.NEAREST)
        sheet.alpha_composite(big, (pad + i * (W * scale + pad), pad))
    sheet.save(os.path.join(OUT, "sheet.png"))
    print("wrote", OUT)


if __name__ == "__main__":
    main()

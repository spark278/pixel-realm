"""Takes world objects generated in PixelLab (export zips) into the game: trims the empty border,
finds the foot (bottom centre of the trunk or base) and writes the sprites with their feet.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\pixellab_objects.py [--install]

Sources: art_prototype/pixellab_world/<name>_src/<name>_<v>.zip (PixelLab "Download" export, one
rotation). Without --install the sprites and a 4x preview on grass go to art_prototype/pixellab_world/;
with it, into data/sprites/objects/ and the feet are printed for data/sprites/sprites.lua.

Objects generated on too small a canvas are enlarged with Scale2x (SCALE): it rounds the stair steps on
edges and adds no new colours, so it looks cleaner than plain pixel doubling.
"""
import glob
import os
import sys
import zipfile
from io import BytesIO

import numpy as np
from PIL import Image

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, "art_prototype", "pixellab_world")
OBJECTS = ("tree_oak", "tree_pine")  # object id -> sources in <SRC>/<short>_src, short = the last word
# From a 64x64 canvas the trees stood no taller than the hero; a 128x128 canvas comes out too detailed
# next to him, so they are generated small and enlarged.
SCALE = {"tree_oak": 2, "tree_pine": 2}
TILE_W, TILE_H = 64, 32


def load_zip(path):
    with zipfile.ZipFile(path) as z:
        name = next(n for n in z.namelist() if n.endswith(".png"))
        return np.array(Image.open(BytesIO(z.read(name))).convert("RGBA"))


def trim(img):
    ys, xs = np.nonzero(img[:, :, 3])
    return img[ys.min():ys.max() + 1, xs.min():xs.max() + 1]


def scale2x(img):
    """Scale2x (EPX): each pixel becomes 2x2; a corner takes a neighbour's colour where two neighbours agree."""
    h, w = img.shape[:2]
    p = np.pad(img, ((1, 1), (1, 1), (0, 0)), mode="edge")
    b, d, e, f, hh = p[0:h, 1:w + 1], p[1:h + 1, 0:w], p[1:h + 1, 1:w + 1], p[1:h + 1, 2:w + 2], p[2:h + 2, 1:w + 1]
    same = lambda u, v: (u == v).all(-1)
    edge = ~same(b, hh) & ~same(d, f)
    out = np.zeros((h * 2, w * 2, 4), img.dtype)
    for (dy, dx), (u, v) in {(0, 0): (d, b), (0, 1): (b, f), (1, 0): (d, hh), (1, 1): (hh, f)}.items():
        out[dy::2, dx::2] = np.where((edge & same(u, v))[..., None], u, e)
    return out


def foot(img, scale=1):
    """x = middle of the opaque run in the lowest rows (the trunk base); y = 2 source px above the bottom, so
    the roots spread a little past the tile centre."""
    h = img.shape[0]
    rows = img[max(0, h - 4 * scale):, :, 3] > 0
    xs = np.nonzero(rows.any(axis=0))[0]
    return int(round((xs.min() + xs.max()) / 2)), h - 1 - 2 * scale


def blit(dst, src, x, y):
    h, w = src.shape[:2]
    region = dst[y:y + h, x:x + w]
    a = src[:, :, 3:4] > 0
    region[:] = np.where(a, src, region)


def preview(sprites, path):
    grass = np.array(Image.open(os.path.join(ROOT, "data", "sprites", "ground", "grass_0.png")).convert("RGBA"))
    step = max(img.shape[1] for img, _ in sprites) + 8
    W, H = step * len(sprites) + 32, max(img.shape[0] for img, _ in sprites) + 24
    field = np.zeros((H, W, 4), np.uint8)
    for j in range(-8, 16):
        for i in range(-8, 24):
            x, y = W // 2 + (i - j) * TILE_W // 2 - TILE_W // 2, (i + j) * TILE_H // 2 - 40
            if -TILE_W < x < W and -TILE_H < y < H:
                gx0, gy0 = max(0, -x), max(0, -y)
                gx1, gy1 = min(TILE_W, W - x), min(TILE_H, H - y)
                if gx1 > gx0 and gy1 > gy0:
                    blit(field[max(0, y):, max(0, x):], grass[gy0:gy1, gx0:gx1], 0, 0)
    for k, (img, (fx, fy)) in enumerate(sprites):
        blit(field, img, 16 + step // 2 + k * step - fx, H - 12 - fy)
    Image.fromarray(field).resize((W * 4, H * 4), Image.NEAREST).save(path)


def main():
    install = "--install" in sys.argv
    out_dir = os.path.join(ROOT, "data", "sprites", "objects") if install else SRC
    shown = []
    for obj in OBJECTS:
        short = obj.split("_")[-1]
        for v, path in enumerate(sorted(glob.glob(os.path.join(SRC, f"{short}_src", f"{short}_*.zip")))):
            img = trim(load_zip(path))
            scale = SCALE.get(obj, 1)
            if scale == 2:
                img = scale2x(img)
            fx, fy = foot(img, scale)
            Image.fromarray(img).save(os.path.join(out_dir, f"{obj}_{v}.png"))
            print(f'sprite{{ id = "{obj}_{v}", file = "objects/{obj}_{v}.png", foot = {{ {fx}, {fy} }} }}'
                  f"  -- {img.shape[1]}x{img.shape[0]}")
            shown.append((img, (fx, fy)))
    preview(shown, os.path.join(SRC, "preview.png"))


if __name__ == "__main__":
    main()

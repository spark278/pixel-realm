"""Cuts the forest undergrowth sprite sheet from PixelLab into separate sprites and shows them next to
the hero and the trees.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\pixellab_undergrowth.py [--install]

Source: art_prototype/pixellab_world/undergrowth_src/sheet_*.png: 14 props in a 4x4 grid of 64x64 cells
(LAYOUT, row by row). Props poke past their cells, so they are cut by connected blobs, and each blob goes
to the cell under its centre (a pebble or a mushroom cap standing apart stays with its prop).
The first sheet (32x32 cells, 4 versions of a 128x128 sheet in one image) is in undergrowth_src_v1/: the
player chose the second one, but its mushrooms come out as tall as the hero's knee, so they are taken from the
first (FROM_V1), drawn small there; halving the big ones loses the fly agaric's spots.
Output: art_prototype/pixellab_world/undergrowth/ (sprites, catalog.png, scene.png). With --install the
sprites go to data/sprites/objects/<object>_<v>.png, enlarged per SCALE, and their sprite{} lines are printed
for data/sprites/sprites.lua.
"""
import glob
import os
import sys

import numpy as np
from PIL import Image
from scipy import ndimage

sys.path.insert(0, os.path.dirname(__file__))
from pixellab_objects import ROOT, SRC, TILE_W, TILE_H, blit, scale2x, trim

OUT = os.path.join(SRC, "undergrowth")
SHEETS = {"undergrowth_src": (256, 64), "undergrowth_src_v1": (128, 32)}  # folder -> (one version, one prop)
FROM_V1 = ("mushroom", "amanita")
LAYOUT = ["stump", "stump", "bush", "bush",
          "bush", "berry", "berry", "fern",
          "fern", "fern", "mushroom", "amanita",
          "mossrock", "mossrock"]
# Kinds enlarged with Scale2x (for the 32x32 sheet: stump, bush, berry, mossrock). This sheet is drawn big
# enough as it is.
SCALE = {}
OBJECT = {"berry": "berry_bush"}  # sheet name -> object id where they differ


def cut(sheet, size, cell, layout=LAYOUT):
    """{kind: [sprite, ...]} from every size x size version on the image, props in cell x cell squares."""
    labels, n = ndimage.label(sheet[:, :, 3] > 0, structure=np.ones((3, 3)))
    cells = {}
    for k, sl in enumerate(ndimage.find_objects(labels), 1):
        cy, cx = ndimage.center_of_mass(labels[sl] == k)
        key = (int((sl[0].start + cy) // cell), int((sl[1].start + cx) // cell))
        cells.setdefault(key, []).append(k)
    kinds = {}
    per_row = size // cell
    for (r, c), ks in sorted(cells.items(), key=lambda kv: (kv[0][0] // per_row, kv[0][1] // per_row, kv[0])):
        index = (r % per_row) * per_row + c % per_row
        if index >= len(layout):
            continue
        img = np.where(np.isin(labels, ks)[..., None], sheet, 0).astype(np.uint8)
        kinds.setdefault(layout[index], []).append(trim(img))
    return kinds


def foot(img):
    """Bottom centre of the opaque pixels, raised by an eighth of the width: a round thing touches the ground
    with an ellipse whose middle is above its lowest pixel."""
    xs = np.nonzero(img[-3:, :, 3].any(axis=0))[0]
    return int(round((xs.min() + xs.max()) / 2)), img.shape[0] - 2 - round(img.shape[1] / 8)


def hero():
    path = os.path.join(ROOT, "art_prototype", "pixellab_female", "src", "Idle", "rotations", "south.png")
    img = trim(np.array(Image.open(path).convert("RGBA")))
    return img, foot(img)


def tree(name):
    img = np.array(Image.open(os.path.join(ROOT, "data", "sprites", "objects", name + ".png")).convert("RGBA"))
    xs = np.nonzero(img[-4:, :, 3].any(axis=0))[0]
    return img, ((xs.min() + xs.max()) // 2, img.shape[0] - 3)


def ground_field(w, h, tile="forest_0"):
    t = np.array(Image.open(os.path.join(ROOT, "data", "sprites", "ground", tile + ".png")).convert("RGBA"))
    field = np.zeros((h, w, 4), np.uint8)
    field[..., 3] = 255
    r = (w + h) // TILE_H + 4
    for j in range(-r, r):
        for i in range(-r, r):
            x, y = w // 2 + (i - j) * TILE_W // 2 - TILE_W // 2, (i + j) * TILE_H // 2 - h
            x0, y0 = max(0, x), max(0, y)
            x1, y1 = min(w, x + TILE_W), min(h, y + TILE_H)
            if x1 > x0 and y1 > y0:
                blit(field[y0:y1, x0:x1], t[y0 - y:y1 - y, x0 - x:x1 - x], 0, 0)
    return field


def scene(kinds, scale):
    """Hero between an oak and a pine, one of each prop around them, on forest floor."""
    W, H = 330, 190
    field = ground_field(W, H)
    up = (lambda img: scale2x(img)) if scale == 2 else (lambda img: img)
    things = [(tree("tree_oak_0"), 70, 120), (tree("tree_pine_0"), 270, 116)]
    things.append((hero(), 165, 128))
    spots = {"stump": (120, 112), "bush": (215, 104), "berry": (35, 165), "fern": (125, 160),
             "mushroom": (190, 150), "amanita": (215, 168), "mossrock": (290, 168)}
    for kind, (x, y) in spots.items():
        img = up(kinds[kind][0])
        things.append(((img, foot(img)), x, y))
    for (img, (fx, fy)), x, y in sorted(things, key=lambda t: t[2]):
        h, w = img.shape[:2]
        x0, y0 = x - fx, y - fy
        cx0, cy0 = max(0, -x0), max(0, -y0)
        cx1, cy1 = min(w, W - x0), min(h, H - y0)
        blit(field[y0 + cy0:, x0 + cx0:], img[cy0:cy1, cx0:cx1], 0, 0)
    return field


def catalog(kinds):
    rows = list(kinds.items())
    cw = max(img.shape[1] for _, imgs in rows for img in imgs) + 6
    ch = max(img.shape[0] for _, imgs in rows for img in imgs) + 6
    cols = max(len(imgs) for _, imgs in rows)
    out = np.zeros((ch * len(rows), cw * cols, 4), np.uint8)
    out[...] = (40, 46, 38, 255)
    for r, (_, imgs) in enumerate(rows):
        for c, img in enumerate(imgs):
            h, w = img.shape[:2]
            blit(out, img, c * cw + (cw - w) // 2, r * ch + ch - 3 - h)
    return out


def install(kinds):
    out = os.path.join(ROOT, "data", "sprites", "objects")
    for kind, imgs in kinds.items():
        obj = OBJECT.get(kind, kind)
        for v, img in enumerate(imgs):
            if SCALE.get(kind) == 2:
                img = scale2x(img)
            fx, fy = foot(img)
            Image.fromarray(img).save(os.path.join(out, f"{obj}_{v}.png"))
            print(f'sprite{{ id = "{obj}_{v}", file = "objects/{obj}_{v}.png", foot = {{ {fx}, {fy} }} }}')


def main():
    os.makedirs(OUT, exist_ok=True)
    kinds = {}
    for folder, (size, cell) in SHEETS.items():
        for path in sorted(glob.glob(os.path.join(SRC, folder, "sheet_*.png"))):
            for kind, imgs in cut(np.array(Image.open(path).convert("RGBA")), size, cell).items():
                if (kind in FROM_V1) == (folder == "undergrowth_src_v1"):
                    kinds.setdefault(kind, []).extend(imgs)
    for kind, imgs in kinds.items():
        for v, img in enumerate(imgs):
            Image.fromarray(img).save(os.path.join(OUT, f"{kind}_{v}.png"))
        sizes = ", ".join(f"{i.shape[1]}x{i.shape[0]}" for i in imgs)
        print(f"{kind}: {len(imgs)} ({sizes})", file=sys.stderr)  # stdout is only the sprite{} lines
    cat = catalog(kinds)
    Image.fromarray(cat).resize((cat.shape[1] * 3, cat.shape[0] * 3), Image.NEAREST).save(os.path.join(OUT, "catalog.png"))
    if "--install" in sys.argv:
        install(kinds)
    a = scene(kinds, 1)
    Image.fromarray(a).resize((a.shape[1] * 3, a.shape[0] * 3), Image.NEAREST).save(os.path.join(OUT, "scene.png"))


if __name__ == "__main__":
    main()

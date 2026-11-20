"""Cuts the forest tree sheets from PixelLab into separate tree sprites, as drawn (no Scale2x: on a
256x256 canvas each tree gets a 128x128 cell and comes out twice the hero's height by itself).

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\pixellab_trees.py [--install]

Source: art_prototype/pixellab_world/trees_src/sheet_*.png, one prompt run per sheet: oak, pine, birch and a
young sapling in a 2x2 grid (LAYOUT). Output: art_prototype/pixellab_world/trees/ (sprites, preview.png:
the hero, the old Scale2x oak and pine, then the new trees, with undergrowth around). With --install the
sprites go to data/sprites/objects/<object>_<v>.png and their sprite{} lines are printed for sprites.lua.
"""
import glob
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(__file__))
from pixellab_objects import ROOT, SRC, blit, foot
from pixellab_undergrowth import cut, ground_field, hero, tree

OUT = os.path.join(SRC, "trees")
LAYOUT = ["oak", "pine", "birch", "sapling"]
# First variant number per kind: the old Scale2x oaks (tree_oak_0..3) and pines (tree_pine_0..2) stay until
# there are enough new ones to replace them; then set these to 0.
START = {"oak": 4, "pine": 3}


def load():
    kinds = {}
    for path in sorted(glob.glob(os.path.join(SRC, "trees_src", "sheet_*.png"))):
        for kind, imgs in cut(np.array(Image.open(path).convert("RGBA")), 256, 128, LAYOUT).items():
            kinds.setdefault(kind, []).extend(imgs)
    return kinds


def preview(kinds):
    W, H = 300 + sum(i.shape[1] + 10 for imgs in kinds.values() for i in imgs) + 50, 170
    field = ground_field(W, H)
    things = [(hero(), 30), (tree("tree_oak_0"), 110), (tree("tree_pine_0"), 210)]
    x = 300
    for kind in LAYOUT:
        for img in kinds.get(kind, []):
            things.append(((img, foot(img)), x + img.shape[1] // 2))
            x += img.shape[1] + 10
    things.append((hero(), x + 10))
    for (img, (fx, fy)), cx in things:
        blit(field, img, cx - fx, H - 14 - fy)
    field[:, 262:264] = (255, 255, 255, 255)  # old | new
    Image.fromarray(field).resize((W * 2, H * 2), Image.NEAREST).save(os.path.join(OUT, "preview.png"))


def main():
    os.makedirs(OUT, exist_ok=True)
    kinds = load()
    out = os.path.join(ROOT, "data", "sprites", "objects") if "--install" in sys.argv else OUT
    for kind, imgs in kinds.items():
        obj = "tree_" + kind
        for v, img in enumerate(imgs, START.get(kind, 0)):
            fx, fy = foot(img)
            Image.fromarray(img).save(os.path.join(out, f"{obj}_{v}.png"))
            print(f'sprite{{ id = "{obj}_{v}", file = "objects/{obj}_{v}.png", foot = {{ {fx}, {fy} }} }}')
        print(f"{kind}: " + ", ".join(f"{i.shape[1]}x{i.shape[0]}" for i in imgs), file=sys.stderr)
    preview(kinds)


if __name__ == "__main__":
    main()

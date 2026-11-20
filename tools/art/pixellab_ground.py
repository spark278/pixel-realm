"""Turns ground tiles generated in PixelLab into the game's flat 64x32 iso diamonds.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\pixellab_ground.py [--install]

PixelLab draws a tile as a thick block on a 64x64 canvas: a top face steeper than 2:1 (about 62x44),
side walls and a dark outline. Only the top face is taken: it is found by its corners, sampled into
the game's diamond (diamond_mask) a couple of pixels inside its edge, so the outline and the walls
stay out. Sources: art_prototype/pixellab_world/ground_src/<name>.zip. Without --install the tiles
and a 4x preview field go to art_prototype/pixellab_world/ground/; with it, into data/sprites/ground.
"""
import os
import sys
import zipfile
from io import BytesIO

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(__file__))
from ground import diamond_mask  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, "art_prototype", "pixellab_world", "ground_src")
TILE_W, TILE_H = 64, 32
INSET = 2  # source pixels left out along the face edge (outline, wall tops)
INSETS = {"forest_grass": 6}  # its face darkens towards the side corners

# Colour per tile name prefix: (brightness, saturation) factors. PixelLab's grass is far brighter
# and greener than the rest of the world.
TONE = {"grass": (0.74, 0.86)}

# Sources whose face is lit unevenly (darker edges, a bright band): tiled, they show a diamond grid.
EVEN_LIGHT = {"forest_grass", "sand_wave", "sand_with_minimal_grass", "sand_with_rock", "sand_with_sticks",
              "sand_with_trash"}

# Game sprite -> (source, mirrored, without flowers). Mirroring gives more variants from one source.
TILES = {
    "grass_0": ("flower_white_grass", False, True),
    "grass_4": ("flower_yellow_grass", False, True),
    "grass_5": ("flower_white_grass", True, True),
    "grass_1": ("flower_white_grass", False, False),
    "grass_2": ("flower_yellow_grass", False, False),
    "grass_3": ("grass_with_rocks", False, False),
    "forest_0": ("forest_grass", False, False),
    "forest_1": ("forest_grass", True, False),
    "forest_2": ("forest_grass", False, False),
    "forest_3": ("forest_grass", True, False),
    # sand_0..3 (plain sand) stay the painted ones of tools/art/ground.py: the player liked them better.
    "sand_4": ("sand_with_minimal_grass", False, False),
    "sand_5": ("sand_with_rock", False, False),
    "sand_6": ("sand_with_sticks", False, False),
    "sand_7": ("sand_with_trash", False, False),
}


def load_zip(path):
    with zipfile.ZipFile(path) as z:
        name = next(n for n in z.namelist() if n.endswith(".png"))
        return np.array(Image.open(BytesIO(z.read(name))).convert("RGBA"))


def top_face(img):
    """Top, left and bottom corner rows of the block's top face (x spans the opaque width)."""
    a = img[:, :, 3] > 0
    xs = np.nonzero(a.any(axis=0))[0]
    x0, x1 = xs.min(), xs.max()
    y_side = int(np.nonzero(a[:, x0])[0].min())  # first row reaching the left edge: the left corner
    mid = (x0 + x1) // 2
    y_top = int(np.nonzero(a[:, mid - 1:mid + 2].any(axis=1))[0].min())
    return x0, x1, y_top, y_side


def flat_tile(img, inset=INSET):
    x0, x1, y_top, y_side = top_face(img)
    cx, cy = (x0 + x1 + 1) / 2, y_side + 0.5
    half_w, half_h = (x1 + 1 - x0) / 2 - inset, (y_side - y_top) - inset
    out = np.zeros((TILE_H, TILE_W, 4), np.uint8)
    mask = diamond_mask(TILE_W, TILE_H)
    for y, x in zip(*np.nonzero(mask)):
        dx, dy = (x + 0.5 - TILE_W / 2) / (TILE_W / 2), (y + 0.5 - TILE_H / 2) / (TILE_H / 2)
        sx, sy = int(cx + dx * half_w), int(cy + dy * half_h)
        out[y, x] = img[sy, sx]
        out[y, x, 3] = 255
    return out


def base_mask(tile):
    """Pixels of the ground itself: on sand, warm and bright ones (not the rocks, sticks or grass on it)."""
    alpha = tile[:, :, 3] > 0
    r, g, b = (tile[:, :, i].astype(int) for i in range(3))
    sandy = (r - b > 40) & (r - g >= 10) & (r - g <= 70) & (r + g + b > 330)
    return alpha & sandy if sandy.sum() > alpha.sum() // 2 else alpha


def even_light(tile, radius=6):
    """Takes out the slow change of brightness across the tile: every ground pixel moves to the ground colour
    whose brightness is its own minus (local average - tile average). Small detail stays, the grid goes;
    things lying on the ground are left as they are."""
    base = base_mask(tile)
    rgb = tile[:, :, :3].astype(float)
    lum = rgb @ [0.3, 0.59, 0.11]
    k = 2 * radius + 1
    pad = lambda a: np.pad(a, radius, mode="wrap")  # the neighbours of a tile are the same tiles
    ones = np.lib.stride_tricks.sliding_window_view(pad(base.astype(float)), (k, k)).sum(axis=(2, 3))
    sums = np.lib.stride_tricks.sliding_window_view(pad(lum * base), (k, k)).sum(axis=(2, 3))
    local = sums / np.maximum(ones, 1)
    target = lum - (local - lum[base].mean())
    colours = np.unique(tile[base][:, :3], axis=0)
    clum = colours.astype(float) @ [0.3, 0.59, 0.11]
    out = tile.copy()
    for y, x in zip(*np.nonzero(base)):
        out[y, x, :3] = colours[np.argmin(np.abs(clum - target[y, x]))]
    return out


def drop_flowers(tile):
    """Flowers are the pixels far from the grass greens: each takes the median of nearby green pixels."""
    rgb = tile[:, :, :3].astype(int)
    alpha = tile[:, :, 3] > 0
    green = alpha & (rgb[:, :, 1] > rgb[:, :, 0] + 20) & (rgb[:, :, 1] > rgb[:, :, 2] + 20)
    out = tile.copy()
    h, w = alpha.shape
    for y, x in zip(*np.nonzero(alpha & ~green)):
        for r in range(1, 6):
            ys, xs = slice(max(0, y - r), y + r + 1), slice(max(0, x - r), x + r + 1)
            near = rgb[ys, xs][green[ys, xs]]
            if len(near) >= 3:
                out[y, x, :3] = near[np.argsort(near.sum(axis=1))[len(near) // 2]]
                break
    return out


def make_tiles():
    sources = {}
    tiles = {}
    for name, (src, mirror, no_flowers) in TILES.items():
        if src not in sources:
            sources[src] = flat_tile(load_zip(os.path.join(SRC, src + ".zip")), INSETS.get(src, INSET))
            if src in EVEN_LIGHT:
                sources[src] = even_light(sources[src])
        t = sources[src]
        if no_flowers:
            t = drop_flowers(t)
        if mirror:
            t = t[:, ::-1].copy()
        tone = TONE.get(name.rsplit("_", 1)[0])
        if tone:
            t = toned(t, *tone)
        tiles[name] = t
    return tiles


def toned(tile, value, saturation):
    """The tile darker (value) and greyer (saturation), in HSV, keeping its hues."""
    hsv = np.array(Image.fromarray(tile[..., :3]).convert("HSV")).astype(float)
    hsv[..., 1] *= saturation
    hsv[..., 2] *= value
    out = tile.copy()
    out[..., :3] = np.array(Image.fromarray(np.clip(hsv, 0, 255).astype(np.uint8), "HSV").convert("RGB"))
    return out


def blit(dst, src, x, y):
    h, w = src.shape[:2]
    ys, xs = slice(max(0, y), min(dst.shape[0], y + h)), slice(max(0, x), min(dst.shape[1], x + w))
    if ys.start >= ys.stop or xs.start >= xs.stop:
        return
    part = src[ys.start - y:ys.stop - y, xs.start - x:xs.stop - x]
    region = dst[ys, xs]
    region[:] = np.where(part[:, :, 3:4] > 0, part, region)


def preview(tiles, path):
    """Three fields side by side (grass, forest, sand), decor mixed in like the game does."""
    groups = [["grass_0", "grass_4", "grass_5"] * 3 + ["grass_1", "grass_2", "grass_3"],
              ["forest_0", "forest_1", "forest_2", "forest_3"],
              ["sand_0", "sand_1", "sand_2", "sand_3"] * 2 + ["sand_4", "sand_5", "sand_6", "sand_7"]]
    W, H = 220, 140
    field = np.zeros((H, W * 3, 4), np.uint8)
    for g, names in enumerate(groups):
        part = np.zeros((H, W, 4), np.uint8)
        for j in range(-10, 14):
            for i in range(-10, 14):
                x, y = W // 2 + (i - j) * TILE_W // 2 - TILE_W // 2, (i + j) * TILE_H // 2 - 60
                blit(part, tiles[names[(i * 7 + j * 13) % len(names)]], x, y)
        field[:, g * W:(g + 1) * W] = part
    Image.fromarray(field).resize((W * 3 * 4, H * 4), Image.NEAREST).save(path)


def main():
    install = "--install" in sys.argv
    tiles = make_tiles()
    proto = os.path.join(ROOT, "art_prototype", "pixellab_world", "ground")
    os.makedirs(proto, exist_ok=True)
    out_dir = os.path.join(ROOT, "data", "sprites", "ground") if install else proto
    for name, t in tiles.items():
        Image.fromarray(t).save(os.path.join(out_dir, name + ".png"))
    # The plain sand in the preview is the game's own (not made here).
    plain = {f"sand_{v}": np.array(Image.open(os.path.join(ROOT, "data", "sprites", "ground", f"sand_{v}.png")).convert("RGBA"))
             for v in range(4)}
    preview({**tiles, **plain}, os.path.join(proto, "preview.png"))
    print(f"{len(tiles)} tiles -> {out_dir}")


if __name__ == "__main__":
    main()

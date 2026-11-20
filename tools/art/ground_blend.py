"""Edge overlays for ground transitions: a ground reaching a little onto the neighbouring tile of a
lower `blend` (grounds.lua), with a ragged edge, so grass meets sand along an uneven line instead of
the diamond's straight side.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\ground_blend.py [--install]

For every ground in BLEND: <ground>_edge_<d>_<v>.png, 64x32 like a tile, drawn ON the lower tile:
its own texture (its first plain tile) where it reaches in, transparent elsewhere. d is the side of
the lower tile the higher ground lies on (WorldRenderer::EDGE_DIRS): 0..3 the four sides
((+1,0) lower right, (0,+1) lower left, (-1,0) upper left, (0,-1) upper right), 4..7 the corners
((+1,+1) bottom, (-1,+1) left, (-1,-1) top, (+1,-1) right). v: VARIANTS shapes per side. The
reach is the same at the diamond's corners in every shape, so the edges of neighbouring tiles join.
Without --install the overlays and a preview go to art_prototype/ground_blend/.
"""
import math
import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", ".."))
GROUND = os.path.join(ROOT, "data", "sprites", "ground")
W, H = 64, 32
VARIANTS = 3
REACH = 0.16       # how far (in tiles) a ground reaches onto its neighbour at the diamond's corners
WOBBLE = 0.13      # how much more (or less) in between
RIM = 0.8          # the overlay's edge pixels this much darker: a hint of the higher ground's lip
BLEND = ["sand", "rocky", "grass", "forest"]  # water reaches onto nothing
# Sides as (which world coordinate, towards 1 or 0), corners as (x, y) of the corner in the tile.
SIDES = [("x", 1), ("y", 1), ("x", 0), ("y", 0)]
CORNERS = [(1, 1), (0, 1), (0, 0), (1, 0)]


def tile_coords():
    """World coordinates (0..1 across the tile) of every pixel's centre."""
    py, px = np.mgrid[0:H, 0:W]
    sx, sy = px - W / 2 + 0.5, py + 0.5
    return (sx / (W / 2) + sy / (H / 2)) / 2, (sy / (H / 2) - sx / (W / 2)) / 2


def wobble(t, rng):
    """Smooth ragged offset along an edge (t in 0..1), zero at both ends."""
    out = np.zeros_like(t)
    for k in (2, 3, 5, 7):
        out += rng.uniform(-1, 1) / k ** 0.6 * np.sin(math.pi * k * t + rng.uniform(0, 2 * math.pi))
    out /= 1.6
    return out * np.sin(math.pi * np.clip(t, 0, 1))


def mask(d, v):
    wx, wy = tile_coords()
    rng = np.random.default_rng(1000 + d * 17 + v)
    if d < 4:
        axis, to = SIDES[d]
        across, along = (wx, wy) if axis == "x" else (wy, wx)
        dist = 1 - across if to == 1 else across
        reach = REACH + WOBBLE * wobble(np.clip(along, 0, 1), rng)
    else:
        cx, cy = CORNERS[d - 4]
        dx, dy = np.abs(wx - cx), np.abs(wy - cy)
        dist = np.hypot(dx, dy)
        angle = np.arctan2(dy, dx) / (math.pi / 2)  # 0..1 from one side of the corner to the other
        reach = REACH * 1.25 + WOBBLE * 0.6 * wobble(angle, rng)
    return dist < reach


def overlay(texture, m):
    """The texture where the mask is, inside the diamond as the tile draws it (its own alpha: a
    narrower diamond would leave the lower tile's border pixels showing as a dotted line)."""
    inside = texture[..., 3] > 0
    m = m & inside
    out = np.zeros((H, W, 4), np.uint8)
    out[m] = texture[m]
    # The edge facing the lower ground (not the tile's own sides) a little darker.
    edge = np.zeros_like(m)
    for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
        shifted = np.roll(m, (dy, dx), (0, 1))
        inner = np.roll(inside, (dy, dx), (0, 1))
        edge |= m & ~shifted & inner
    out[edge, :3] = (out[edge, :3] * RIM).astype(np.uint8)
    return out


def main():
    install = "--install" in sys.argv
    out_dir = GROUND if install else os.path.join(ROOT, "art_prototype", "ground_blend")
    os.makedirs(out_dir, exist_ok=True)
    count = 0
    for g in BLEND:
        texture = np.array(Image.open(os.path.join(GROUND, f"{g}_0.png")).convert("RGBA"))
        for d in range(8):
            for v in range(VARIANTS):
                Image.fromarray(overlay(texture, mask(d, v))).save(os.path.join(out_dir, f"{g}_edge_{d}_{v}.png"))
                count += 1
    print(f"{count} overlays -> {out_dir}")


if __name__ == "__main__":
    main()

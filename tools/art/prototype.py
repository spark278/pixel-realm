"""Art-scale prototype: the same ComfyUI concepts repainted at two sizes, animated by the rig,
composed into a test scene so the scale can be chosen before the whole game is redrawn.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\prototype.py <concepts dir> <out dir>

Writes for each size: scene_<size>.png (as a 1920x1080 screen would show it), hero_walk_<size>.gif,
hero_frames_<size>.png.
"""
import os
import sys
from types import SimpleNamespace

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import ai_art  # noqa: E402
from ground import grass_tile  # noqa: E402
from rig import Rig  # noqa: E402

VIEW_W, VIEW_H, SCREEN_ZOOM = 960, 540, 2  # what a 1920x1080 screen shows at zoom 2

SIZES = {
    # hero height, tile size, tree height, rock width, bush width
    "64": dict(hero=64, tile=(64, 32), tree=136, rock=44, bush=40),
    "112": dict(hero=112, tile=(128, 64), tree=240, rock=76, bush=68),
}


def repaint_to_height(raw, height, colors=32, outline=True):
    """Cut out the subject, then repaint it so its height becomes `height` game pixels."""
    cut = ai_art.remove_background(raw.convert("RGBA").copy(), tolerance=60)
    a = np.array(cut)
    ys, xs = np.nonzero(a[..., 3] > 0)
    a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    grid = max(1, round(a.shape[0] / height))
    args = SimpleNamespace(pixel=grid, colors=colors, despeckle=2, remove_bg=False, outline=outline)
    out = np.array(ai_art.pixelize(Image.fromarray(a, "RGBA"), args))
    ys, xs = np.nonzero(out[..., 3] > 0)
    return out[ys.min():ys.max() + 1, xs.min():xs.max() + 1]


def auto_rig(sprite):
    """Finds head, shoulders, hips and the torso columns from the silhouette of a front-view figure."""
    op = sprite[..., 3] > 0
    h, w = op.shape
    rows = [np.nonzero(op[y])[0] for y in range(h)]

    def runs(y):
        xs = rows[y]
        if len(xs) == 0:
            return []
        out, start = [], xs[0]
        for a, b in zip(xs, xs[1:]):
            if b != a + 1:
                out.append((start, a))
                start = b
        out.append((start, xs[-1]))
        return out

    head_bottom = int(h * 0.24)
    # The narrowest row between 15% and 30% of the height is the neck.
    neck = min(range(int(h * 0.15), int(h * 0.30)), key=lambda y: len(rows[y]) or 999)
    head_bottom = neck + 1
    shoulder = head_bottom + max(1, int(h * 0.03))
    hip = int(h * 0.56)
    # At the waist the arms should be separate runs left and right of the torso.
    waist = int(h * 0.45)
    r = runs(waist)
    if len(r) >= 3:
        mid = max(r, key=lambda run: (run[1] - run[0]) - abs((run[0] + run[1]) / 2 - w / 2))
        tl, tr = mid
    else:
        tl, tr = int(w * 0.3), int(w * 0.7)
    cx = (tl + tr + 1) // 2
    return dict(head_bottom=head_bottom, shoulder_y=shoulder, hip_y=hip, torso_left=int(tl), torso_right=int(tr), center_x=int(cx))


def shadow(w, h):
    s = np.zeros((h, w, 4), np.uint8)
    ys, xs = np.mgrid[0:h, 0:w]
    m = ((xs + 0.5 - w / 2) / (w / 2)) ** 2 + ((ys + 0.5 - h / 2) / (h / 2)) ** 2 <= 1
    s[m] = (0, 0, 0, 80)
    return s


def blit(dst, src, x, y):
    """Alpha-over at integer position (x, y) = top-left."""
    h, w = src.shape[:2]
    x0, y0 = max(0, x), max(0, y)
    x1, y1 = min(dst.shape[1], x + w), min(dst.shape[0], y + h)
    if x0 >= x1 or y0 >= y1:
        return
    s = src[y0 - y:y1 - y, x0 - x:x1 - x].astype(np.float32)
    d = dst[y0:y1, x0:x1].astype(np.float32)
    a = s[..., 3:4] / 255
    d[..., :3] = s[..., :3] * a + d[..., :3] * (1 - a)
    d[..., 3:4] = np.maximum(d[..., 3:4], s[..., 3:4])
    dst[y0:y1, x0:x1] = d.astype(np.uint8)


def compose(cfg, hero_frame, objects):
    tw, th = cfg["tile"]
    view = np.zeros((VIEW_H, VIEW_W, 4), np.uint8)
    view[..., 3] = 255
    tiles = [grass_tile(tw, th, v) for v in range(4)]
    cam_x, cam_y = VIEW_W // 2, VIEW_H // 2 - th * 2

    def to_view(i, j):  # top corner of tile (i, j)
        return cam_x + (i - j) * tw // 2, cam_y + (i + j) * th // 2 - VIEW_H // 2

    span = VIEW_W // tw + VIEW_H // th + 4
    for j in range(-span, span):
        for i in range(-span, span):
            x, y = to_view(i, j)
            if -tw < x < VIEW_W + tw and -th < y < VIEW_H + th:
                v = (i * 7 + j * 13) % 9
                blit(view, tiles[v if v < 4 else 0], x - tw // 2, y)

    # Objects on tiles plus the hero, back to front.
    drawables = []
    for (i, j), img in objects:
        x, y = to_view(i, j)
        drawables.append((i + j, img, x, y + th // 2))
    hx, hy = to_view(0, 0)
    drawables.append((0.5, hero_frame, hx, hy + th // 2))
    drawables.sort(key=lambda d: d[0])
    for _, img, fx, fy in drawables:
        sw = max(8, img.shape[1] * 3 // 4)
        blit(view, shadow(sw, max(4, sw // 3)), fx - sw // 2, fy - max(4, sw // 3) // 2)
        blit(view, img, fx - img.shape[1] // 2, fy - img.shape[0] + 2)
    return view


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    src, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    pick = lambda name: Image.open(os.path.join(src, name))
    for size, cfg in SIZES.items():
        hero = repaint_to_height(pick(os.environ.get("HERO", "hero_1_raw.png")), cfg["hero"])
        rig_cfg = auto_rig(hero)
        print(size, "hero", hero.shape[1], "x", hero.shape[0], rig_cfg)
        rig = Rig(hero, **rig_cfg)
        k = cfg["hero"] / 64
        walk = rig.walk(frames=8, lift=max(2, round(3 * k)), bob=max(1, round(k)), arm_swing=max(1, round(2 * k)))
        tree = repaint_to_height(pick(os.environ.get("TREE", "tree_1_raw.png")), cfg["tree"])
        rock = repaint_to_height(pick(os.environ.get("ROCK", "rock_1_raw.png")), cfg["rock"] * 2 // 3)
        bush = repaint_to_height(pick(os.environ.get("BUSH", "bush_1_raw.png")), cfg["bush"] * 2 // 3)
        objects = [((-2, -3), tree), ((3, -2), tree), ((-4, 1), tree), ((2, 2), rock), ((-1, 3), bush),
                   ((4, 1), bush), ((-3, -1), rock), ((5, -4), tree), ((-6, -2), bush)]
        scene = compose(cfg, walk[2], objects)
        Image.fromarray(scene).resize((VIEW_W * SCREEN_ZOOM, VIEW_H * SCREEN_ZOOM), Image.NEAREST).save(
            os.path.join(out, f"scene_{size}.png"))
        # Animation previews on a grass-coloured backdrop, big enough to judge every pixel.
        z = 4 if size == "64" else 3
        frames = []
        for f in walk + rig.idle():
            bg = np.zeros_like(f)
            bg[...] = (92, 156, 64, 255)
            blit(bg, f, 0, 0)
            frames.append(Image.fromarray(bg).resize((bg.shape[1] * z, bg.shape[0] * z), Image.NEAREST).convert("RGB"))
        frames[0].save(os.path.join(out, f"hero_walk_{size}.gif"), save_all=True, append_images=frames[1:8], duration=110, loop=0)
        strip = Image.new("RGB", (sum(fr.width for fr in frames[:8]), frames[0].height))
        x = 0
        for fr in frames[:8]:
            strip.paste(fr, (x, 0))
            x += fr.width
        strip.save(os.path.join(out, f"hero_frames_{size}.png"))
        Image.fromarray(hero).save(os.path.join(out, f"hero_{size}.png"))
    print("done:", out)


if __name__ == "__main__":
    main()

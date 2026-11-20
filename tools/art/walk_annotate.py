"""Proposes WALK["female"][view] entries for the walk frames of a view (south, back, north: by
scanning rows; side: from synth_walk.py's masks) and draws the part maps they give over the frames
(near arm red, far arm blue, near leg yellow, far leg green) to check them by eye before pasting.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\walk_annotate.py <view> [overlay.png]
"""
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
import numpy as np
from PIL import Image

import pixellab_hero as ph
import synth_walk as sw

ROOT = os.path.join(ph.ROOT, "art_prototype", "pixellab_female")
view = sys.argv[1]
rot = ph.VIEWS[view]
reg = ph.REGIONS["female"][view]
idle = np.array(Image.open(f"{ROOT}/src/Idle/rotations/{rot}.png").convert("RGBA"))
folder = f"{ROOT}/walk_synth" if view in ("north", "side") else f"{ROOT}/walk_src"
im = Image.open(f"{folder}/Idle_walking-6-frames_{rot}.gif")
legs_from = reg["shape"]["legs_from"]
if view == "side":
    sw.SRC = f"{ROOT}/src/Idle/rotations"
    sw.east()


def runs(xs):
    out, start = [], None
    for i, x in enumerate(xs):
        if start is None:
            start = x
        if i + 1 == len(xs) or xs[i + 1] != x + 1:
            out.append((start, x))
            start = None
    return out


def kind(p):
    if p[3] < 128:
        return "."
    return "#" if int(p[0]) + int(p[1]) + int(p[2]) < 120 else "s"


def arm_bound(row, left, y):
    """How far the arm on one side reaches in a row: from the silhouette edge through the arm's
    line, its skin, up to and with the next line (or up to a gap)."""
    xs = list(range(64)) if left else list(range(63, -1, -1))
    k = [kind(row[x]) for x in xs]
    i = next((i for i, c in enumerate(k) if c != "."), None)
    if i is None:
        return None
    if y >= legs_from:  # below the hips a hand is what sticks out past the legs' outer edge
        if (xs[i] >= LEG_EDGE[0]) if left else (xs[i] <= LEG_EDGE[1]):
            return None
        j = i
        while j < 64 and k[j] != ".":
            j += 1
        if j < 64 and j - i <= 7 and any(c != "." for c in k[j:]):
            return xs[j - 1]
    j = i
    while j < 64 and k[j] == "#":
        j += 1
    while j < 64 and k[j] == "s" and kind(row[xs[j]]) == "s" and is_skin(row[xs[j]]):
        j += 1
    b = xs[j] if j < 64 and k[j] == "#" else xs[j - 1]
    if y >= legs_from and abs(b - xs[i]) > 6:
        return None
    return b


def is_skin(p):
    r, g, b = int(p[0]), int(p[1]), int(p[2])
    return r - b > 40


def split_x(row, centre):
    """The column between the legs nearest the middle: a gap or a line with skin on both sides."""
    best = None
    for x in range(centre - 6, centre + 7):
        if kind(row[x]) in ".#" and any(kind(row[x - d]) == "s" for d in (1, 2, 3)) and any(kind(row[x + d]) == "s" for d in (1, 2, 3)):
            if best is None or abs(x - centre) < abs(best - centre):
                best = x
    return best


def compress(rows_):
    """[(y, value)] -> [(y0, y1, *value)] for runs of equal values."""
    out = []
    for y, v in rows_:
        if out and out[-1][1] == y - 1 and out[-1][2:] == v:
            out[-1] = (out[-1][0], y, *v)
        else:
            out.append((y, y, *v))
    return out


def torso_shift(crop):
    """How far the top's band moved sideways against the idle sprite."""
    def centre(a):
        m = (a[24:30, ..., 2].astype(int) - a[24:30, ..., 0].astype(int) > 10) & (a[24:30, ..., 3] > 127)
        return np.argwhere(m)[:, 1].mean() if m.any() else 0
    return int(round(centre(crop) - centre(idle)))


specs = []
overlays = []
for f in range(im.n_frames):
    im.seek(f)
    frame = np.array(im.convert("RGBA"))
    ox, oy = ph.line_up(idle, frame)
    crop = np.zeros((72, 64, 4), np.uint8)
    part = frame[oy:oy + 72, ox:ox + 64]
    crop[:part.shape[0]] = part
    crop = crop[:64]
    if view == "side":
        p = sw.PARTS[f]
        arm = [(y, (min(np.nonzero(p["arm"][y])[0]), max(np.nonzero(p["arm"][y])[0]))) for y in range(64) if p["arm"][y].any()]
        left = compress(arm)
        right = []
        split = []
        for y in range(legs_from, 64):
            n, fa = np.nonzero(p["near_leg"][y])[0], np.nonzero(p["far_leg"][y])[0]
            if len(n) and len(fa):
                split.append((y, int((n.mean() + fa.mean()) / 2)))
        # leg_l is the near one: what lies left of the split. Keep the points few.
        split = [s for i, s in enumerate(split) if i == 0 or i == len(split) - 1 or s[1] != split[i - 1][1]] or [(legs_from, 33)]
    else:
        left, right = [], []
        solid_ = crop[..., 3] > 127
        edges = [np.nonzero(solid_[y])[0] for y in range(47, 60) if solid_[y].any()]
        LEG_EDGE = (min(e.min() for e in edges), max(e.max() for e in edges))
        ended = [False, False]  # below the hips, a row without the hand ends the arm
        for y in range(21, 47):
            for side, out_ in ((0, left), (1, right)):
                a = None if ended[side] else arm_bound(crop[y], side == 0, y)
                if a is None and y >= legs_from:
                    ended[side] = True
                if a is not None:
                    out_.append((y, (a,)))
        left, right = compress(left), compress(right)
        centre = (reg["shape"]["left"] + reg["shape"]["right"]) // 2 + 1
        pts_ = []
        for y in range(legs_from, 60):
            x = split_x(crop[y], centre)
            if x is not None:
                pts_.append((y, x))
        split = [s for i, s in enumerate(pts_) if i == 0 or s[1] != pts_[i - 1][1]] or [(legs_from, centre)]
    dx = torso_shift(crop)
    spec = {"left": left, "right": right, "split": split, "torso": (reg["shape"]["left"] + dx, reg["shape"]["right"] + dx)}
    specs.append(spec)

    # Overlay: near arm red, far arm blue, near leg yellow, far leg green.
    centre_of = lambda part: np.argwhere(ph.part_map(reg) == part)[:, 1].mean() if (ph.part_map(reg) == part).any() else 99  # noqa: E731
    left_arm, right_arm = sorted((ph.NEAR_ARM, ph.FAR_ARM), key=centre_of)
    r = dict(reg)
    r["parts"] = ph.walk_parts(reg, spec, left_arm, right_arm)
    pm = ph.part_map(r)[ph.PAD:ph.PAD + 64, ph.PAD:ph.PAD + 64]
    col = {ph.NEAR_ARM: (255, 0, 0), ph.FAR_ARM: (0, 80, 255), ph.NEAR_LEG: (255, 220, 0), ph.FAR_LEG: (0, 200, 0)}
    o = crop[..., :3].astype(float)
    solid = crop[..., 3] > 127
    for p_, c in col.items():
        m = (pm == p_) & solid
        o[m] = o[m] * 0.45 + np.array(c) * 0.55
    o[~solid] = (60, 60, 60)
    overlays.append(Image.fromarray(o.astype(np.uint8)).resize((64 * 6, 64 * 6), Image.NEAREST))

print(f'    "{view}": [')
for s in specs:
    print(f'        {{"left": {s["left"]}, "right": {s["right"]},\n         "split": {s["split"]}, "torso": {s["torso"]}}},')
print("    ],")
if len(sys.argv) > 2:
    sheet = Image.new("RGB", (64 * 6 * len(overlays), 64 * 6))
    for i, o in enumerate(overlays):
        sheet.paste(o, (i * 64 * 6, 0))
    sheet.save(sys.argv[2])

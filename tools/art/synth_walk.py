"""Walk GIFs for the rotations PixelLab did not animate, made from the character's own pixels.

north: the north idle sprite above the hips; the legs (and how far each hand rises) from the
       south walk, mirrored (from behind the legs step the same way on screen).
east:  the east idle sprite (a profile); thigh, shin and arm turn about the hip, knee and
       shoulder (RotSprite-like: Scale2x three times, then rotated, then sampled back); the far
       leg is a darker copy behind the body (the far arm stays hidden). west mirrors east.
Each GIF is 96x96, 6 frames, 200 ms, like PixelLab's "Animate".

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\synth_walk.py art_prototype\\pixellab_female\\src\\Idle\\rotations art_prototype\\pixellab_female\\walk_src art_prototype\\pixellab_female\\walk_synth
"""
import math
import os
import sys

import numpy as np
from PIL import Image

SRC = WALK = OUT = ""  # the export's Idle/rotations folder, the one with PixelLab's walk GIFs, the output
FRAMES, BIG, AT = 6, 96, 16  # the 64x64 sprite sits at (16, 16) of a 96x96 frame


def idle(rot):
    return np.array(Image.open(os.path.join(SRC, rot + ".png")).convert("RGBA"))


def gif_frames(rot):
    im = Image.open(os.path.join(WALK, f"Idle_walking-6-frames_{rot}.gif"))
    out = []
    for i in range(im.n_frames):
        im.seek(i)
        out.append(np.array(im.convert("RGBA")))
    return out


def save_gif(frames, path):
    cols = {}
    for f in frames:
        for c in map(tuple, f[f[..., 3] > 127][:, :3]):
            cols.setdefault(c, len(cols) + 1)
    assert len(cols) < 256, len(cols)
    pal = [0, 0, 0] + [v for c in cols for v in c]
    ims = []
    for f in frames:
        idx = np.zeros(f.shape[:2], np.uint8)
        m = f[..., 3] > 127
        idx[m] = [cols[tuple(c)] for c in f[m][:, :3]]
        im = Image.fromarray(idx, "P")
        im.putpalette(pal + [0] * (768 - len(pal)))
        ims.append(im)
    ims[0].save(path, save_all=True, append_images=ims[1:], duration=200, loop=0, transparency=0, disposal=2)


def place(sprite, dx=0, dy=0):
    f = np.zeros((BIG, BIG, 4), np.uint8)
    f[AT + dy:AT + dy + 64, AT + dx:AT + dx + 64] = sprite[:64 - max(dy, 0) if dy > 0 else 64]
    return f


def head_offset(ref, frame):
    """(ox, oy) of the 64x64 window of `frame` whose head matches `ref` (as line_up)."""
    head = ref[:22]
    a = head[..., 3] > 127
    best = None
    for oy in range(BIG - 64 + 1):
        for ox in range(BIG - 64 + 1):
            b = frame[oy:oy + 22, ox:ox + 64, 3] > 127
            score = (a != b).sum()
            if best is None or score < best[0]:
                best = (score, ox, oy)
    return best[1:]


# ------------------------------------------------------------------ north
def north():
    s_idle, n_idle = idle("south"), idle("north")
    out = []
    for f in gif_frames("south"):
        ox, oy = head_offset(s_idle, f)
        crop = np.zeros((64 + 8, 64, 4), np.uint8)
        part = f[oy:oy + 72, ox:ox + 64]
        crop[:part.shape[0]] = part
        mirrored = crop[:, ::-1]
        mirrored = np.roll(mirrored, -1, axis=1)  # x -> 62 - x: the legs keep their place
        sprite = np.zeros((72, 64, 4), np.uint8)
        sprite[:64] = n_idle
        sprite[44:] = 0
        legs = mirrored.copy()
        legs[:44] = 0
        legs[44:47, :23] = 0   # the hands' last rows
        legs[44:47, 41:] = 0
        # Each hand rises as far as the south walk's (mirrored) one does: the forearm from row 31
        # down moves up.
        for x0, x1 in ((15, 24), (40, 49)):
            lowest = lambda img: max((y for y in range(36, 50) if (img[y, x0:x1, 3] > 127).any()), default=0)  # noqa: E731
            rise = lowest(n_idle) - lowest(mirrored)
            if rise > 0:
                arm = sprite[31:44, x0:x1].copy()
                sprite[31:44, x0:x1] = 0
                sprite[31 - rise:44 - rise, x0:x1] = np.where(arm[..., 3:4] > 0, arm, sprite[31 - rise:44 - rise, x0:x1])
        m = legs[..., 3] > 127
        sprite[m] = legs[m]
        frame = np.zeros((BIG, BIG, 4), np.uint8)
        frame[oy:oy + 72, ox:ox + 64] = np.where(sprite[..., 3:4] > 0, sprite, frame[oy:oy + 72, ox:ox + 64])
        out.append(frame[:BIG])
    return out


# ------------------------------------------------------------------ east
def scale2x(a):
    h, w = a.shape[:2]
    p = np.pad(a, ((1, 1), (1, 1), (0, 0)), mode="edge")
    B, D, E, F, H_ = p[:-2, 1:-1], p[1:-1, :-2], p[1:-1, 1:-1], p[1:-1, 2:], p[2:, 1:-1]
    eq = lambda u, v: np.all(u == v, axis=2)[..., None]  # noqa: E731
    e0 = np.where(eq(D, B) & ~eq(D, H_) & ~eq(B, F), D, E)
    e1 = np.where(eq(B, F) & ~eq(B, D) & ~eq(F, H_), F, E)
    e2 = np.where(eq(D, H_) & ~eq(D, B) & ~eq(H_, F), D, E)
    e3 = np.where(eq(H_, F) & ~eq(D, H_) & ~eq(B, F), F, E)
    out = np.zeros((h * 2, w * 2, a.shape[2]), a.dtype)
    out[0::2, 0::2], out[0::2, 1::2], out[1::2, 0::2], out[1::2, 1::2] = e0, e1, e2, e3
    return out


def rotated(img, pivot, angle, to=None):
    """img turned by `angle` degrees about pivot (x, y), the pivot then moved to `to`; positive
    angles swing what hangs below the pivot forward (to the right)."""
    up = scale2x(scale2x(scale2x(img)))
    k = 8
    to = to or pivot
    t = math.radians(angle)
    c, s = math.cos(t), math.sin(t)
    h, w = img.shape[:2]
    ys, xs = np.mgrid[0:h, 0:w]
    dx, dy = xs + 0.5 - to[0], ys + 0.5 - to[1]
    # forward map v -> (vx c + vy s, -vx s + vy c); invert it
    sx, sy = dx * c - dy * s + pivot[0], dx * s + dy * c + pivot[1]
    ix, iy = np.floor(sx * k).astype(int), np.floor(sy * k).astype(int)
    ok = (ix >= 0) & (iy >= 0) & (ix < w * k) & (iy < h * k)
    out = np.zeros_like(img)
    out[ok] = up[iy[ok], ix[ok]]
    return out


def turn_point(p, pivot, angle, to=None):
    to = to or pivot
    t = math.radians(angle)
    vx, vy = p[0] - pivot[0], p[1] - pivot[1]
    return (to[0] + vx * math.cos(t) + vy * math.sin(t), to[1] - vx * math.sin(t) + vy * math.cos(t))


def lum(c):
    return 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2]


def darker(img, ref):
    """Every colour swapped for a darker one of the sprite's own palette (`ref`) of a like hue."""
    import colorsys
    pal = {tuple(c) for c in ref[ref[..., 3] > 127][:, :3]}
    hue = {c: colorsys.rgb_to_hsv(*(v / 255 for v in c)) for c in pal}
    out = img.copy()
    m = img[..., 3] > 127
    cache = {}
    for y, x in zip(*np.nonzero(m)):
        c = tuple(int(v) for v in img[y, x, :3])
        if c not in cache:
            want = lum(c) * 0.72
            h = colorsys.rgb_to_hsv(*(v / 255 for v in c))
            cands = [p for p in pal if lum(p) < lum(c) and abs(hue[p][0] - h[0]) < 0.06 and abs(hue[p][1] - h[1]) < 0.3]
            cache[c] = min(cands, key=lambda p: abs(lum(p) - want)) if cands and lum(c) > 60 else c
        out[y, x, :3] = cache[c]
    return out


def over(dst, src):
    m = src[..., 3] > 127
    dst[m] = src[m]


LINE = (30, 22, 26, 255)


def outlined(img):
    """Holes the moved parts opened inside the figure take the colour next to them; then a line
    pixel outside every edge that has none (where moved parts left bare skin)."""
    from scipy import ndimage
    img = img.copy()
    a = img[..., 3] > 127
    holes = ndimage.binary_fill_holes(a) & ~a
    if holes.any():
        light = a & (img[..., :3].astype(int).sum(axis=2) >= 120)
        _, (iy, ix) = ndimage.distance_transform_edt(~light, return_indices=True)
        img[holes] = img[iy[holes], ix[holes]]
        a = img[..., 3] > 127
    dark = a & (img[..., :3].astype(int).sum(axis=2) < 120)
    bare = a & ~dark
    grow = np.zeros_like(a)
    grow[1:] |= bare[:-1]; grow[:-1] |= bare[1:]; grow[:, 1:] |= bare[:, :-1]; grow[:, :-1] |= bare[:, 1:]
    out = img.copy()
    out[grow & ~a] = LINE
    return out


HIP, KNEE, SHOULDER = (33.0, 43.5), (32.0, 52.5), (29.5, 23.0)
THIGH_SWING, KNEE_BEND, ARM_SWING = 20, 38, 14


def east():
    e = np.zeros((80, 64, 4), np.uint8)
    e[:64] = idle("east")
    Y, X = np.mgrid[0:80, 0:64]
    solid = e[..., 3] > 127
    arm = solid & (((Y >= 23) & (Y <= 39) & (X <= 30)) | ((Y >= 40) & (Y <= 45) & (X <= 31)))
    thigh = solid & ~arm & (((Y >= 41) & (X >= 32)) | (Y >= 44)) & (Y <= 53)
    shin = solid & (Y >= 51)
    body = solid & ~arm & (Y <= 43)
    layer = lambda m: e * m[..., None]  # noqa: E731
    arm_l, thigh_l, shin_l = layer(arm), layer(thigh), layer(shin)

    # Behind the arm: the torso goes on, coloured like its first pixels inside the line.
    under = layer(body)
    for y in range(23, 46):
        xs = np.nonzero(body[y])[0]
        if not len(xs) or not arm[y].any():
            continue
        x0 = xs.min()
        while x0 < xs.max() and e[y, x0, :3].astype(int).sum() < 120:  # the line between arm and torso
            x0 += 1
        light = [x for x in xs if x > x0 and e[y, x, :3].astype(int).sum() >= 120]
        fill = e[y, light[0] if light else x0]
        for x in range(np.nonzero(arm[y])[0].min() + 1, x0):
            under[y, x] = fill
    ref = e

    def leg(phase):
        thigh_a = THIGH_SWING * math.sin(phase)
        bend = KNEE_BEND * max(0.0, math.cos(phase)) + 6 * max(0.0, -math.sin(phase))
        knee = turn_point(KNEE, HIP, thigh_a)
        out = np.zeros_like(e)
        over(out, rotated(shin_l, KNEE, thigh_a - bend, knee))
        over(out, rotated(thigh_l, HIP, thigh_a))
        return out

    out = []
    for k in range(FRAMES):
        ph = 2 * math.pi * k / FRAMES
        frame = np.zeros_like(e)
        far, near, hand = leg(ph + math.pi), leg(ph), rotated(arm_l, SHOULDER, -ARM_SWING * math.sin(ph))
        over(frame, darker(far, ref))
        over(frame, under)
        over(frame, near)
        over(frame, hand)
        # Where each moving part is, in the idle sprite's place (as a walk frame lined up by the
        # head): what pixellab_hero.py's WALK["female"]["side"] was read from.
        PARTS.append({"arm": hand[:64, ..., 3] > 127, "near_leg": near[:64, ..., 3] > 127, "far_leg": far[:64, ..., 3] > 127})
        frame = outlined(frame)
        # The lowest foot stands where the idle one does.
        low = max(y for y in range(80) if (frame[y, :, 3] > 127).any())
        frame = np.roll(frame, 62 - low, axis=0)
        big = np.zeros((BIG, BIG, 4), np.uint8)
        big[AT:AT + 64, AT:AT + 64] = frame[:64]
        out.append(big)
    return out


PARTS = []  # per east frame, filled by east()

if __name__ == "__main__":
    SRC, WALK, OUT = sys.argv[1:4]
    os.makedirs(OUT, exist_ok=True)
    save_gif(north(), os.path.join(OUT, "Idle_walking-6-frames_north.gif"))
    ea = east()
    save_gif(ea, os.path.join(OUT, "Idle_walking-6-frames_east.gif"))
    save_gif([f[:, ::-1] for f in ea], os.path.join(OUT, "Idle_walking-6-frames_west.gif"))
    print("ok")

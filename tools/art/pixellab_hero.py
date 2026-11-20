"""Turns a PixelLab character export (the grey "mannequin" template: 64x64, 8 rotations, PNGs plus
metadata.json, as a folder or the .zip) into the game's marker-colour part strips, like hero.py
writes them, so the character creator can recolour skin, hair, eyes and underwear.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\pixellab_hero.py <export> [--body male|female] [--preview dir] [--install]

Without --install the parts go to art_prototype/pixellab/parts (art_prototype/pixellab_female/...
for the female) to look at first; --install writes them to data/sprites/characters/parts. Each body
writes only its own files (<body>_body_*, <body>_underwear_*, hair_<its styles>_*).
The male came from the grey mannequin template, the female is a coloured export (BODIES "source").

What it does, per view ("front" = the south-east rotation, "back" = north-east):
  1. Labels every pixel by hand-drawn regions (REGIONS): hair, underwear, eyes, the rest is skin.
     The grey value picks the shade 0..3 of the marker; black stays a line. The sprite's own outer
     outline is dropped, because the game draws one around the finished character.
  2. Paints a bald scalp under the hair, so other hair styles fit the same head.
  3. Builds: "normal" is the sprite as it is; the others reshape the figure by whole columns of its
     own pixels (wider or narrower shoulders, chest, waist, hips, legs, thicker arms) and may add
     muscle shading or a belly (BUILDS, reshape).
  4. Hair styles: "short" is the sprite's own hair, "spiky" adds spikes, "buzz" is a close crop.
  5. Animates: frames 0-1 breathing (moving parts of the idle sprite, the way rig.py does), then
     the walk cycle. A body with BODIES "walk" walks with PixelLab's own frames: every frame goes
     through steps 1-4 like the idle sprite (WALK, walk_sources). Without it the walk too moves
     parts of the idle sprite (pose). All layers of a frame share one part map, so they stay together.
"""
import io
import json
import math
import os
import re
import sys
import zipfile

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(__file__))
from hero import FOOT_X, H, LEVELS, LINE, OUTLINE, W, WHITE, hexrgb, write_png  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", ".."))
GAME_PARTS = os.path.join(ROOT, "data", "sprites", "characters", "parts")
PROTO = os.path.join(ROOT, "art_prototype", "pixellab")

S = 64           # source sprite size
PAD = 8          # working canvas: the source with PAD pixels around, so moved parts never fall off
C = S + 2 * PAD
FOOT_Y = 68      # lowest body row in the game frame (the outline goes one row below)
# Walk cycle (pose): how far a foot moves forward and back, how high the swinging foot lifts, and
# how far a hand swings, in pixels. The game ties the cycle to the distance walked (frameFor).
STRIDE, LIFT, ARM_SWING = 5, 3, 3
WALK_FRAMES = 6               # frames of the walk cycle, as PixelLab animates it
FRAMES = 2 + WALK_FRAMES      # 0-1 breathing, then the walk
# Game view -> PixelLab rotation. Each faces right (or straight down / up); the game mirrors them
# for the left half of its 8 directions. A body makes the views its REGIONS describe (views_of).
VIEWS = {"front": "south-east", "back": "north-east", "south": "south", "north": "north", "side": "east"}

SKIN, HAIR, CLOTH, IRIS, FIXED = 1, 2, 3, 4, 5
MARK = {SKIN: lambda v: (v, 0, v), HAIR: lambda v: (0, v, v), CLOTH: lambda v: (v, v, 0), IRIS: lambda v: (0, 0, v)}

ys, xs = np.mgrid[0:C, 0:C]
X, Y = xs - PAD, ys - PAD  # source coordinates of every working pixel


def rows(spec):
    """Mask from {y: [(x0, x1), ...]} (inclusive ranges, source coordinates)."""
    m = np.zeros((C, C), bool)
    for y, ranges in spec.items():
        for x0, x1 in ranges:
            m |= (Y == y) & (X >= x0) & (X <= x1)
    return m


def pts(points):
    m = np.zeros((C, C), bool)
    for x, y in points:
        m[y + PAD, x + PAD] = True
    return m


def ellipse(cx, cy, rx, ry):
    return ((X + 0.5 - cx) / rx) ** 2 + ((Y + 0.5 - cy) / ry) ** 2 <= 1


def ridge(points, centre, length):
    """Spikes standing on a line of points: each pair of neighbours is a base, the tip points away
    from `centre` (the middle of the head)."""
    out = []
    for a, b in zip(points, points[1:]):
        mid = np.array(((a[0] + b[0]) / 2, (a[1] + b[1]) / 2))
        d = mid - np.array(centre)
        tip = mid + d / np.hypot(*d) * length
        out.append((a, b, (int(round(tip[0])), int(round(tip[1])))))
    return out


# ------------------------------------------------------------------ regions, drawn by hand per view
TORSO, NEAR_ARM, FAR_ARM, NEAR_LEG, FAR_LEG = 0, 1, 2, 3, 4  # animation parts (TORSO includes the head)
EVERY = [(-PAD, S + PAD)]
REGIONS = {"male": {
    "front": {
        "hair": rows({**{y: EVERY for y in range(-PAD, 9)},
                      9: [(-PAD, 32), (35, S)], 10: [(-PAD, 31), (36, S)], 11: [(-PAD, 30), (36, S)],
                      12: [(-PAD, 26), (28, 29), (37, S)], 13: [(-PAD, 25)], 14: [(-PAD, 25)]}),
        "underwear": rows({34: [(36, 37)], 35: [(29, 37)], 36: [(28, 37)], 37: [(30, 36)], 38: [(32, 35)], 39: [(33, 34)]}),
        "iris": pts([(33, 14)]),
        "eye_white": pts([(32, 14), (34, 14)]),
        "skull": (32.6, 10.6, 6.4, 6.6),
        # Where a close crop ends: above the forehead in front, down to the ears at the sides.
        "hairline": lambda x: 7 if 30 <= x <= 37 else 11,
        # Smooth hair for "cap" styles: an ellipse a pixel over the skull, down to the forehead,
        # above the ear and to the nape behind it.
        "cap": (32.6, 10.4, 7.6, 7.8),
        "capline": lambda x: 9 if x >= 30 else 11 if x >= 26 else 15,
        "styles": {
            "bald": {"base": "none"},
            "slick": {"base": "cap"},
            "mohawk": {"base": "none", "add": [([(28, 3), (31, 1), (36, 3), (37, 6), (30, 4), (26, 9), (25, 12)], (31.0, 4.0, 6.0, 5.0))],
                       "spikes": ridge([(37, 5), (35, 3), (32, 2), (29, 3), (27, 6), (26, 10)], (32.0, 11.0), 5)},
            "shaggy": {"add": [([(27, 4), (24, 8), (23, 14), (23, 20), (26, 22), (28, 19), (28, 15), (27, 11), (29, 5)], (27.0, 12.0, 4.0, 10.0)),
                               ([(38, 7), (41, 9), (41, 15), (40, 17), (39, 13)], (39.0, 11.0, 3.0, 6.0)),
                               ([(30, 7), (38, 7), (37, 10), (35, 9), (33, 11), (31, 10)], (34.0, 8.0, 4.0, 3.0))]},
            "topknot": {"base": "cap", "add": [((29.0, 2.6, 3.0, 2.6), None, "over")]},
        },
        # Spikes for the "spiky" style: (base end, base end, tip), swept back (to the left).
        "spikes": [((26, 8), (28, 4), (21, 3)), ((28, 5), (31, 3), (25, -1)), ((31, 4), (34, 3), (30, -3)),
                   ((34, 3), (37, 5), (36, -2)), ((37, 5), (39, 9), (42, 3))],
        # Animation parts. The near arm and leg are the ones closer to the camera (drawn in front).
        "parts": lambda: {
            NEAR_ARM: ((X <= 26) & (Y >= 26) & (Y <= 43)) | ((X <= 25) & (Y == 44)),
            FAR_ARM: ((X >= 38) & (Y >= 28) & (Y <= 35)) | ((X >= 39) & (Y >= 36) & (Y <= 43)),
            NEAR_LEG: (Y >= 40) & (X <= 33) & ~((Y >= 53) & (X >= 32)),
            FAR_LEG: (Y >= 40) & ((X >= 34) | (Y >= 53) & (X >= 32)),
        },
        "pivots": {NEAR_ARM: (26, 44), FAR_ARM: (28, 43), NEAR_LEG: (40, 61), FAR_LEG: (40, 57)},
        # Muscles: ellipses (cx, cy, rx, ry) that get a lit top-left and a shaded bottom-right rim.
        "muscles": [(31.0, 24.0, 3.6, 2.6), (35.6, 24.0, 2.4, 2.6),                      # chest
                    (31.6, 28.6, 1.7, 1.2), (34.6, 28.6, 1.6, 1.2), (31.6, 30.7, 1.7, 1.2),  # abs
                    (34.6, 30.7, 1.6, 1.2), (32.2, 32.8, 1.6, 1.1), (34.8, 32.8, 1.4, 1.1),
                    (24.0, 26.2, 2.6, 2.6), (23.0, 30.5, 2.0, 2.8), (23.0, 37.0, 2.0, 3.0),  # near arm
                    (38.8, 28.0, 1.6, 2.2),                                                  # far shoulder
                    (30.2, 43.5, 2.6, 3.6), (27.6, 50.0, 2.0, 3.0)],                         # near leg
        # For the builds (reshape): the levels of the figure, the columns inside the torso where
        # it grows, the row where the legs start, and which leg is on the left of the picture.
        "shape": {"rows": {"neck": 20, "shoulders": 22, "chest": 26, "waist": 32, "hips": 37, "thighs": 45,
                           "knees": 51, "calves": 54, "ankles": 57},
                  "left": 28, "right": 35, "legs_from": 40, "legs": (NEAR_LEG, FAR_LEG)},
        "belly": (33.5, 32.0, 5.0, 4.5),
    },
    "back": {
        "hair": rows({y: EVERY for y in range(-PAD, 18)}) & ~((X >= 35) & (Y >= 12)),
        "underwear": rows({33: [(26, 26)], 34: [(26, 28)], 35: [(26, 36)], 36: [(26, 36)], 37: [(26, 34)],
                           38: [(29, 32)], 39: [(30, 31)]}),
        "iris": pts([]),
        "eye_white": pts([]),
        "skull": (31.6, 10.6, 6.8, 6.8),
        "hairline": lambda x: 16 if x <= 33 else 11,
        "cap": (31.6, 10.2, 7.8, 7.8),
        "capline": lambda x: 17 if x <= 34 else 11,
        "styles": {
            "bald": {"base": "none"},
            "slick": {"base": "cap"},
            "mohawk": {"base": "none", "add": [([(31, 1), (35, 1), (33, 17), (30, 17)], (32.0, 8.0, 3.0, 9.0), "over")],
                       "spikes": ridge([(38, 6), (36, 3), (33, 1), (30, 2)], (31.0, 11.0), 5)},
            "shaggy": {"add": [([(24, 8), (23, 15), (25, 20), (29, 21), (34, 20), (36, 17), (36, 10)], (30.0, 13.0, 7.0, 9.0))]},
            "topknot": {"base": "cap", "add": [((31.0, 2.6, 3.0, 2.6), None, "over")]},
        },
        "spikes": [((24, 9), (26, 4), (19, 3)), ((26, 5), (30, 3), (24, -1)), ((30, 3), (34, 3), (30, -3)),
                   ((34, 3), (37, 5), (37, -2)), ((37, 5), (39, 10), (43, 4))],
        "parts": lambda: {
            FAR_ARM: (X <= 24) & (Y >= 24) & (Y <= 40),
            NEAR_ARM: ((X >= 36) & (Y >= 27) & (Y <= 35)) | ((X >= 37) & (Y >= 36) & (Y <= 39)) | ((X >= 38) & (Y >= 40) & (Y <= 43)),
            NEAR_LEG: (Y >= 40) & (X >= 30),
            FAR_LEG: (Y >= 41) & (X <= 29),
        },
        "pivots": {FAR_ARM: (24, 40), NEAR_ARM: (27, 43), NEAR_LEG: (40, 59), FAR_LEG: (41, 56)},
        "muscles": [(30.5, 20.4, 4.4, 1.6),                                                  # traps
                    (27.0, 24.2, 2.6, 2.4), (34.2, 24.2, 2.6, 2.4),                          # shoulder blades
                    (26.6, 29.4, 2.0, 3.0), (35.0, 29.4, 2.0, 3.0),                          # lats
                    (22.4, 23.6, 2.0, 2.2), (38.6, 23.4, 2.0, 2.6),                          # rear deltoids
                    (21.0, 29.0, 1.8, 3.0), (39.2, 31.0, 1.8, 3.0),                          # triceps
                    (35.0, 46.0, 2.2, 4.0), (35.0, 52.0, 1.8, 2.6)],                         # near leg
        "shape": {"rows": {"neck": 19, "shoulders": 22, "chest": 26, "waist": 31, "hips": 37, "thighs": 45,
                           "knees": 50, "calves": 53, "ankles": 56},
                  "left": 28, "right": 33, "legs_from": 41, "legs": (FAR_LEG, NEAR_LEG)},
        "belly": (33.0, 33.0, 5.0, 4.0),
    },
    # Profile, facing right (the east rotation). The near arm covers the back half of the torso
    # (its back outline too); the far arm is hidden. The far leg shows only at the front of the
    # thigh and as the foot ahead of the near one. Hair styles: its own and bald so far; the
    # others show the game's fallback view (CharacterArt::FALLBACK) until they get one here.
    "side": {
        "hair": rows({**{y: EVERY for y in range(-PAD, 9)}, 9: [(-PAD, 35), (38, S)], 10: [(-PAD, 34), (38, S)],
                      11: [(-PAD, 33)], 12: [(-PAD, 28)], 13: [(-PAD, 28)], 14: [(-PAD, 28)]}),
        "underwear": rows({35: [(32, 35)], 36: [(32, 35)], 37: [(34, 35)], 38: [(32, 33), (35, 35)]}),
        "iris": pts([(37, 12)]),
        "eye_white": pts([]),
        "skull": (31.0, 9.5, 6.8, 7.2),
        "styles": {"bald": {"base": "none"}},
        "parts": lambda: {
            NEAR_ARM: ((Y >= 22) & (Y <= 28) & (X <= 31)) | ((Y >= 29) & (Y <= 38) & (X <= 30))
                      | ((Y >= 39) & (Y <= 43) & (X <= 32)),
            FAR_ARM: np.zeros((C, C), bool),
            NEAR_LEG: (Y >= 40) & ~(((Y <= 43) & (X >= 33)) | ((Y >= 53) & (Y <= 56) & (X >= 32))),
            FAR_LEG: (Y >= 40) & (((Y <= 43) & (X >= 33)) | ((Y >= 53) & (Y <= 56) & (X >= 32))),
        },
        "pivots": {NEAR_ARM: (22, 43), FAR_ARM: (22, 43), NEAR_LEG: (40, 60), FAR_LEG: (40, 56)},
        "twin_leg": True,
        "muscles": [(29.5, 26.0, 2.0, 3.0), (29.5, 33.0, 1.8, 2.6),   # near arm
                    (34.2, 25.0, 1.6, 2.4), (34.0, 30.5, 1.4, 1.6),   # chest, abs
                    (30.5, 47.0, 2.2, 3.2), (29.5, 52.5, 1.6, 2.4)],  # thigh, calf
        "shape": {"rows": {"neck": 19, "shoulders": 21, "chest": 25, "waist": 31, "hips": 36, "thighs": 44,
                           "knees": 50, "calves": 53, "ankles": 57},
                  "left": 32, "right": 34, "legs_from": 40, "legs": (NEAR_LEG, FAR_LEG)},
        "belly": (34.0, 32.0, 2.6, 4.0),
    },
    # Straight towards the camera. Both arms hang free of the body; the left one counts as near.
    # Straight down and up the builds grow evenly ("even"), and the procedural walk lifts the feet
    # in turn instead of swinging them sideways ("toward").
    "south": {
        "hair": rows({**{y: EVERY for y in range(-PAD, 10)}, 10: [(-PAD, 29), (31, 32), (35, S)], 11: [(-PAD, 28), (31, 31), (36, S)]}),
        "underwear": rows({35: [(25, 37)], 36: [(25, 37)], 37: [(27, 35)], 38: [(28, 34)], 39: [(29, 33)], 40: [(30, 32)]}),
        "iris": pts([(28, 14), (34, 14)]),
        "eye_white": pts([(27, 14), (29, 14), (33, 14), (35, 14)]),
        "skull": (31.5, 10.0, 7.0, 8.0),
        "styles": {"bald": {"base": "none"}},
        "parts": lambda: {
            NEAR_ARM: ((Y >= 22) & (Y <= 29) & (X <= 23)) | ((Y >= 30) & (Y <= 43) & (X <= 22)),
            FAR_ARM: (Y >= 22) & (Y <= 43) & (X >= 39),
            NEAR_LEG: (Y >= 42) & (X <= 31),
            FAR_LEG: (Y >= 42) & (X >= 32),
        },
        "pivots": {NEAR_ARM: (22, 43), FAR_ARM: (22, 43), NEAR_LEG: (42, 61), FAR_LEG: (42, 61)},
        "toward": True,
        "muscles": [(28.0, 24.5, 3.0, 2.4), (34.5, 24.5, 3.0, 2.4),                          # chest
                    (29.5, 28.5, 1.5, 1.1), (32.8, 28.5, 1.5, 1.1), (29.5, 30.6, 1.5, 1.1),  # abs
                    (32.8, 30.6, 1.5, 1.1), (29.8, 32.6, 1.4, 1.0), (32.6, 32.6, 1.4, 1.0),
                    (21.0, 26.0, 2.0, 2.6), (41.5, 26.0, 2.0, 2.6),                          # shoulders
                    (19.5, 33.0, 1.7, 3.0), (42.0, 33.0, 1.7, 3.0),                          # arms
                    (26.5, 46.0, 2.2, 3.2), (35.5, 46.0, 2.2, 3.2)],                         # thighs
        "shape": {"rows": {"neck": 19, "shoulders": 21, "chest": 25, "waist": 31, "hips": 36, "thighs": 44,
                           "knees": 50, "calves": 53, "ankles": 57},
                  "left": 27, "right": 35, "legs_from": 42, "legs": (NEAR_LEG, FAR_LEG), "even": True},
        "belly": (31.0, 31.5, 5.0, 4.0),
    },
    # Straight away from the camera: the whole head is hair but the ears. Like "back", the left
    # arm and leg are the far ones.
    "north": {
        "hair": rows({**{y: EVERY for y in range(-PAD, 12)}, 12: [(25, 37)], 13: [(26, 36)], 14: [(26, 36)],
                      15: [(26, 36)], 16: [(27, 36)], 17: [(27, 35)]}),
        "underwear": rows({35: [(25, 37)], 36: [(25, 37)], 37: [(25, 37)], 38: [(26, 36)], 39: [(27, 35)], 40: [(28, 34)]}),
        "iris": pts([]),
        "eye_white": pts([]),
        "skull": (31.5, 10.0, 7.0, 8.0),
        "styles": {"bald": {"base": "none"}},
        "parts": lambda: {
            FAR_ARM: ((Y >= 22) & (Y <= 29) & (X <= 23)) | ((Y >= 30) & (Y <= 43) & (X <= 22)),
            NEAR_ARM: ((Y >= 22) & (Y <= 28) & (X >= 39)) | ((Y >= 29) & (Y <= 43) & (X >= 40)),
            FAR_LEG: (Y >= 42) & (X <= 31),
            NEAR_LEG: (Y >= 42) & (X >= 32),
        },
        "pivots": {NEAR_ARM: (22, 43), FAR_ARM: (22, 43), NEAR_LEG: (42, 59), FAR_LEG: (42, 59)},
        "toward": True,
        "muscles": [(31.5, 20.5, 5.0, 1.6),                                                  # traps
                    (27.5, 24.5, 2.6, 2.4), (35.5, 24.5, 2.6, 2.4),                          # shoulder blades
                    (27.0, 29.5, 2.0, 3.0), (36.0, 29.5, 2.0, 3.0),                          # lats
                    (21.0, 25.0, 2.0, 2.4), (41.5, 25.0, 2.0, 2.4),                          # rear deltoids
                    (21.0, 31.0, 1.8, 3.0), (41.5, 31.0, 1.8, 3.0),                          # triceps
                    (26.5, 48.0, 1.8, 3.0), (35.5, 48.0, 1.8, 3.0)],                         # calves
        "shape": {"rows": {"neck": 19, "shoulders": 21, "chest": 25, "waist": 31, "hips": 36, "thighs": 44,
                           "knees": 50, "calves": 53, "ankles": 57},
                  "left": 27, "right": 35, "legs_from": 42, "legs": (FAR_LEG, NEAR_LEG), "even": True},
        "belly": (31.0, 32.0, 4.0, 3.0),
    },
}}
# The female export is coloured, not grey: underwear is whatever is bluish (sports top and briefs),
# so it needs no region. Her own hair is the ponytail; "bob" and "long" cut the tail off ("cut")
# and add hair masses: polygons with the ellipse that lights them, on top of the body ("add") or
# behind it ("under").
REGIONS["female"] = {
    "front": {
        "hair": rows({**{y: EVERY for y in range(-PAD, 10)},
                      10: [(-PAD, 34), (37, S)], 11: [(-PAD, 32), (34, 34), (37, S)],
                      12: [(-PAD, 33), (36, S)], **{y: [(-PAD, 25)] for y in range(13, 20)}}),
        "iris": pts([(32, 14), (37, 14)]),
        "eye_white": pts([(31, 14), (36, 14)]),
        "skull": (31.0, 10.5, 9.5, 8.5),  # the head without the ponytail
        "chin": 19, "brow": 12,  # the head's last row; face lines start at the brow
        "face": (Y >= 15) & (X >= 30),  # in an export's head, shadows here are skin, not hair
        "cap": (31.0, 10.5, 9.5, 8.5),  # the skull: the scalp must not show around it
        "capline": lambda x: 11 if x >= 28 else 12 if x >= 26 else 16,
        "styles": {
            # A real bob: straight hair to the chin, cut level all round, with a blunt fringe.
            # Generated in PixelLab ("Create State" on the same character): the hair is cut out of
            # the export by the region, see hair_from_export.
            "long": {"export": "long",
                     "region": rows({**{y: EVERY for y in range(-PAD, 13)}, 13: [(-PAD, 26), (36, S)],
                                     **{y: [(-PAD, 27), (38, S)] for y in range(14, 18)},
                                     18: [(-PAD, 31), (36, S)], 19: [(-PAD, 33), (35, S)], 20: [(-PAD, 27)], 21: [(-PAD, 25)],
                                     22: [(-PAD, 24)], **{y: [(-PAD, 23)] for y in range(23, 27)}, 27: [(-PAD, 22)]})},
            "bob": {"export": "bob",
                    "region": rows({**{y: EVERY for y in range(-PAD, 13)}, 13: [(-PAD, 28), (36, S)],
                                    **{y: [(-PAD, 29), (38, S)] for y in range(14, 17)}, 17: [(-PAD, 29), (37, S)],
                                    18: [(-PAD, 30), (36, S)], 19: [(-PAD, 30), (35, S)], 20: [(-PAD, 30)]})},
            "pixie": {"export": "pixie",
                      # The fringe down to the brows and the sideburn down to the jaw.
                      "region": rows({**{y: EVERY for y in range(-PAD, 13)}, 13: [(-PAD, 33), (36, S)],
                                      14: [(-PAD, 26)], 15: [(-PAD, 25)], 16: [(-PAD, 27)], 17: [(-PAD, 28)],
                                      18: [(-PAD, 28)]})},
            "bun": {"base": "cap", "add": [((21.5, 5.5, 3.6, 3.4), None, "over")]},
            "braid": {"base": "cap",
                      "under": [((cx, cy, 2.2, 1.9), None, "over")
                                for cx, cy in ((22.5, 15.5), (21.5, 18.5), (21.0, 21.5), (20.5, 24.5), (20.0, 27.5), (20.0, 30.5))]
                               + [((20.0, 33.0, 1.3, 1.6), None)]},
            "twintails": {"base": "cap",
                          "under": [([(22, 7), (18, 10), (17, 18), (18, 26), (20, 29), (22, 22), (24, 12)], (20.0, 16.0, 5.0, 12.0)),
                                    ([(38, 7), (41, 9), (43, 16), (43, 24), (41, 28), (40, 20), (38, 12)], (41.0, 16.0, 4.0, 12.0))],
                          "add": [((22.5, 8.5, 1.4, 1.4), None, "over"), ((38.5, 8.0, 1.4, 1.4), None, "over")]},
        },
        "parts": lambda: {
            # The dark line between an arm and the body goes with the arm, so the body never keeps
            # a loose line behind when the arm swings away.
            NEAR_ARM: ((X <= 26) & (Y >= 22) & (Y <= 33)) | ((X <= 27) & (Y >= 26) & (Y <= 37))
                      | ((X <= 25) & (Y >= 38) & (Y <= 39)) | ((X <= 26) & (Y >= 40) & (Y <= 44)),
            FAR_ARM: ((X >= 39) & (Y >= 29) & (Y <= 30)) | ((X >= 37) & (Y >= 31) & (Y <= 32))
                     | ((X >= 38) & (Y >= 33) & (Y <= 34)) | ((X >= 39) & (Y >= 35) & (Y <= 43)),
            NEAR_LEG: (Y >= 40) & (X <= 33) & ~((Y >= 50) & (X >= 33)),
            FAR_LEG: (Y >= 40) & ((X >= 34) | (Y >= 50) & (X >= 33)),
        },
        "pivots": {NEAR_ARM: (22, 44), FAR_ARM: (29, 43), NEAR_LEG: (40, 61), FAR_LEG: (40, 59)},
        # Slim: shoulders, arms, a hint of abs between the top and the briefs, legs.
        "muscles": [(25.0, 23.5, 2.2, 2.4), (24.0, 29.0, 1.5, 2.6), (23.5, 36.0, 1.5, 2.8),  # near arm
                    (31.0, 32.0, 1.6, 1.3), (34.4, 32.0, 1.6, 1.3),                          # abs
                    (40.0, 34.0, 1.4, 2.6),                                                  # far arm
                    (29.5, 44.0, 2.4, 3.4), (27.0, 52.0, 1.8, 2.8), (36.0, 44.0, 2.0, 3.2)],  # legs
        "shape": {"rows": {"neck": 19, "shoulders": 21, "chest": 25, "waist": 32, "hips": 38, "thighs": 45,
                           "knees": 52, "calves": 55, "ankles": 58},
                  "left": 30, "right": 35, "legs_from": 40, "legs": (NEAR_LEG, FAR_LEG)},
    },
    "back": {
        "hair": rows({**{y: EVERY for y in range(-PAD, 12)}, **{y: [(-PAD, 36)] for y in range(12, 15)},
                      15: [(-PAD, 35)], 16: [(-PAD, 33)], 17: [(-PAD, 30)], 18: [(-PAD, 29)], 19: [(-PAD, 29)]}),
        "iris": pts([]),
        "eye_white": pts([]),
        "skull": (31.5, 10.5, 9.5, 8.0),
        "chin": 18, "brow": 11, "face": (Y >= 12) & (X >= 36),
        "cap": (31.5, 10.5, 9.5, 8.0),  # the skull
        "capline": lambda x: 16 if x <= 34 else 11,
        "styles": {
            "long": {"export": "long",
                     "region": rows({**{y: EVERY for y in range(-PAD, 12)}, 12: [(-PAD, 36)], 13: [(-PAD, 35)],
                                     14: [(-PAD, 35)], 15: [(-PAD, 35)], 16: [(-PAD, 36)], 17: [(-PAD, 37)],
                                     18: [(-PAD, 36)], 19: [(-PAD, 36)], 20: [(-PAD, 37)], 21: [(-PAD, 36)],
                                     22: [(-PAD, 36)], 23: [(-PAD, 35)], 24: [(-PAD, 35)], 25: [(-PAD, 34)],
                                     26: [(-PAD, 33)], 27: [(24, 32)], 28: [(25, 29)]})},
            "bob": {"export": "bob",
                    "region": rows({**{y: EVERY for y in range(-PAD, 12)}, 12: [(-PAD, 36)], 13: [(-PAD, 35)],
                                    14: [(-PAD, 35)], 15: [(-PAD, 36)], 16: [(-PAD, 36)], 17: [(-PAD, 37)],
                                    18: [(-PAD, 37)], 19: [(-PAD, 38)]})},
            "pixie": {"export": "pixie",
                      "region": rows({**{y: EVERY for y in range(-PAD, 12)}, 12: [(-PAD, 33)], 13: [(-PAD, 34)],
                                      14: [(-PAD, 33)], 15: [(-PAD, 34)], 16: [(-PAD, 33)], 17: [(-PAD, 33)],
                                      18: [(-PAD, 32)]})},
            "bun": {"base": "cap", "add": [((29.5, 3.5, 3.6, 3.4), None, "over")]},
            "braid": {"base": "cap",
                      "add": [((29.5, cy, 2.0, 1.8), None, "over") for cy in (17.0, 20.0, 23.0, 26.0, 29.0, 32.0)]
                             + [((29.5, 34.5, 1.2, 1.5), None)]},
            "twintails": {"base": "cap",
                          "add": [([(23, 6), (19, 9), (18, 17), (19, 26), (21, 28), (23, 20), (24, 10)], (20.5, 16.0, 5.0, 12.0)),
                                  ([(38, 6), (41, 9), (42, 17), (42, 25), (40, 27), (39, 19), (37, 10)], (40.0, 16.0, 4.0, 12.0)),
                                  ((23.5, 8.0, 1.4, 1.4), None, "over"), ((37.5, 7.5, 1.4, 1.4), None, "over")]},
        },
        "parts": lambda: {
            FAR_ARM: ((X <= 25) & (Y >= 21) & (Y <= 27)) | ((X <= 27) & (Y >= 28) & (Y <= 30))
                     | ((X <= 26) & (Y >= 31) & (Y <= 33)) | ((X <= 25) & (Y >= 34) & (Y <= 35))
                     | ((X <= 24) & (Y >= 36) & (Y <= 39)) | ((X <= 25) & (Y >= 40) & (Y <= 42)),
            NEAR_ARM: ((X >= 36) & (Y >= 21) & (Y <= 34)) | ((X >= 37) & (Y == 35)) | ((X >= 38) & (Y >= 36) & (Y <= 37))
                      | ((X >= 39) & (Y >= 38) & (Y <= 44)),
            NEAR_LEG: (Y >= 41) & (X >= 32),
            FAR_LEG: (Y >= 41) & (X <= 31),
        },
        "pivots": {FAR_ARM: (21, 42), NEAR_ARM: (23, 44), NEAR_LEG: (41, 60), FAR_LEG: (41, 58)},
        "muscles": [(23.5, 23.5, 1.8, 2.2), (38.0, 23.5, 2.0, 2.4),                          # rear deltoids
                    (23.0, 29.0, 1.5, 2.6), (38.5, 30.0, 1.6, 2.6),                          # triceps
                    (30.5, 32.0, 1.5, 1.2), (33.5, 32.0, 1.5, 1.2),                          # lower back
                    (35.0, 44.0, 2.0, 3.0), (34.5, 50.0, 1.8, 2.8)],                         # near leg
        "shape": {"rows": {"neck": 19, "shoulders": 22, "chest": 26, "waist": 31, "hips": 38, "thighs": 46,
                           "knees": 52, "calves": 55, "ankles": 57},
                  "left": 29, "right": 33, "legs_from": 41, "legs": (FAR_LEG, NEAR_LEG)},
    },
    # Profile, facing right. The ponytail and its (bluish) scrunchie lie in the hair region, so the
    # scrunchie is hair, not underwear. Like the male profile: one arm, the far leg only as the foot
    # ahead (the walk frames have both legs); exported styles and her own only so far.
    "side": {
        "hair": rows({**{y: EVERY for y in range(-PAD, 11)}, 11: [(-PAD, 36)], 12: [(-PAD, 33)], 13: [(-PAD, 31)],
                      14: [(-PAD, 29)], 15: [(-PAD, 30)], **{y: [(-PAD, 25)] for y in range(16, 21)}}),
        "iris": pts([(36, 14)]),
        "eye_white": pts([(35, 14)]),
        "skull": (32.0, 10.5, 7.5, 8.5),
        "chin": 19, "brow": 13,
        "face": (Y >= 14) & (X >= 32),
        "styles": {
            "long": {"export": "long", "region": rows({y: [(-PAD, 28)] for y in range(20, 36)})},
            "bob": {"export": "bob", "region": rows({y: [(-PAD, 29)] for y in range(20, 22)})},
            "pixie": {"export": "pixie", "region": rows({})},
        },
        "parts": lambda: {
            NEAR_ARM: ((Y >= 21) & (Y <= 27) & (X <= 32)) | ((Y >= 28) & (Y <= 39) & (X <= 31))
                      | ((Y >= 40) & (Y <= 44) & (X <= 32)),
            FAR_ARM: np.zeros((C, C), bool),
            NEAR_LEG: (Y >= 40) & ~(((Y >= 56) & (Y <= 58) & (X >= 33)) | ((Y >= 59) & (Y <= 60) & (X >= 35))),
            FAR_LEG: ((Y >= 56) & (Y <= 58) & (X >= 33)) | ((Y >= 59) & (Y <= 60) & (X >= 35)),
        },
        "pivots": {NEAR_ARM: (21, 44), FAR_ARM: (21, 44), NEAR_LEG: (40, 61), FAR_LEG: (40, 60)},
        "twin_leg": True,
        "muscles": [(29.5, 27.0, 1.8, 3.0), (29.5, 34.0, 1.5, 2.5),   # near arm
                    (34.5, 32.0, 1.4, 1.4),                           # abs
                    (31.0, 47.0, 2.0, 3.0), (30.5, 53.0, 1.5, 2.4)],  # thigh, calf
        "shape": {"rows": {"neck": 20, "shoulders": 21, "chest": 25, "waist": 31, "hips": 37, "thighs": 45,
                           "knees": 50, "calves": 54, "ankles": 58},
                  "left": 32, "right": 35, "legs_from": 40, "legs": (NEAR_LEG, FAR_LEG)},
    },
    "south": {
        "hair": rows({**{y: EVERY for y in range(-PAD, 11)}, 11: [(-PAD, 29), (31, 32), (36, S)], 12: [(-PAD, 30), (33, S)],
                      **{y: [(-PAD, 23)] for y in range(13, 20)}}),
        "iris": pts([(29, 14), (34, 14)]),
        "eye_white": pts([(28, 14), (35, 14)]),
        "skull": (30.5, 10.5, 8.0, 8.5),
        "chin": 19, "brow": 12,
        "face": (Y >= 13) & (X >= 24) & (X <= 38),
        "styles": {
            "long": {"export": "long", "region": rows({y: [(-PAD, 25), (37, S)] for y in range(20, 35)})},
            "bob": {"export": "bob", "region": rows({20: [(-PAD, 26), (36, S)]})},
            "pixie": {"export": "pixie", "region": rows({})},
        },
        "parts": lambda: {
            NEAR_ARM: ((Y >= 22) & (Y <= 29) & (X <= 25)) | ((Y >= 30) & (Y <= 33) & (X <= 24)) | ((Y >= 34) & (Y <= 44) & (X <= 22)),
            FAR_ARM: ((Y >= 22) & (Y <= 29) & (X >= 37)) | ((Y == 30) & (X >= 38)) | ((Y >= 31) & (Y <= 33) & (X >= 39))
                     | ((Y >= 34) & (Y <= 44) & (X >= 40)),
            NEAR_LEG: (Y >= 41) & (X <= 31),
            FAR_LEG: (Y >= 41) & (X >= 32),
        },
        "pivots": {NEAR_ARM: (22, 44), FAR_ARM: (22, 44), NEAR_LEG: (41, 61), FAR_LEG: (41, 61)},
        "toward": True,
        "muscles": [(21.5, 26.0, 1.6, 2.4), (39.5, 26.0, 1.6, 2.4), (20.5, 34.0, 1.4, 2.8), (41.5, 34.0, 1.4, 2.8),  # arms
                    (29.0, 32.0, 1.5, 1.2), (33.0, 32.0, 1.5, 1.2),                                              # abs
                    (27.5, 45.0, 2.2, 3.0), (35.5, 45.0, 2.2, 3.0)],                                             # thighs
        "shape": {"rows": {"neck": 20, "shoulders": 21, "chest": 25, "waist": 31, "hips": 37, "thighs": 45,
                           "knees": 50, "calves": 54, "ankles": 58},
                  "left": 27, "right": 35, "legs_from": 41, "legs": (NEAR_LEG, FAR_LEG), "even": True},
    },
    "north": {
        "hair": rows({**{y: EVERY for y in range(-PAD, 12)}, 12: [(25, 37)], 13: [(25, 37)], 14: [(26, 38)],
                      **{y: EVERY for y in range(15, 20)}}),
        "iris": pts([]),
        "eye_white": pts([]),
        "skull": (31.0, 10.0, 7.5, 8.0),
        "chin": 19, "brow": 12,
        "face": np.zeros((C, C), bool),
        "styles": {
            "long": {"export": "long", "region": rows({y: [(20, 42)] for y in range(20, 37)})},
            "bob": {"export": "bob", "region": rows({y: [(22, 40)] for y in range(20, 24)})},
            "pixie": {"export": "pixie", "region": rows({})},
        },
        "parts": lambda: {
            FAR_ARM: ((Y >= 21) & (Y <= 29) & (X <= 25)) | ((Y >= 30) & (Y <= 35) & (X <= 24)) | ((Y >= 36) & (Y <= 39) & (X <= 22))
                     | ((Y >= 40) & (Y <= 43) & (X <= 23)),
            NEAR_ARM: ((Y >= 21) & (Y <= 29) & (X >= 37)) | ((Y >= 30) & (Y <= 33) & (X >= 38)) | ((Y == 34) & (X >= 39))
                      | ((Y == 35) & (X >= 38)) | ((Y >= 36) & (Y <= 39) & (X >= 40)) | ((Y >= 40) & (Y <= 43) & (X >= 39)),
            FAR_LEG: (Y >= 42) & (X <= 31),
            NEAR_LEG: (Y >= 42) & (X >= 32),
        },
        "pivots": {NEAR_ARM: (21, 43), FAR_ARM: (21, 43), NEAR_LEG: (42, 60), FAR_LEG: (42, 60)},
        "toward": True,
        "muscles": [(27.5, 25.0, 2.2, 2.2), (35.0, 25.0, 2.2, 2.2),                          # shoulder blades
                    (22.5, 26.0, 1.6, 2.4), (39.0, 26.0, 1.6, 2.4), (20.0, 37.0, 1.4, 2.8), (42.0, 37.0, 1.4, 2.8),
                    (29.0, 32.0, 1.5, 1.2), (33.0, 32.0, 1.5, 1.2),                          # lower back
                    (27.0, 49.0, 1.8, 2.8), (35.5, 49.0, 1.8, 2.8)],                         # calves
        "shape": {"rows": {"neck": 20, "shoulders": 21, "chest": 25, "waist": 31, "hips": 37, "thighs": 45,
                           "knees": 50, "calves": 54, "ankles": 58},
                  "left": 27, "right": 35, "legs_from": 42, "legs": (FAR_LEG, NEAR_LEG), "even": True},
    },
}
# The male's hair styles drawn by PixelLab on new characters of the same template (their heads are
# bigger, so only the hair is taken: hair_only_from_export), in every view.
for _reg in REGIONS["male"].values():
    _reg.setdefault("styles", {}).update({k: {"export": k, "hair_only": True} for k in ("spiky", "slick", "buzz")})
# Hair styles drawn by PixelLab on this very character (hair_same_character), in every view:
# style id -> the export in the body's "hair" folder. Ids are file names (hair_<id>_<view>), shared
# by both bodies, so the male's ponytail and dreads have ids of their own.
SAME = {
    "male": {"undercut": "undercut", "pompadour": "pompadour", "flowing": "curtains", "manbun": "manbun",
             "tail": "ponytail", "locs": "dreads", "afro": "afro", "viking": "viking"},
    "female": {"bun": "bun", "braid": "braid", "twintails": "twintails", "curly": "curly", "wavy": "wavy",
               "hime": "hime", "spacebuns": "spacebuns", "sidebraid": "sidebraid", "dreads": "dreads"},
}
for _body, _styles in SAME.items():
    for _reg in REGIONS[_body].values():
        _reg.setdefault("styles", {}).update({k: {"export": e, "same": True} for k, e in _styles.items()})
# The male's head too goes into the hair layers ("chin": the last row above the neck), so every
# style can trim the bald scalp to its own silhouette.
for _reg in REGIONS["male"].values():
    _reg["chin"] = _reg["shape"]["rows"]["neck"] - 1
# Per body: builds (file names: the first has no suffix), hair styles, "own" (the style that is the
# sprite's own hair; the male's "short" is no longer offered), and how the sprite is coloured:
# "grey" (the mannequin template) or "colour".
BODIES = {
    "male": {"builds": ("normal", "lean", "athletic", "heavy", "muscular"),
             "hair": ("undercut", "pompadour", "flowing", "manbun", "tail", "locs", "afro", "viking", "bald"), "own": "short",
             "source": "grey", "walk": "walk_src",
             "cuts": {"skin": (196, 140, 96), "hair": (125, 60, 22), "cloth": (222, 170, 120)}},
    "female": {"builds": ("normal", "slim", "athletic", "curvy", "strong"),
               "hair": ("ponytail", "long", "bob", "pixie", "bun", "braid", "twintails", "curly", "wavy", "hime", "spacebuns", "sidebraid", "dreads"),
               "own": "ponytail", "source": "colour", "trim_lines": True, "walk": ("walk_src", "walk_synth"),
               "cuts": {"skin": (170, 145, 90), "hair": (55, 30, 12), "cloth": (200, 150, 100)}},
}
DRAW_ORDER = (FAR_ARM, FAR_LEG, NEAR_LEG, TORSO, NEAR_ARM)
LIGHT = np.array((-0.6, -0.8))  # towards the light, top left


# ------------------------------------------------------------------ loading
def load_export(path):
    """Returns {rotation name: 64x64 RGBA array} of the first state's rotations."""
    files = {}
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as z:
            for n in z.namelist():
                files[n.replace("\\", "/")] = z.read(n)
    else:
        for dirpath, _, names in os.walk(path):
            for n in names:
                full = os.path.join(dirpath, n)
                with open(full, "rb") as f:
                    files[os.path.relpath(full, path).replace("\\", "/")] = f.read()
    meta = json.loads(files["metadata.json"])
    rot = meta["states"][0]["frames"]["rotations"]
    return {name: np.array(Image.open(io.BytesIO(files[p])).convert("RGBA")) for name, p in rot.items()}


# ------------------------------------------------------------------ labelling
class Layer:
    """Material and shade per pixel (FIXED pixels keep `rgb`)."""

    def __init__(self):
        self.mat = np.zeros((C, C), np.uint8)
        self.shade = np.zeros((C, C), np.uint8)
        self.rgb = np.zeros((C, C, 3), np.uint8)

    def copy(self):
        o = Layer()
        o.mat, o.shade, o.rgb = self.mat.copy(), self.shade.copy(), self.rgb.copy()
        return o

    def put(self, mask, mat, shade=0, rgb=(0, 0, 0)):
        self.mat[mask] = mat
        self.shade[mask] = shade
        self.rgb[mask] = rgb

    def rgba(self):
        out = np.zeros((C, C, 4), np.uint8)
        for mat, f in MARK.items():
            for lv, v in enumerate(LEVELS):
                out[(self.mat == mat) & (self.shade == lv)] = (*f(v), 255)
        m = self.mat == FIXED
        out[m, :3] = self.rgb[m]
        out[m, 3] = 255
        return out


def shade_of(v, cuts):
    """Grey value -> shade 0..3 by descending cut points."""
    for lv, c in enumerate(cuts):
        if v >= c:
            return lv
    return 3


DARK = 30  # at or below: a line


def canvas(src):
    """The sprite on the working canvas: grey value, bluish pixels (the coloured exports'
    underwear) and the pixels to keep (opaque, without the sprite's own outline: dark pixels
    touching the outside)."""
    grey = np.zeros((C, C), int)
    alpha = np.zeros((C, C), bool)
    rgb = np.zeros((C, C, 3), int)
    grey[PAD:PAD + S, PAD:PAD + S] = src[..., :3].astype(int).mean(axis=2)
    alpha[PAD:PAD + S, PAD:PAD + S] = src[..., 3] > 127
    rgb[PAD:PAD + S, PAD:PAD + S] = src[..., :3]
    outside = ~alpha
    near_out = np.zeros_like(outside)
    for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
        near_out |= np.roll(outside, (dy, dx), (0, 1))
    return grey, rgb[..., 2] > rgb[..., 0] + 5, alpha & ~(near_out & (grey <= 60))


def label(src, body_id, view, reg=None):
    """Splits the sprite into body, underwear and hair layers (working canvas)."""
    reg = reg or REGIONS[body_id][view]
    cuts = BODIES[body_id]["cuts"]
    grey, bluish, keep = canvas(src)
    cloth = bluish if BODIES[body_id]["source"] == "colour" else reg["underwear"]

    body, under, hair = Layer(), Layer(), Layer()
    for y in range(C):
        for x in range(C):
            if not keep[y, x]:
                continue
            v = grey[y, x]
            if reg["hair"][y, x]:
                # Black inside the hair is its deepest shade, not a line.
                hair.put((y, x), HAIR, shade_of(v, cuts["hair"]))
            elif reg["iris"][y, x]:
                body.put((y, x), IRIS, 1)
            elif reg["eye_white"][y, x]:
                body.put((y, x), FIXED, rgb=WHITE)
            elif cloth[y, x] and v > DARK:
                under.put((y, x), CLOTH, shade_of(v, cuts["cloth"]))
            elif v <= DARK:
                body.put((y, x), FIXED, rgb=LINE)
            else:
                body.put((y, x), SKIN, shade_of(v, cuts["skin"]))
    return body, under, hair, keep


# ------------------------------------------------------------------ head: bald scalp and hair styles
def facing(cx, cy, rx, ry):
    """How much each pixel of an ellipse faces the light (-1..1) and its radius (0 at the centre)."""
    u, v = (X + 0.5 - cx) / rx, (Y + 0.5 - cy) / ry
    return u * LIGHT[0] + v * LIGHT[1], np.hypot(u, v)


def lit_shade(d, cuts=(0.45, -0.05, -0.5)):
    sh = np.full((C, C), 3, np.uint8)
    sh[d > cuts[2]] = 2
    sh[d > cuts[1]] = 1
    sh[d > cuts[0]] = 0
    return sh


def add_scalp(body, reg, inside):
    """Skin where the hair covered the skull, so any hair style can sit on the head. `inside`: the
    sprite's own silhouette, which the bald head must not grow out of."""
    d, r = facing(*reg["skull"])
    m = (r <= 1) & reg["hair"] & inside & (body.mat == 0)
    body.put(m, SKIN, lit_shade(d)[m])


HAIR_MID = 115  # below the chin, in a hair export's region: at or below, hair; above, skin
NAPE = 19       # from this row down, hair outside the body's silhouette hangs behind it
SKIN_RED = 120  # in a coloured export's head: redder than this is skin, else hair


def near(mask):
    out = np.zeros_like(mask)
    for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
        out |= np.roll(mask, (dy, dx), (0, 1))
    return out


def merged(a, b):
    """Layer `a` with `b`'s pixels on top."""
    out = a.copy()
    m = b.mat > 0
    out.mat[m], out.shade[m], out.rgb[m] = b.mat[m], b.shade[m], b.rgb[m]
    return out


def hair_from_export(spec, body_id, view, reg, head, body, under):
    """The whole head (face and hair) from another export of the same character (PixelLab "Create
    State": only the hair changed, the head stays where it was), so the hair keeps the face it was
    drawn with: the strands over the cheeks, the fringe. Rows down to reg["chin"] are the head;
    below it only the dark pixels inside spec["region"] (long hair) are taken, and those the body
    does not cover hang behind it. The face's skin gets the shades of the base face (by rank), so
    every hair style shows the same complexion."""
    src = load_export(os.path.join(proto_dir(body_id), "hair", spec["export"] + ".zip"))[VIEWS[view]]
    grey, bluish, keep = canvas(src)
    rgb = np.zeros((C, C, 3), int)
    rgb[PAD:PAD + S, PAD:PAD + S] = src[..., :3]
    cuts = BODIES[body_id]["cuts"]
    hair_shade = np.vectorize(lambda v: shade_of(v, cuts["hair"]))(grey).astype(np.uint8)

    in_head = (Y <= reg["chin"]) & keep
    # Holes PixelLab left inside the face (transparent pixels with the head all round) are skin.
    opaque = np.zeros((C, C), bool)
    opaque[PAD:PAD + S, PAD:PAD + S] = src[..., 3] > 127
    run = lambda m, ax, rev: (np.flip(np.maximum.accumulate(np.flip(m, ax), ax), ax) if rev  # noqa: E731
                              else np.maximum.accumulate(m, ax))
    hole = (~opaque & (Y <= reg["chin"]) & run(opaque, 0, False) & run(opaque, 0, True)
            & run(opaque, 1, False) & run(opaque, 1, True))
    dark = in_head & (grey <= DARK)
    white = in_head & ~dark & (grey > 200)
    iris = in_head & ~dark & ~white & bluish
    skin = in_head & ~dark & ~white & ~iris & ((rgb[..., 0] > SKIN_RED) | reg["face"]) | hole
    hair = in_head & ~dark & ~white & ~iris & ~skin
    line = dark & near(skin | white | iris) & (Y >= reg["brow"])  # the face's own lines

    top = Layer()
    top.put(hair, HAIR, hair_shade[hair])
    top.put(dark & ~line, HAIR, 3)
    top.put(line, FIXED, rgb=LINE)
    top.put(white, FIXED, rgb=WHITE)
    top.put(iris, IRIS, 1)
    # The eyes where the base face has them (the exports' eyes are dark, like hair).
    top.put(reg["eye_white"] & (in_head | hole), FIXED, rgb=WHITE)
    top.put(reg["iris"] & (in_head | hole), IRIS, 1)
    skin &= ~reg["eye_white"] & ~reg["iris"]
    base = np.sort(head.shade[head.mat == SKIN])
    ys_, xs_ = np.nonzero(skin)
    order = np.argsort(-grey[ys_, xs_], kind="stable")  # lightest first
    ranks = np.empty(len(order), int)
    ranks[order] = np.arange(len(order))
    top.mat[ys_, xs_] = SKIN
    top.shade[ys_, xs_] = base[(ranks * len(base)) // max(1, len(order))] if len(base) else 1

    solid = (body.mat > 0) | (under.mat > 0)
    below = spec["region"] & keep & ~in_head & ~(bluish & (grey > DARK)) & (grey <= HAIR_MID)
    back = below & ~solid & (Y >= NAPE)
    top.put(below & ~back, HAIR, hair_shade[below & ~back])
    behind = Layer()
    behind.put(back, HAIR, hair_shade[back])
    return top, behind if back.any() else None


HAIR_RED = 145  # in a coloured export's head: at or below (and not a line), hair; above, skin


def hair_only_from_export(spec, body_id, view, reg, body, hair):
    """Only the hair of a hair style drawn on another character (a new PixelLab character on the
    same template, with its own, bigger head and face): put on the crown of this one's bald head
    (lined up by the head's top row and middle), kept off the face (inside reg["hair"], or outside
    the head above the skull's middle), and shaded by brightness rank. Lines between strands stay, the outer one goes (the
    game draws its own)."""
    src = load_export(os.path.join(proto_dir(body_id), "hair", spec["export"] + ".zip"))[VIEWS[view]]
    grey, bluish, keep = canvas(src)
    rgb = np.zeros((C, C, 3), int)
    rgb[PAD:PAD + S, PAD:PAD + S] = src[..., :3]
    from scipy import ndimage
    zone = Y < NAPE
    dark = keep & zone & (grey <= DARK)
    # Skin is the light patches joined to the neck or to the (cool) whites of the eyes; light
    # patches inside the hair (its warm shine) are hair.
    light = keep & (grey > DARK) & ((rgb[..., 0] > HAIR_RED) | (grey > 200))
    eyes = light & (grey > 200) & (rgb[..., 2] >= rgb[..., 0])
    lab, _ = ndimage.label(light)
    skin = np.isin(lab, np.unique(lab[light & ((Y >= NAPE) | eyes)]))
    strands = keep & zone & ~dark & ~bluish & ~skin
    lab, n = ndimage.label(strands)
    sizes = ndimage.sum(strands, lab, range(1, n + 1))
    strands = np.isin(lab, [i + 1 for i, s_ in enumerate(sizes) if s_ >= 3]) if n else strands
    count = sum(np.roll(strands, d, (0, 1)) for d in ((0, 1), (1, 0), (0, -1), (-1, 0)))
    m = strands | (dark & (count >= 2))

    def head(mask):
        rows_ = np.nonzero((mask & zone).any(axis=1))[0]
        top = rows_.min()
        return top, np.nonzero(mask[top:top + 6].any(axis=0))[0].mean()
    base = (body.mat > 0) | (hair.mat > 0)
    (tb, xb), (te, xe) = head(base), head(keep)
    dy, dx = tb - te, int(round(xb - xe))
    m = np.roll(m, (dy, dx), (0, 1))
    g = np.roll(np.where(dark, 0, grey), (dy, dx), (0, 1))
    # Off the face; out past this head's outline only above the skull's middle (the bigger head's
    # hair would hang beside the cheeks).
    m &= reg["hair"] | (~base & (Y <= reg["skull"][1]))

    out = Layer()
    if m.any():
        cuts = np.percentile(g[m & (g > 0)], (85, 45, 12)) if (m & (g > 0)).any() else (255, 255, 255)
        sh = np.select([g >= cuts[0], g >= cuts[1], g >= cuts[2]], [0, 1, 2], 3)
        out.put(m, HAIR, sh[m])
        out.put(ndimage.binary_fill_holes(m) & ~m, HAIR, 3)  # gaps between strands: the scalp must not show
        # Nor the crown between the spikes: it takes the nearest strand's shade.
        crown = base & reg["hair"] & (Y <= tb + 3) & (out.mat == 0)
        _, (iy, ix) = ndimage.distance_transform_edt(out.mat == 0, return_indices=True)
        out.put(crown, HAIR, out.shade[iy[crown], ix[crown]])
    return out, None


LINE_MAX = 12    # in a "same" export: at or below, a line; darker hair tones stay hair
SCALP_GREY = 150 # the grey mannequin, where the base has hair: at or below, hair
DEEP_HAIR = 60   # the grey mannequin: at or below, hair even over the body's deepest shadows
SAME_SHIFT = 3   # how far a "same" export may sit from the base sprite, in pixels
SAME_SEED = {"grey": lambda r, g, b: (r + g + b) / 3 >= 195, "colour": lambda r, g, b: r >= 215}
_same = {}       # (body, export, view) -> (hair on top, hair behind, shade), found on the idle sprite


def hairish(rgb, source):
    """Hair-coloured pixels of a "same" export: the grey mannequin's hair is darker than its skin
    ever gets; the coloured one's is browner (less red, more green in it) than skin."""
    r, g, b = (rgb[..., i].astype(float) for i in range(3))
    grey = (r + g + b) / 3
    if source == "grey":
        return (grey > LINE_MAX) & (grey <= 105)
    rr = np.maximum(r, 1)
    brown = ((r <= 130) & (g / rr >= 0.44)) | ((r < 180) & (g / rr >= 0.52) & (b / rr < 0.38))
    return (grey > LINE_MAX) & (b <= r + 5) & ((r <= 112) | brown)


def hair_same_character(spec, body_id, view, reg, head, body, under, hair):
    """Only the hair of a style drawn on this very character (PixelLab: the hair changed on the
    south sprite, the other rotations redrawn from it), so the head is the same size and sits
    within a pixel or two of the base: lined up by the body below the neck. Hair is told by colour
    (hairish), plus the lines between strands and the shine inside it; only what hangs together
    with the hair on the head counts, so shadows on the body stay out. On the face it must hang
    from the hair above (a fringe), never cover the eyes. Hair outside the idle body's silhouette
    from the nape down goes behind the body. Returns the head with the hair on it, and the hair
    behind. Found once, on the idle sprite (the first call), and
    reused for the walk frames, whose heads are lined up with it."""
    key = (body_id, spec["export"], view)
    if key not in _same:
        from scipy import ndimage
        src = load_export(os.path.join(proto_dir(body_id), "hair", spec["export"] + ".zip"))[VIEWS[view]]
        source = BODIES[body_id]["source"]
        rgb = np.zeros((C, C, 3), int)
        rgb[PAD:PAD + S, PAD:PAD + S] = src[..., :3]
        opaque = np.zeros((C, C), bool)
        opaque[PAD:PAD + S, PAD:PAD + S] = src[..., 3] > 127
        grey = rgb.mean(axis=2)
        line = opaque & (grey <= LINE_MAX)
        keep = opaque & ~(near(~opaque) & line)  # without the sprite's own outline
        h = keep & hairish(rgb, source)
        light = keep & ~h & ~line

        # Lined up by the head: its skin over the base face's skin and inside the base silhouette,
        # its eyes on the base's eyes; the body below the neck has a smaller say (PixelLab redraws
        # the head a pixel or two off the body).
        base = (body.mat > 0) | (under.mat > 0) | (head.mat > 0) | (hair.mat > 0)
        face_skin = ((body.mat == SKIN) | (head.mat == SKIN)) & ~reg["hair"] & (Y < NAPE)
        eyes = reg["iris"] | reg["eye_white"]
        eye_like = opaque & (line | (grey > 225) | (rgb[..., 2] > rgb[..., 0] + 5))
        best = None
        for dy in range(-SAME_SHIFT, SAME_SHIFT + 1):
            for dx in range(-SAME_SHIFT, SAME_SHIFT + 1):
                s = np.roll(light, (dy, dx), (0, 1))
                up, low = s & (Y < NAPE), s & (Y >= NAPE + 2)
                score = ((up & face_skin).sum() - (up & ~base).sum()
                         + 4 * (np.roll(eye_like, (dy, dx), (0, 1)) & eyes).sum()
                         + 0.2 * ((low & base).sum() - (low & ~base).sum()) - 0.1 * (abs(dx) + abs(dy)))
                if best is None or score > best[0]:
                    best = (score, dy, dx)
        shift = lambda a: np.roll(a, best[1:], (0, 1))  # noqa: E731
        h, line, light, keep, grey = shift(h), shift(line), shift(light), shift(keep), shift(grey)
        seed = shift(opaque & SAME_SEED[source](*(rgb[..., i].astype(float) for i in range(3))))
        if source == "grey":
            # The mannequin's deepest skin shadows (the far leg seen from behind, the spine) are
            # as dark as hair's lighter tones: where the base body has one, only the export's
            # darkest pixels are hair (a braid down the back), the rest is that shadow.
            h &= ~((body.mat == SKIN) & (body.shade == 3) & (Y >= NAPE) & (grey > DEEP_HAIR))
            # Where the base has hair, the mannequin's mid greys are hair too (shaved sides, shine).
            h |= keep & ~line & reg["hair"] & (Y < NAPE) & (grey <= SCALP_GREY)
            light &= ~h

        # Shine: light patches with no plain skin in them, walled in by hair (a limb in shadow is
        # walled in by lines).
        lab, n = ndimage.label(light)
        shine = np.zeros((C, C), bool)
        for i in range(1, n + 1):
            patch = lab == i
            if (patch & seed).any():
                continue
            rim = near(patch) & ~patch & shift(opaque)
            need = 0.25 if patch.sum() <= 12 else 0.5  # dreads: small patches between the lines
            if rim.any() and (rim & (h | line)).sum() >= 0.8 * rim.sum() and (rim & h).sum() >= need * rim.sum():
                shine |= patch
        h |= shine
        count = sum(np.roll(h, d, (0, 1)) for d in ((0, 1), (1, 0), (0, -1), (-1, 0)))
        m = h | (line & keep & (count >= 2))

        face = ((body.mat > 0) | (head.mat > 0)) & ~reg["hair"] & (Y < NAPE)
        m &= ~(face & line) & ~reg["iris"] & ~reg["eye_white"]
        # A braid beside the neck joins the head across the face's outline: in a coloured export
        # (where no skin shadow is hair-coloured) the lines next to hair count for joining.
        joined = m | (line & near(h)) if source == "colour" else m
        lab, n = ndimage.label(joined, np.ones((3, 3)))
        m &= np.isin(lab, np.unique(lab[m & (Y < NAPE) & ~face]))
        holes = ndimage.binary_fill_holes(m) & ~m
        lab, n = ndimage.label(holes)
        sizes = ndimage.sum(holes, lab, range(1, n + 1))
        gaps = np.isin(lab, [i + 1 for i, s_ in enumerate(sizes) if s_ <= 8]) & ~face

        sh = np.full((C, C), 3, np.uint8)
        tone = m & ~line
        if tone.any():
            cuts = np.percentile(grey[tone], (85, 45, 12))
            sh = np.select([grey >= cuts[0], grey >= cuts[1], grey >= cuts[2]], [0, 1, 2], 3).astype(np.uint8)
            sh[line | gaps] = 3
        m |= gaps
        back = m & ~((body.mat > 0) | (under.mat > 0) | (head.mat > 0)) & (Y >= NAPE)
        _same[key] = (m & ~back, back, sh, ~keep)
    top_m, back_m, sh, outside = _same[key]
    top, behind = Layer(), Layer()
    top.put(top_m, HAIR, sh[top_m])
    behind.put(back_m, HAIR, sh[back_m])
    # The bald scalp is as big as the base hair: what sticks out of this style's own silhouette
    # goes, and so do the head's lines out there (the base hair's edge beside the neck).
    trimmed = head.copy()
    trimmed.put(outside & (reg["hair"] & (head.mat > 0) | (head.mat == FIXED) & (Y < NAPE)), 0)
    return merged(trimmed, top), behind if back_m.any() else None


def has_style(reg, style, own):
    """Whether a view can draw a hair style (a new view starts with just a few; the game shows
    another view for the rest)."""
    return (style == own or style in reg.get("styles", {}) or (style == "buzz" and "hairline" in reg)
            or (style == "spiky" and "spikes" in reg))


def hair_style(style, own, reg, hair, body):
    """The style's hair on top of the body and the hair behind it (None if there is none).

    Styles other than the sprite's own and the coded "buzz"/"spiky" come from reg["styles"]:
      base    "own" (the sprite's hair, default), "cap" (smooth hair over the skull down to
              reg["capline"]), "buzz", or "none";
      cut     mask of base hair to drop;
      add     hair on top, under: hair behind the body. Items are (shape, light[, "over"]): the
              shape is a polygon (list of points) or an ellipse (cx, cy, rx, ry); light is the
              ellipse that shades it (None: the shape's own ellipse, or the skull); "over" paints
              over hair already there and gives the shape a dark rim, so it reads as a separate
              lump (a bun, a braid's links);
      spikes  triangles like reg["spikes"]."""
    if style == own:
        return hair.copy(), None
    if style in reg.get("styles", {}):
        spec = reg["styles"][style]
        base = spec.get("base", "own")
        if base == "own":
            out = hair.copy()
        elif base == "cap":
            out = cap(reg)
        elif base == "buzz":
            out, _ = hair_style("buzz", own, reg, hair, body)
        else:
            out = Layer()
        if "cut" in spec:
            out.put(spec["cut"](), 0)
        for item in spec.get("add", []):
            paint(out, reg, *item)
        draw_spikes(out, spec.get("spikes", []))
        under = None
        if spec.get("under"):
            under = Layer()
            for item in spec["under"]:
                paint(under, reg, *item)
        return out, under
    if style == "buzz":
        d, r = facing(*reg["skull"])
        hairline = np.vectorize(reg["hairline"])(X)
        m = (r <= 1) & reg["hair"] & (Y <= hairline) & ((body.mat > 0) | (hair.mat > 0))
        sh = lit_shade(d, (0.6, 0.0, -0.45))
        sh = np.maximum(sh, 1)  # close crop: no shine
        sh[(sh == 1) & ((X * 3 + Y * 2) % 5 == 0)] = 2  # stubble
        sh[m & (Y == hairline)] = 3
        out = Layer()
        out.put(m, HAIR, sh[m])
        return out, None
    if style == "spiky":
        out = hair.copy()
        draw_spikes(out, reg["spikes"])
        return out, None
    raise ValueError(style)


def draw_spikes(out, spikes):
    for a, b, tip in spikes:
        m = triangle(a, b, tip) & (out.mat == 0)
        mid = np.array(((a[0] + b[0]) / 2, (a[1] + b[1]) / 2))
        axis = np.array(tip, float) - mid
        # Which side of the spike's axis faces the light.
        side = (X + 0.5 - mid[0]) * axis[1] - (Y + 0.5 - mid[1]) * axis[0]
        lit = side * (LIGHT[0] * axis[1] - LIGHT[1] * axis[0]) > 0
        sh = np.where(lit, 1, 2).astype(np.uint8)
        near_tip = np.hypot(X + 0.5 - tip[0], Y + 0.5 - tip[1]) < 2.2
        sh[near_tip & lit] = 0
        out.put(m, HAIR, sh[m])


def cap(reg):
    """Smooth hair hugging the skull (reg["cap"] ellipse) down to the hairline reg["capline"],
    combed back: the strands run diagonally."""
    d, r = facing(*reg["cap"])
    line = np.vectorize(reg["capline"])(X)
    m = (r <= 1) & (Y <= line)
    sh = lit_shade(d, (0.5, -0.05, -0.55)).astype(int)
    sh[((X + Y // 2) % 3 == 0) & (sh < 3) & (sh > 0)] += 1
    sh[m & (Y == line)] = np.maximum(sh[m & (Y == line)], 2)
    out = Layer()
    out.put(m, HAIR, sh[m].astype(np.uint8))
    return out


def paint(out, reg, shape, light=None, mode="fill"):
    if isinstance(shape, tuple):
        mask = ellipse(*shape)
        light = light or shape
    else:
        mask = polygon(shape)
        light = light or reg["skull"]
    if mode == "over":
        out.put(mask, 0)
    hair_mass(out, mask, light, strands=mode != "over")
    if mode == "over":
        rim = mask & ~(np.roll(mask, 1, 0) & np.roll(mask, -1, 0) & np.roll(mask, 1, 1) & np.roll(mask, -1, 1))
        lower = rim & (Y + 0.5 > light[1])  # the rim's lower half: a shadow under the lump
        out.shade[lower] = 3


def hair_mass(out, mask, light, strands=True):
    """Fills `mask` (where `out` is still empty) with hair lit like the ellipse `light`, with
    darker strands every third column and dark tips at the bottom."""
    d, _ = facing(*light)
    sh = lit_shade(d, (0.5, 0.0, -0.55)).astype(int)
    if strands:
        sh[(X % 3 == 0) & (sh < 3)] += 1
    tips = mask & ~np.roll(mask, -1, 0)
    sh[tips] = np.maximum(sh[tips], 2)
    m = mask & (out.mat == 0)
    out.put(m, HAIR, sh[m].astype(np.uint8))


def polygon(points):
    from PIL import ImageDraw
    img = Image.new("L", (C, C))
    ImageDraw.Draw(img).polygon([(p[0] + PAD, p[1] + PAD) for p in points], fill=1)
    return np.array(img, bool)


def triangle(a, b, c):
    return polygon((a, b, c))


# ------------------------------------------------------------------ builds
# A build reshapes the figure: per side of the body, whole pixels added (or taken, if negative)
# at the levels of reg["shape"]["rows"], linearly in between; a pair (left, right) when one side
# bulges more (the belly and bust towards where the character faces). "arms" thickens the arms,
# "muscles" draws reg["muscles"] (1 toned, 2 strong), "belly" shades reg["belly"].
BUILDS = {
    "normal": {},
    # female
    "slim": {"shoulders": -1, "chest": -1, "waist": -1, "hips": -1, "thighs": -1},
    "curvy": {"chest": (0, 2), "waist": 1, "hips": 2, "thighs": 2, "knees": 1, "calves": 1, "arms": 1},
    "strong": {"shoulders": 2, "chest": 1, "waist": 1, "hips": 1, "thighs": 1, "knees": 1, "calves": 1,
               "arms": 1, "muscles": 2},
    # both
    "athletic": {"shoulders": 1, "chest": (0, 1), "thighs": 1, "muscles": 1},
    # male
    "lean": {"shoulders": -1, "chest": -1, "waist": -1, "hips": -1, "thighs": -1, "muscles": 1},
    "heavy": {"shoulders": 1, "chest": 2, "waist": (2, 4), "hips": (2, 3), "thighs": 2, "knees": 1, "calves": 1,
              "arms": 1, "belly": True},
    "muscular": {"shoulders": 3, "chest": (2, 3), "waist": 1, "thighs": 1, "knees": 1, "calves": 1, "arms": 1,
                 "muscles": 2},
}


def add_muscles(body, ellipses, strength):
    """Each muscle gets a shaded rim on the side away from the light and a lit spot towards it."""
    delta = np.zeros((C, C), int)
    for cx, cy, rx, ry in ellipses:
        d, r = facing(cx, cy, rx, ry)
        inside = r <= 1
        shadow = inside & (d < -0.2) & (r > (0.55 if strength == 1 else 0.4))
        light = inside & (d > 0.3) & (r < 0.8)
        delta[light & (delta == 0)] = -1
        delta[shadow] = np.maximum(delta[shadow], 1)
    skin = body.mat == SKIN
    body.shade[skin] = np.clip(body.shade[skin].astype(int) + delta[skin], 0, 3)


def side_profile(shape, spec):
    """{row: (left, right)} pixels to add per side, for every row between the neck and the ankles."""
    keys = sorted(shape["rows"].items(), key=lambda kv: kv[1])
    vals = []
    for name, y in keys:
        v = 0 if name in ("neck", "ankles") else spec.get(name, 0)
        if isinstance(v, tuple) and shape.get("even"):  # seen straight on, a bulge shows on both sides
            v = (v[0] + v[1]) / 2
        vals.append((y, v if isinstance(v, tuple) else (v, v)))
    out = {}
    for (y0, v0), (y1, v1) in zip(vals, vals[1:]):
        for y in range(y0, y1 + 1):
            t = (y - y0) / max(1, y1 - y0)
            out[y] = tuple(int(math.copysign(math.floor(abs(a + (b - a) * t) + 0.5), a + (b - a) * t))
                           for a, b in zip(v0, v1))
    return out


def shift_row(arrays, y, x, side, n):
    """Adds n copies of column x to row y, pushing what lies beyond it (left of it for "L", right
    for "R") outwards; a negative n removes the n columns just beyond x, pulling the rest in."""
    for a in arrays:
        row = a[y].copy()
        if n > 0 and side == "L":
            a[y, :x + 1 - n] = row[n:x + 1]
            a[y, x + 1 - n:x + 1] = row[x]
        elif n > 0:
            a[y, x + n:] = row[x:C - n]
            a[y, x:x + n] = row[x]
        elif n < 0 and side == "L":
            k = -n
            a[y, k:x] = row[:x - k]
            a[y, :k] = 0
        elif n < 0:
            k = -n
            a[y, x + 1:C - k] = row[x + 1 + k:]
            a[y, C - k:] = 0


def reshape(layers, pm, reg, spec):
    """Reshapes the figure for a build (BUILDS). The arms are lifted off first: the torso and legs
    get their columns added or taken (inside the torso at reg["shape"]["left"/"right"], at each
    leg's middle below the hips), then each arm goes back thickened by spec["arms"], moved out
    as far as the torso grew at the shoulder, or row by row further where it grew more. The near arm covers the body, the far arm tucks behind it."""
    shape = reg["shape"]
    prof = side_profile(shape, spec)
    content = lambda: np.any([l.mat > 0 for l in layers], axis=0)  # noqa: E731,E741
    arms = {}
    solid = content()
    for arm in (NEAR_ARM, FAR_ARM):
        m = (pm == arm) & solid
        lifted = [l.copy() for l in layers]
        for l, src in zip(lifted, layers):
            l.put(~m, 0)
            src.put(m, 0)
        arms[arm] = (m, lifted)
    arrays = [pm] + [a for l in layers for a in (l.mat, l.shade, l.rgb)]
    leg_l, leg_r = shape["legs"]  # the leg on the left and on the right of the picture
    for ys_, (nl, nr) in prof.items():
        y = ys_ + PAD
        if ys_ < shape["legs_from"]:
            if nl:
                shift_row(arrays, y, shape["left"] + PAD, "L", nl)
            if nr:
                shift_row(arrays, y, shape["right"] + PAD, "R", nr)
            continue
        solid = content()
        for leg, side, n in ((leg_l, "L", nl), (leg_r, "R", nr)):
            xs_ = np.nonzero((pm[y] == leg) & solid[y])[0]
            if n and len(xs_):
                shift_row(arrays, y, (xs_.min() + xs_.max()) // 2, side, n)
    for arm in (FAR_ARM, NEAR_ARM):
        m, lifted = arms[arm]
        if not m.any():
            continue
        rows_ = np.nonzero(m.any(axis=1))[0]
        cx = np.nonzero(m.any(axis=0))[0].mean() - PAD
        side = "L" if cx < (shape["left"] + shape["right"]) / 2 else "R"
        grow = {y: prof.get(y - PAD, (0, 0))[0 if side == "L" else 1] for y in rows_}
        am = m.astype(np.uint8)
        arr = [am] + [a for l in lifted for a in (l.mat, l.shade, l.rgb)]
        if spec.get("arms"):
            for y in rows_:
                xs_ = np.nonzero(am[y])[0]
                shift_row(arr, y, (xs_.min() + xs_.max()) // 2, side, spec["arms"])
        # The arm hangs from the shoulder (moved as the torso grew there); lower down it bows out
        # around a belly or hips that grew more, and leaves a gap beside a waist that grew less.
        moved_m = np.zeros((C, C), bool)
        moved_l = [l.copy() for l in lifted]
        for y in rows_:
            d = max(grow[rows_[0]], grow[y])
            dx = -d if side == "L" else d
            moved_m[y] = np.roll(am[y], dx) > 0
            for l, src in zip(moved_l, lifted):
                l.mat[y], l.shade[y], l.rgb[y] = np.roll(src.mat[y], dx), np.roll(src.shade[y], dx), np.roll(src.rgb[y], dx, axis=0)
        if arm == FAR_ARM and not shape.get("even"):  # straight on, both arms hang free of the body
            moved_m &= ~content()
        for l, src in zip(layers, moved_l):
            l.mat[moved_m], l.shade[moved_m], l.rgb[moved_m] = src.mat[moved_m], src.shade[moved_m], src.rgb[moved_m]
        pm[moved_m] = arm


# ------------------------------------------------------------------ walk cycle drawn by PixelLab
# PixelLab's "Animate" of the same character: a GIF per rotation in <proto>/<BODIES "walk">, 6
# frames (rotations PixelLab did not animate are made by synth_walk.py from her own pixels). Every frame is lined up with the idle sprite by the head, so the head regions above fit
# it as they are. Drawn by hand per frame (source coordinates, read off a text dump of the frame):
#   left, right  the arm on the left and on the right of the picture: rows y0..y1 at or left of x
#                (at or right of x for "right"), as (y0, y1, x), or columns x0..x1 of those rows,
#                as (y0, y1, x0, x1), where the arm is in front of the body;
#   split        where the legs part: from shape "legs_from" down, pixels at or left of x(y) (linear
#                between the points (y, x)) are the leg on the left;
#   torso        the torso's shape "left"/"right" columns (where a build adds or takes columns);
#                the torso's muscles and belly move with "left".
WALK = {"male": {
    "front": [
        {"left": [(26, 29, 26), (30, 42, 25), (43, 44, 26)], "right": [(27, 38, 37)],
         "split": [(40, 32), (51, 32), (52, 30)], "torso": (27, 33)},
        {"left": [(26, 27, 27), (28, 30, 26), (31, 38, 25), (39, 41, 26), (42, 43, 25)], "right": [(26, 33, 37), (39, 43, 40)],
         "split": [(40, 31)], "torso": (27, 33)},
        {"left": [(26, 26, 27), (27, 29, 26), (30, 38, 25), (39, 39, 26), (40, 40, 27), (41, 43, 26), (44, 44, 23)],
         "right": [(28, 36, 36), (43, 48, 39)], "split": [(40, 30)], "torso": (27, 32)},
        {"left": [(26, 26, 26), (27, 27, 25), (28, 28, 24), (29, 37, 23), (38, 38, 24), (39, 39, 25), (40, 41, 23),
                  (42, 42, 24), (43, 43, 25)],
         "right": [(26, 27, 37), (28, 32, 36), (33, 40, 37)], "split": [(40, 31), (53, 31), (54, 29)], "torso": (26, 32)},
        {"left": [(25, 27, 25), (28, 28, 24), (29, 29, 23), (30, 37, 22), (38, 38, 23), (39, 43, 24)], "right": [(25, 40, 37)],
         "split": [(40, 31), (45, 31), (46, 27)], "torso": (25, 32)},
        {"left": [(25, 27, 26), (28, 29, 25), (30, 38, 24), (39, 43, 25)], "right": [(25, 32, 37), (33, 39, 38)],
         "split": [(40, 32), (51, 32), (52, 31)], "torso": (27, 33)},
    ],
    "back": [
        {"left": [(23, 42, 25)], "right": [(26, 34, 36), (35, 37, 37), (38, 43, 39)],
         "split": [(41, 31), (53, 31), (54, 30)], "torso": (28, 31)},
        {"left": [(23, 28, 25), (29, 31, 26), (32, 33, 25)], "right": [(26, 44, 34)],
         "split": [(41, 30)], "torso": (28, 30)},
        {"left": [(23, 34, 25)], "right": [(26, 44, 33)],
         "split": [(41, 30)], "torso": (27, 29)},
        {"left": [(23, 40, 24)], "right": [(26, 36, 36), (37, 43, 37)],
         "split": [(41, 30), (55, 30), (56, 28)], "torso": (27, 31)},
        {"left": [(23, 27, 24), (28, 28, 25), (29, 40, 24)], "right": [(26, 28, 36), (29, 44, 37)],
         "split": [(41, 36), (48, 36), (49, 32)], "torso": (27, 32)},
        {"left": [(23, 28, 25), (29, 40, 24)], "right": [(26, 34, 36), (35, 43, 38)],
         "split": [(41, 31), (46, 31), (47, 30), (53, 30), (54, 29)], "torso": (28, 32)},
    ],
}, "female": {
    # Her arms take the dark line next to the body, like her idle parts.
    "front": [
        {"left": [(22, 30, 29), (31, 40, 28), (41, 45, 29)], "right": [(24, 34, 38), (35, 37, 39), (38, 40, 40), (41, 42, 41)],
         "split": [(40, 33)], "torso": (30, 35)},
        {"left": [(21, 34, 29), (35, 36, 30), (37, 39, 31), (40, 44, 29, 33)], "right": [],
         "split": [(40, 31)], "torso": (31, 35)},
        {"left": [(21, 31, 29), (32, 34, 28), (35, 36, 29), (37, 40, 30), (41, 41, 31), (42, 43, 32), (44, 44, 31), (45, 45, 30)],
         "right": [], "split": [(40, 33)], "torso": (31, 35)},
        {"left": [(21, 26, 29), (27, 30, 28), (31, 31, 27), (32, 39, 26), (40, 41, 27), (42, 44, 26)],
         "right": [(26, 35, 39), (36, 36, 40), (37, 41, 41)], "split": [(40, 36), (51, 36), (53, 34), (56, 33)], "torso": (30, 35)},
        {"left": [(21, 29, 28), (30, 37, 26), (38, 44, 24)], "right": [(22, 29, 39), (30, 41, 40)],
         "split": [(40, 31), (48, 31), (49, 30), (52, 31)], "torso": (30, 35)},
        {"left": [(21, 29, 28), (30, 30, 27), (31, 31, 26), (32, 33, 27), (34, 41, 26), (42, 44, 25)],
         "right": [(26, 33, 39), (34, 41, 40)], "split": [(40, 35), (49, 35), (50, 34)], "torso": (30, 35)},
    ],
    # Straight down (PixelLab). Read off text dumps of the frames by scanning each row from the edge:
    # an arm reaches through its skin up to and with the line next to the body; below the hips only
    # a hand that sticks out past the legs counts.
    "south": [
        {"left": [(21, 28, 25), (29, 31, 24), (32, 36, 23), (37, 38, 22), (39, 42, 23), (43, 44, 22), (45, 45, 21)], "right": [(21, 21, 37), (22, 22, 41), (23, 30, 37), (31, 32, 38), (33, 33, 37), (34, 34, 38), (35, 40, 39), (41, 41, 40), (42, 42, 39), (43, 44, 40)],
         "split": [(41, 30), (43, 31), (53, 32)], "torso": (27, 35)},
        {"left": [(21, 28, 26), (29, 30, 25), (31, 36, 24), (37, 39, 23), (40, 42, 24), (43, 44, 23), (45, 45, 22)], "right": [(21, 29, 38), (30, 31, 37), (32, 34, 38), (35, 40, 39)],
         "split": [(41, 31), (55, 32)], "torso": (28, 36)},
        {"left": [(21, 26, 26), (27, 29, 25), (30, 36, 24), (37, 38, 23), (39, 42, 24), (43, 43, 23), (44, 44, 22)], "right": [(21, 29, 38), (30, 31, 37), (32, 34, 38), (35, 41, 39)],
         "split": [(41, 31), (55, 32)], "torso": (28, 36)},
        {"left": [(21, 30, 25), (31, 34, 24), (35, 35, 23), (36, 43, 22), (44, 44, 21)], "right": [(21, 28, 37), (29, 30, 38), (31, 33, 39), (34, 35, 40), (36, 43, 41), (44, 44, 42)],
         "split": [(41, 32), (47, 31), (53, 32), (54, 31), (55, 32), (58, 31)], "torso": (27, 35)},
        {"left": [(21, 28, 25), (29, 30, 24), (31, 33, 23), (34, 35, 22), (36, 40, 21), (41, 41, 20)], "right": [(21, 28, 37), (29, 31, 38), (32, 36, 39), (37, 43, 40), (44, 44, 41), (45, 45, 32)],
         "split": [(41, 31), (45, 32), (48, 31)], "torso": (27, 35)},
        {"left": [(21, 28, 25), (29, 31, 24), (32, 33, 23), (34, 38, 22), (39, 39, 23), (40, 40, 21), (41, 42, 23), (43, 43, 22), (44, 44, 21)], "right": [(21, 30, 37), (31, 33, 38), (34, 42, 39), (43, 44, 40)],
         "split": [(41, 31), (46, 32), (52, 31), (53, 32), (54, 31)], "torso": (27, 35)},
    ],
    # PixelLab. Where the far arm hides behind her back, it stops at the back's line.
    "back": [
        {"left": [(21, 22, 27), (23, 26, 26), (27, 28, 27), (29, 29, 28), (30, 32, 29), (33, 33, 28), (34, 34, 25), (35, 37, 26), (38, 40, 27), (41, 41, 30)], "right": [(21, 21, 36), (22, 26, 35), (27, 29, 36), (30, 34, 37), (35, 37, 38), (38, 41, 39), (42, 42, 40)],
         "split": [(45, 34), (46, 35), (47, 34), (48, 33), (49, 34), (53, 33), (55, 32), (57, 34), (58, 32)], "torso": (30, 34)},
        {"left": [(21, 21, 27), (22, 26, 26), (27, 28, 27), (29, 29, 28), (30, 30, 29), (31, 32, 29), (33, 33, 27), (34, 35, 26), (36, 37, 25), (38, 38, 26), (39, 40, 27)], "right": [(21, 21, 36), (22, 28, 35), (29, 39, 34), (40, 40, 38)],
         "split": [(41, 34), (42, 32), (46, 34)], "torso": (30, 34)},
        {"left": [(21, 22, 28), (23, 26, 27), (27, 28, 28), (29, 29, 29), (30, 32, 30), (33, 33, 29), (34, 34, 27), (35, 35, 25), (36, 37, 26), (38, 39, 27), (40, 40, 28)], "right": [(21, 21, 37), (22, 28, 36), (29, 37, 35), (38, 40, 39)],
         "split": [(41, 35), (42, 33), (46, 35), (47, 34)], "torso": (31, 35)},
        {"left": [(21, 22, 27), (23, 26, 26), (27, 27, 27), (28, 29, 28), (30, 34, 27), (35, 39, 26), (40, 40, 28)], "right": [(21, 21, 36), (22, 26, 35), (27, 28, 36), (29, 34, 37), (35, 36, 38), (37, 37, 39), (38, 41, 40), (42, 42, 41), (43, 43, 40)],
         "split": [(47, 33), (49, 32)], "torso": (30, 34)},
        {"left": [(21, 22, 27), (23, 26, 26), (27, 27, 27), (28, 28, 28), (29, 29, 27), (30, 30, 26), (31, 32, 25), (33, 34, 24), (35, 36, 23), (37, 38, 24), (39, 39, 22), (40, 40, 24), (41, 41, 23)], "right": [(21, 21, 36), (22, 26, 35), (27, 27, 36), (28, 29, 38), (30, 30, 39), (31, 32, 40), (33, 34, 41), (35, 35, 42), (36, 36, 44), (37, 37, 45), (38, 39, 46), (40, 40, 47)],
         "split": [(43, 31), (48, 36), (50, 35), (53, 34)], "torso": (31, 35)},
        {"left": [(21, 22, 27), (23, 26, 26), (27, 27, 27), (28, 29, 28), (30, 32, 27), (33, 33, 26), (34, 34, 25), (35, 35, 26), (36, 36, 25), (37, 40, 26), (41, 41, 27)], "right": [(21, 21, 36), (22, 26, 35), (27, 27, 36), (28, 30, 37), (31, 34, 38), (35, 35, 39), (36, 37, 40), (38, 38, 41), (39, 40, 42), (41, 41, 43), (42, 42, 44)],
         "split": [(41, 28), (47, 33), (52, 31), (54, 30)], "torso": (30, 34)},
    ],
    # Made by synth_walk.py: her north sprite on the south walk's mirrored legs.
    "north": [
        {"left": [(21, 29, 25), (30, 30, 24), (31, 35, 23), (36, 36, 22), (37, 41, 21), (42, 42, 22), (43, 43, 21)], "right": [(21, 29, 37), (30, 30, 38), (31, 35, 39), (36, 36, 40), (37, 41, 41), (42, 42, 40), (43, 43, 41), (44, 44, 40)],
         "split": [(42, 31), (43, 32), (47, 31), (52, 32), (58, 31)], "torso": (27, 35)},
        {"left": [(21, 29, 25), (30, 30, 24), (31, 35, 23), (36, 36, 22), (37, 41, 21), (42, 42, 22), (43, 43, 21)], "right": [(21, 29, 37), (30, 30, 38), (31, 35, 39), (36, 36, 40), (37, 41, 41), (42, 42, 40), (43, 43, 41), (44, 44, 39), (45, 45, 40)],
         "split": [(42, 31), (43, 32), (44, 31), (52, 32), (53, 31)], "torso": (27, 35)},
        {"left": [(21, 29, 25), (30, 30, 24), (31, 35, 23), (36, 36, 22), (37, 41, 21), (42, 42, 22), (43, 43, 21)], "right": [(21, 29, 37), (30, 30, 38), (31, 35, 39), (36, 36, 40), (37, 41, 41), (42, 42, 40), (43, 43, 41), (44, 44, 40)],
         "split": [(42, 31), (43, 32), (44, 31), (46, 32)], "torso": (27, 35)},
        {"left": [(21, 29, 25), (30, 30, 24), (31, 35, 23), (36, 36, 22), (37, 41, 21), (42, 42, 22), (43, 43, 21)], "right": [(21, 29, 37), (30, 30, 38), (31, 35, 39), (36, 36, 40), (37, 41, 41), (42, 42, 40), (43, 43, 41)],
         "split": [(42, 31), (43, 32), (44, 31), (53, 32)], "torso": (27, 35)},
        {"left": [(21, 29, 25), (30, 30, 24), (31, 35, 23), (36, 36, 22), (37, 41, 21), (42, 42, 22), (43, 43, 21)], "right": [(21, 29, 37), (30, 30, 38), (31, 33, 39), (34, 34, 40), (35, 39, 41), (40, 40, 40), (41, 41, 41)],
         "split": [(42, 31), (43, 32), (44, 31), (55, 32)], "torso": (27, 35)},
        {"left": [(21, 29, 25), (30, 30, 24), (31, 35, 23), (36, 36, 22), (37, 41, 21), (42, 42, 22), (43, 43, 21)], "right": [(21, 29, 37), (30, 30, 38), (31, 35, 39), (36, 36, 40), (37, 41, 41), (42, 42, 40), (43, 43, 41)],
         "split": [(42, 31), (43, 32), (56, 31)], "torso": (27, 35)},
    ],
    # Made by synth_walk.py: the arm and legs are where it turned them (its PARTS); the torso stays.
    "side": [
        {"left": [(23, 27, 27, 30), (28, 35, 26, 30), (36, 36, 27, 30), (37, 39, 26, 30), (40, 43, 27, 31), (44, 45, 28, 31)], "right": [],
         "split": [(41, 34), (45, 33), (46, 32), (49, 31), (50, 30), (54, 29), (55, 28), (56, 29), (58, 30), (62, 31)], "torso": (32, 35)},
        {"left": [(23, 24, 27, 30), (25, 26, 26, 29), (27, 29, 25, 29), (30, 34, 24, 28), (35, 35, 24, 27), (36, 43, 23, 27), (44, 44, 23, 26), (45, 45, 25, 26)], "right": [],
         "split": [(41, 33), (42, 34), (45, 33), (46, 32), (47, 31), (50, 30), (54, 29), (56, 30), (59, 31), (62, 32)], "torso": (32, 35)},
        {"left": [(23, 24, 27, 30), (25, 26, 26, 29), (27, 29, 25, 29), (30, 34, 24, 28), (35, 35, 24, 27), (36, 43, 23, 27), (44, 44, 23, 26), (45, 45, 25, 26)], "right": [],
         "split": [(41, 33), (42, 34), (45, 33), (46, 32), (47, 31), (50, 30), (53, 29), (56, 30), (57, 31), (61, 31)], "torso": (32, 35)},
        {"left": [(23, 27, 27, 30), (28, 35, 26, 30), (36, 36, 27, 30), (37, 39, 26, 30), (40, 43, 27, 31), (44, 45, 28, 31)], "right": [],
         "split": [(41, 34), (45, 33), (46, 32), (49, 31), (50, 30), (54, 29), (55, 28), (56, 29), (58, 30), (62, 31)], "torso": (32, 35)},
        {"left": [(23, 23, 28, 30), (24, 24, 27, 30), (25, 25, 27, 31), (26, 28, 28, 31), (29, 29, 27, 31), (30, 33, 28, 32), (34, 34, 28, 33), (35, 35, 29, 33), (36, 37, 30, 33), (38, 38, 29, 33), (39, 39, 30, 34), (40, 40, 30, 35), (41, 42, 31, 35), (43, 44, 32, 35), (45, 45, 33, 33)], "right": [],
         "split": [(41, 33), (42, 34), (45, 33), (46, 32), (47, 31), (50, 30), (54, 29), (56, 30), (59, 31), (62, 32)], "torso": (32, 35)},
        {"left": [(23, 23, 28, 30), (24, 24, 27, 30), (25, 25, 27, 31), (26, 28, 28, 31), (29, 29, 27, 31), (30, 33, 28, 32), (34, 34, 28, 33), (35, 35, 29, 33), (36, 37, 30, 33), (38, 38, 29, 33), (39, 39, 30, 34), (40, 40, 30, 35), (41, 42, 31, 35), (43, 44, 32, 35), (45, 45, 33, 33)], "right": [],
         "split": [(41, 33), (42, 34), (45, 33), (46, 32), (47, 31), (50, 30), (53, 29), (56, 30), (57, 31), (61, 31)], "torso": (32, 35)},
    ],
}}
HEAD_ROWS = 22  # source rows of the head, to line a walk frame up with the idle sprite


def load_walk(body_id, rot):
    """The frames of the walk GIF of a rotation (RGBA arrays), [] if there is none. BODIES "walk"
    names the folder, or folders in order (PixelLab's own, then synth_walk.py's)."""
    folders = BODIES[body_id]["walk"]
    for folder in (folders,) if isinstance(folders, str) else folders:
        folder = os.path.join(proto_dir(body_id), folder)
        name = next((n for n in os.listdir(folder) if n.endswith(f"_{rot}.gif")), None)
        if name is not None:
            break
    else:
        return []
    im = Image.open(os.path.join(folder, name))
    frames = []
    for i in range(im.n_frames):
        im.seek(i)
        frames.append(np.array(im.convert("RGBA")))
    return frames


def line_up(idle, frame):
    """(ox, oy): where the idle sprite's head is in `frame`, so frame[oy:oy + S, ox:ox + S] has it
    where the idle sprite has it."""
    head = idle[:HEAD_ROWS]
    a = head[..., 3] > 127
    best = None
    for oy in range(frame.shape[0] - S + 1):
        for ox in range(frame.shape[1] - S + 1):
            win = frame[oy:oy + HEAD_ROWS, ox:ox + S]
            b = win[..., 3] > 127
            diff = np.abs(head[..., :3].astype(int) - win[..., :3].astype(int)).sum(axis=2)
            score = (a != b).sum() * 100 + diff[a & b].sum() / 30
            if best is None or score < best[0]:
                best = (score, ox, oy)
    return best[1:]


def walk_parts(reg, spec, left_arm, right_arm):
    """The part map of a walk frame (like reg["parts"]) from its WALK entry."""
    legs_from = reg["shape"]["legs_from"]
    split = np.interp(Y, [y for y, _ in spec["split"]], [x for _, x in spec["split"]])
    leg_l, leg_r = reg["shape"]["legs"]

    def arm(rows_, left):
        m = np.zeros((C, C), bool)
        for y0, y1, *xs_ in rows_:
            cols = ((X >= xs_[0]) & (X <= xs_[1]) if len(xs_) == 2 else
                    (X <= xs_[0]) if left else (X >= xs_[0]))
            m |= (Y >= y0) & (Y <= y1) & cols
        return m
    return lambda: {leg_l: (Y >= legs_from) & (X <= split), leg_r: (Y >= legs_from) & (X > split),
                    left_arm: arm(spec["left"], True), right_arm: arm(spec["right"], False)}


def walk_underwear(reg, grey, keep):
    """The idle underwear moved to where this frame has its white (the hips sway), plus any pixel
    around the hips whiter than skin ever gets."""
    u = reg["underwear"]
    best = None
    for dy in range(-3, 4):
        for dx in range(-3, 4):
            m = np.roll(u, (dy, dx), (0, 1)) & keep
            score = ((grey >= 200) & m).sum() - 0.01 * (abs(dx) + abs(dy))
            if best is None or score > best[0]:
                best = (score, m)
    band = (Y >= reg["shape"]["legs_from"] - 8) & (Y <= reg["shape"]["legs_from"] + 2)
    return best[1] | (keep & band & (grey >= 215))


def walk_muscles(reg, idle_pm, idle_keep, pm, keep, torso_dx):
    """Muscles on an arm or a leg follow that limb (by how far its middle moved), the torso's
    move with it by torso_dx."""
    out = []
    for e in reg["muscles"]:
        cx, cy = e[:2]
        part = idle_pm[int(cy) + PAD, int(cx) + PAD]
        a, b = np.argwhere((idle_pm == part) & idle_keep), np.argwhere((pm == part) & keep)
        if part == TORSO or not len(a) or not len(b):
            out.append((cx + torso_dx, *e[1:]))
            continue
        d = b.mean(axis=0) - a.mean(axis=0)
        out.append((cx + d[1], cy + d[0], *e[2:]))
    return out


def walk_sources(body_id, view, idle):
    """[(64x64 frame, its regions, (dx, dy) to move it by in the game frame)] of the walk; [] when
    the view has no walk of its own yet (no GIF, or no WALK entry)."""
    if not WALK.get(body_id, {}).get(view):
        return []
    reg = REGIONS[body_id][view]
    idle_pm = part_map(reg)
    _, _, idle_keep = canvas(idle)
    # A profile has no far arm: it counts as the one on the right.
    centre = lambda part: np.argwhere(idle_pm == part)[:, 1].mean() if (idle_pm == part).any() else C  # noqa: E731
    left_arm, right_arm = sorted((NEAR_ARM, FAR_ARM), key=centre)
    out, first = [], None
    for frame, spec in zip(load_walk(body_id, VIEWS[view]), WALK[body_id][view]):
        ox, oy = line_up(idle, frame)
        first = first or (ox, oy)
        crop = frame[oy:oy + S, ox:ox + S]
        grey, _, keep = canvas(crop)
        torso_dx = spec["torso"][0] - reg["shape"]["left"]
        r = dict(reg)
        r["parts"] = walk_parts(reg, spec, left_arm, right_arm)
        pm = part_map(r)
        if "underwear" in reg:  # a coloured export finds its underwear itself (bluish)
            # An arm swinging past the hips covers the underwear.
            r["underwear"] = walk_underwear(reg, grey, keep) & (pm != NEAR_ARM) & (pm != FAR_ARM)
        r["muscles"] = walk_muscles(reg, idle_pm, idle_keep, pm, keep, torso_dx)
        if "belly" in reg:
            r["belly"] = (reg["belly"][0] + torso_dx, *reg["belly"][1:])
        r["shape"] = {**reg["shape"], "left": spec["torso"][0], "right": spec["torso"][1]}
        out.append((crop, r, (ox - first[0], oy - first[1])))
    return out


# ------------------------------------------------------------------ animation
def part_map(reg):
    pm = np.zeros((C, C), np.uint8)
    parts = reg["parts"]()
    for p in (NEAR_LEG, FAR_LEG, NEAR_ARM, FAR_ARM):  # arms win over legs where they overlap
        pm[parts[p]] = p
    return pm


def moved(img, pm, part, pivot, dx, dy):
    """The part's pixels, sheared so its top row stays and its bottom row moves dx, then moved dy."""
    out = np.zeros_like(img)
    p0, p1 = pivot
    for y in range(C):
        rows_t = min(1.0, max(0.0, (y - PAD - p0) / (p1 - p0)))
        off = int(round(dx * rows_t))
        ty = y + dy
        if not 0 <= ty < C:
            continue
        src = img[y] * (pm[y] == part)[:, None]
        if off >= 0:
            out[ty, off:] = np.where(src[:C - off, 3:4] > 0, src[:C - off], out[ty, off:])
        else:
            out[ty, :off] = np.where(src[-off:, 3:4] > 0, src[-off:], out[ty, :off])
    return out


def pose(img, pm, reg, frame):
    """One animation frame of a layer: 0-1 breathing, 2-9 walking."""
    pivots = reg["pivots"]
    move = {p: (0, 0) for p in DRAW_ORDER}
    bob = 0
    sink = 0  # torso, head and arms this many pixels lower, the legs stay
    breathe = frame == 1
    if frame >= 2:
        t = (frame - 2) / WALK_FRAMES * 2 * math.pi
        s, c = math.sin(t), math.cos(t)
        step = int(round(STRIDE * s))  # near leg forward (to the right) by up to STRIDE px at the foot
        # The leg swinging forward lifts its foot, highest as it passes the other.
        lift_near, lift_far = int(round(max(0.0, c) * LIFT)), int(round(max(0.0, -c) * LIFT))
        swing = int(round(ARM_SWING * s))
        move[NEAR_LEG], move[FAR_LEG] = (step, -lift_near), (-step, -lift_far)
        move[NEAR_ARM], move[FAR_ARM] = (-swing, 0), (swing, 0)  # arms swing against the legs
        if reg.get("toward"):  # straight towards or away from the camera: the feet lift in turn
            lift_near, lift_far = int(round(max(0.0, s) * LIFT)), int(round(max(0.0, -s) * LIFT))
            move[NEAR_LEG], move[FAR_LEG] = (0, -lift_near), (0, -lift_far)
            move[NEAR_ARM], move[FAR_ARM] = (0, -lift_far // 2), (0, -lift_near // 2)
        bob = -1 if abs(c) > 0.9 else 0   # the whole body up on the straight leg while the other passes
        sink = 1 if abs(s) > 0.9 else 0   # and the hips down when both feet are on the ground
    out = np.zeros_like(img)
    for p in DRAW_ORDER:
        if p == TORSO:
            part = img * (pm == TORSO)[..., None]
            if breathe:  # shoulders and head one pixel lower
                b = 30 + PAD
                part[1:b + 1] = part[0:b].copy()
                part[0] = 0
            if sink:
                part = np.roll(part, sink, axis=0)
            over(out, part)
        else:
            dx, dy = move[p]
            if breathe and p in (NEAR_ARM, FAR_ARM):
                dy = 1
            if p in (NEAR_ARM, FAR_ARM):
                dy += sink
            if p == FAR_LEG and frame >= 2 and reg.get("twin_leg"):
                # Only bits of the far leg show (a profile): it walks as a darker copy of the near one.
                over(out, shaded(moved(img, pm, NEAR_LEG, pivots[NEAR_LEG], dx, dy)))
                continue
            over(out, moved(img, pm, p, pivots[p], dx, dy))
    if bob:
        out = np.roll(out, bob, axis=0)
    return out


def shaded(img):
    """Marker pixels one shade darker (the deepest stays)."""
    out = img.copy()
    for f in MARK.values():
        for lv in range(len(LEVELS) - 1, 0, -1):
            src = np.all(img[..., :3] == f(LEVELS[lv - 1]), axis=2) & (img[..., 3] > 0)
            out[src, :3] = f(LEVELS[lv])
    return out


def to_frame(img, ox, oy):
    """Cuts the game frame (W x H) out of the working canvas: source (x, y) lands on (x + ox, y + oy)."""
    big = np.zeros((C + 2 * H, C + 2 * W, 4), np.uint8)
    big[H:H + C, W:W + C] = img
    y0, x0 = H + PAD - oy, W + PAD - ox
    return big[y0:y0 + H, x0:x0 + W]


def trim_lines(body, under):
    """Drops the body's line pixels that a moved part left next to empty space (the game outlines
    the silhouette anyway), so a swinging arm does not drag a doubled black edge along."""
    solid = (body[..., 3] > 0) | (under[..., 3] > 0)
    near_out = np.zeros_like(solid)
    for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
        near_out |= np.roll(~solid, (dy, dx), (0, 1))
    line = (body[..., 3] > 0) & np.all(body[..., :3] == LINE, axis=2)
    body[line & near_out] = 0


def source_layers(src, body_id, view, reg):
    """One sprite (the idle one or a walk frame) as layers: body, underwear, head, its own hair,
    and every hair style {style: (top, behind or None)}."""
    cfg = BODIES[body_id]
    body, under, hair, inside = label(src, body_id, view, reg)
    add_scalp(body, reg, inside)
    # With reg["chin"], the head moves from the body into every hair style's layer, so a style
    # can bring its own face (hair_from_export).
    head = Layer()
    if "chin" in reg:
        hm = (Y <= reg["chin"]) & (body.mat > 0)
        head.put(hm, body.mat[hm], body.shade[hm], body.rgb[hm])
        body.put(hm, 0)
    styles = {}
    for s in cfg["hair"]:
        if not has_style(reg, s, cfg["own"]):
            continue
        spec = reg.get("styles", {}).get(s, {})
        if spec.get("same"):
            styles[s] = hair_same_character(spec, body_id, view, reg, head, body, under, hair)
        elif spec.get("hair_only"):
            styles[s] = hair_only_from_export(spec, body_id, view, reg, body, hair)
        elif "export" in spec:
            styles[s] = hair_from_export(spec, body_id, view, reg, head, body, under)
        else:
            top, bottom = hair_style(s, cfg["own"], reg, hair, body)
            styles[s] = merged(head, top), bottom
    return body, under, head, hair, styles


def built(body, under, reg, build):
    """Body and underwear reshaped for a build, and the part map that goes with them."""
    b, u, pm = body.copy(), under.copy(), part_map(reg)
    spec = BUILDS[build]
    if spec.get("muscles"):
        add_muscles(b, reg["muscles"], spec["muscles"])
    if spec.get("belly"):
        add_muscles(b, [reg["belly"]], 2)
    if build != "normal":
        reshape([b, u], pm, reg, spec)
    return b, u, pm


def build_parts(src, body_id):
    parts = {}
    cfg = BODIES[body_id]
    for view in views_of(body_id):
        rot = VIEWS[view]
        reg = REGIONS[body_id][view]
        body, under, head, hair, styles = source_layers(src[rot], body_id, view, reg)
        whole = np.argwhere(over(over(body.rgba(), head.rgba()), hair.rgba())[..., 3] > 0)
        oy = FOOT_Y - (whole[:, 0].max() - PAD)
        ox = FOOT_X - int(round((whole[:, 1].min() + whole[:, 1].max()) / 2 - PAD))
        # Sources of frames: (body, underwear, hair styles, regions, frames, (dx, dy)). The idle
        # sprite gives the breathing, and the walk too (by moving its parts) when the body has no
        # walk of its own; else every walk frame gives one frame, moved by dx, dy.
        walk = walk_sources(body_id, view, src[rot]) if cfg.get("walk") else []
        if walk:
            sources = [(body, under, styles, reg, (0, 1), (0, 0))]
            for f, (crop, r, d) in enumerate(walk):
                b, u, _, _, st = source_layers(crop, body_id, view, r)
                sources.append((b, u, st, r, (2 + f,), d))
        else:
            sources = [(body, under, styles, reg, tuple(range(FRAMES)), (0, 0))]
        # Hair behind the body: when one style has it, every style gets the layer (empty if it
        # has none), so an older file of that name never shows through.
        has_under = any(bottom is not None for src_ in sources for _, bottom in src_[2].values())
        hair_pm = np.zeros((C, C), np.uint8)  # hair moves with the head and shoulders only
        for build in cfg["builds"]:
            frames_of = {}

            def add(name, layer, pm, r, frames, d):
                img = layer.rgba()
                frames_of.setdefault(name, []).extend(
                    to_frame(pose(img, pm, r, f) if len(frames) > 1 else img, ox + d[0], oy + d[1]) for f in frames)

            for b0, u0, st, r, frames, d in sources:
                b, u, pm = built(b0, u0, r, build)
                add("body", b, pm, r, frames, d)
                add("under", u, pm, r, frames, d)
                for k, (top, bottom) in st.items():
                    add(("hair", k), top, hair_pm, r, frames, d)
                    if has_under:
                        add(("hair_under", k), bottom if bottom is not None else Layer(), hair_pm, r, frames, d)
            strip = {k: np.concatenate(v, axis=1) for k, v in frames_of.items()}

            suffix = "" if build == cfg["builds"][0] else "_" + build
            body_strip, under_strip = strip["body"], strip["under"]
            if cfg.get("trim_lines"):
                trim_lines(body_strip, under_strip)
            parts[f"{body_id}_body{suffix}_{view}"] = body_strip
            parts[f"{body_id}_underwear{suffix}_{view}"] = under_strip
            # Hair is shared by all builds (the reshaping stays below the head).
            shared = []
            for k in styles:
                shared.append((f"hair_{k}_{view}", strip[("hair", k)]))
                if has_under:
                    shared.append((f"hair_{k}_{view}_under", strip[("hair_under", k)]))
            for name, st in shared:
                if name in parts and not np.array_equal(parts[name], st):
                    print(f"warning: {name} differs for build {build}")
                parts.setdefault(name, st)
    return parts


# ------------------------------------------------------------------ preview
def appearance():
    """Palettes from appearance.lua: {table: [(name, [4 hex]), ...]}."""
    with open(os.path.join(ROOT, "data", "sprites", "characters", "appearance.lua"), encoding="utf-8") as f:
        text = f.read()
    out = {}
    for table in ("skin", "hair_colors", "underwear_colors", "eye_colors"):
        body = re.search(table + r"\s*=\s*\{(.*?)\n\}", text, re.S).group(1)
        out[table] = []
        for name, rest in re.findall(r'name\s*=\s*"([^"]+)",\s*(colors?\s*=\s*[^}]*\}?)', body):
            out[table].append((name, re.findall(r"#[0-9a-fA-F]{6}", rest)))
    return out


def eye_ramp(hexc):
    base = np.array(hexrgb(hexc), float)
    mix = lambda to, t: tuple(int(c) for c in base + (np.array(to) - base) * t)  # noqa: E731
    return [mix((255, 255, 255), 0.45), tuple(int(c) for c in base), mix((10, 8, 20), 0.35), mix((10, 8, 20), 0.62)]


def recolour(a, skin, hair, cloth, iris):
    out = a.copy()
    r, g, b = (a[..., i].astype(int) for i in range(3))
    for lv, v in enumerate(LEVELS):
        for mask, ramp in (((r == v) & (g == 0) & (b == v), skin), ((r == 0) & (g == v) & (b == v), hair),
                           ((r == v) & (g == v) & (b == 0), cloth), ((r == 0) & (g == 0) & (b == v), iris)):
            c = ramp[lv]
            out[mask & (a[..., 3] > 0), :3] = hexrgb(c) if isinstance(c, str) else c
    return out


def outline(a):
    """Like the game: each pixel around the silhouette is nearly black, tinted by its neighbours."""
    op = a[..., 3] > 0
    acc = np.zeros(a.shape[:2] + (3,), float)
    n = np.zeros(a.shape[:2], int)
    for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
        sh = np.zeros_like(op)
        sc = np.zeros(acc.shape)
        ys0, ys1 = max(0, dy), a.shape[0] + min(0, dy)
        xs0, xs1 = max(0, dx), a.shape[1] + min(0, dx)
        sh[ys0:ys1, xs0:xs1] = op[ys0 - dy:ys1 - dy, xs0 - dx:xs1 - dx]
        sc[ys0:ys1, xs0:xs1] = a[ys0 - dy:ys1 - dy, xs0 - dx:xs1 - dx, :3]
        acc += sc * sh[..., None]
        n += sh
    out = a.copy()
    m = ~op & (n > 0)
    out[m, :3] = (acc[m] / n[m][:, None] * 0.18 + np.array(OUTLINE) * 0.82).astype(np.uint8)
    out[m, 3] = 255
    return out


def over(dst, src):
    m = src[..., 3] > 0
    dst[m] = src[m]
    return dst


BG = (176, 152, 124, 255)


def character(parts, pal, body_id, build, style, view, frame, skin=0, hair=1, cloth=2, eyes=1):
    """One finished frame, recoloured and outlined like the game does it."""
    suffix = "" if build == BODIES[body_id]["builds"][0] else "_" + build
    img = np.zeros((H, W, 4), np.uint8)
    for name in (f"hair_{style}_{view}_under", f"{body_id}_body{suffix}_{view}", f"{body_id}_underwear{suffix}_{view}",
                 f"hair_{style}_{view}"):
        if name in parts:
            over(img, parts[name][:, frame * W:(frame + 1) * W])
    img = recolour(img, pal["skin"][skin][1], pal["hair_colors"][hair][1], pal["underwear_colors"][cloth][1],
                   eye_ramp(pal["eye_colors"][eyes][1][0]))
    return outline(img)


def save(tiles_rows, path, scale):
    sheet = np.concatenate([np.concatenate(r, axis=1) for r in tiles_rows], axis=0)
    bg = np.zeros_like(sheet)
    bg[...] = BG
    over(bg, sheet)
    Image.fromarray(bg).resize((bg.shape[1] * scale, bg.shape[0] * scale), Image.NEAREST).save(path)
    return bg


def preview(parts, out_dir, body_id):
    pal = appearance()
    views = views_of(body_id)
    os.makedirs(out_dir, exist_ok=True)
    builds, styles = BODIES[body_id]["builds"], BODIES[body_id]["hair"]
    looks = list(zip(styles, (1, 3, 0), (0, 2, 4)))  # style, hair colour, skin
    char = lambda *a, **k: character(parts, pal, body_id, *a, **k)  # noqa: E731
    # Builds side by side, every hair style, front and back.
    rows_ = []
    for style, hc, sk in looks:
        rows_.append([char(b, style, v, 0, skin=sk, hair=hc) for v in views for b in builds])
    save(rows_, os.path.join(out_dir, "builds.png"), 4)
    # Close-up of the builds, and of every hair style.
    save([[char(b, styles[0], v, 0) for b in builds] for v in views], os.path.join(out_dir, "closeup.png"), 8)
    save([[char(builds[0], s, v, 0, hair=hc) for s, hc, _ in looks] for v in views], os.path.join(out_dir, "hair.png"), 8)
    # Every hair style, front and back, in a dark and a light hair colour.
    save([[char(builds[0], s, v, 0, hair=hc) for s in styles] for hc in (1, 3) for v in views],
         os.path.join(out_dir, "hair_all.png"), 6)
    # Colours: every hair colour, then every skin and underwear colour.
    hair_row = [char(builds[1], styles[1], "front", 0, hair=i) for i in range(len(pal["hair_colors"]))]
    skin_row = [char(builds[1], styles[0], "front", 0, skin=i, cloth=i % len(pal["underwear_colors"]), eyes=i)
                for i in range(len(pal["skin"]))]
    skin_row += [np.zeros((H, W, 4), np.uint8)] * (len(hair_row) - len(skin_row))
    save([hair_row, skin_row], os.path.join(out_dir, "colours.png"), 4)
    # All frames, and the walk as a GIF.
    save([[char(builds[-1], styles[0], v, f) for f in range(FRAMES)] for v in views],
         os.path.join(out_dir, "frames.png"), 4)
    gif = []
    for f in list(range(2, FRAMES)):
        bg = save([[char(b, styles[0], v, f) for v in views for b in builds]], os.path.join(out_dir, "_tmp.png"), 1)
        gif.append(Image.fromarray(bg).resize((bg.shape[1] * 4, bg.shape[0] * 4), Image.NEAREST).convert("RGB"))
    os.remove(os.path.join(out_dir, "_tmp.png"))
    gif[0].save(os.path.join(out_dir, "walk.gif"), save_all=True, append_images=gif[1:], duration=110, loop=0)


def views_of(body_id):
    """The game views a body has regions for, in VIEWS order."""
    return [v for v in VIEWS if v in REGIONS[body_id]]


def proto_dir(body_id):
    """Previews (and the hair exports, in its "hair" folder) of a body."""
    return PROTO if body_id == "male" else PROTO + "_" + body_id


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith("--"):
        print(__doc__)
        return
    body_id = args[args.index("--body") + 1] if "--body" in args else "male"
    parts = build_parts(load_export(args[0]), body_id)
    proto = proto_dir(body_id)
    out = GAME_PARTS if "--install" in args else os.path.join(proto, "parts")
    os.makedirs(out, exist_ok=True)
    for name, a in parts.items():
        write_png(os.path.join(out, name + ".png"), a)
    print(f"{len(parts)} parts written to {out}")
    preview(parts, args[args.index("--preview") + 1] if "--preview" in args else proto, body_id)
    print("preview written")


if __name__ == "__main__":
    main()

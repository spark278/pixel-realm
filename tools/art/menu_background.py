"""Builds data/sprites/ui/menu_background.png from the ComfyUI concept, then hand-touches it.

  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\art\\menu_background.py <concept_raw.png>

Steps: the repaint pipeline of tools/ai_art.py (4x4 grid, 32 colours, clean-up), then the moon is
redrawn by hand (the AI one is a noisy blob): a clean disc with terminator shading and craters,
painted only over sky/moon pixels so the cathedral in front stays untouched.
"""
import os
import sys
from types import SimpleNamespace

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import ai_art  # noqa: E402

OUT = os.path.join(os.path.dirname(__file__), "..", "..", "data", "sprites", "ui", "menu_background.png")

MOON_CENTER = (200.5, 23.5)
MOON_RADIUS = 46
MOON_LIGHT, MOON_MID, MOON_SHADE, CRATER = (226, 230, 222), (196, 204, 204), (150, 162, 172), (172, 180, 184)
CRATERS = [(-18, -14, 7), (12, -22, 5), (20, 4, 9), (-8, 10, 6), (-26, 8, 4), (4, -4, 3), (28, -12, 3)]


def repaint_moon(a):
    h, w = a.shape[:2]
    cx, cy = MOON_CENTER
    lum = a[..., :3].astype(np.int32).sum(axis=2)
    for y in range(max(0, int(cy - MOON_RADIUS - 1)), min(h, int(cy + MOON_RADIUS + 2))):
        for x in range(max(0, int(cx - MOON_RADIUS - 1)), min(w, int(cx + MOON_RADIUS + 2))):
            dx, dy = x + 0.5 - cx, y + 0.5 - cy
            d = (dx * dx + dy * dy) ** 0.5
            # Only light pixels inside the disc belong to the moon; dark ones are the cathedral or trees.
            if d > MOON_RADIUS or lum[y, x] < 330:
                continue
            light = -(dx * 0.55 + dy * 0.35) / MOON_RADIUS  # lit from the upper left
            color = MOON_LIGHT if light > 0.15 else MOON_MID if light > -0.45 else MOON_SHADE
            if d > MOON_RADIUS - 1.2:
                color = MOON_MID  # crisp rim
            for kx, ky, kr in CRATERS:
                cd = ((dx - kx) ** 2 + (dy - ky) ** 2) ** 0.5
                if cd <= kr:
                    rim_light = (dx - kx) + (dy - ky) > kr * 0.5  # lower-right inner rim catches light
                    color = MOON_LIGHT if rim_light and cd > kr - 1.5 else CRATER
            a[y, x, :3] = color
    return a


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    args = SimpleNamespace(pixel=4, colors=32, despeckle=2, remove_bg=False, outline=False)
    img = ai_art.pixelize(Image.open(sys.argv[1]).convert("RGBA"), args)
    a = repaint_moon(np.array(img))
    Image.fromarray(a, "RGBA").save(OUT)
    Image.fromarray(a, "RGBA").resize((a.shape[1] * 4, a.shape[0] * 4), Image.NEAREST).save(
        os.path.splitext(sys.argv[1])[0] + "_final_preview.png")
    print("saved", os.path.normpath(OUT))


if __name__ == "__main__":
    main()

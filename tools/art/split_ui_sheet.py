"""Cuts a PixelLab sheet of UI pieces (transparent background) into separate PNGs.

Every 8-connected group of opaque pixels is a piece; tiny specks are dropped. Pieces are written in
reading order (top to bottom, then left to right) as piece_<n>.png, plus a numbered preview.

    python tools/art/split_ui_sheet.py <sheet.png> <out_dir>
"""
import os
import sys

from PIL import Image, ImageDraw


def pieces(img, min_pixels=12):
    w, h = img.size
    px = img.load()
    seen = [[False] * w for _ in range(h)]
    boxes = []
    for y in range(h):
        for x in range(w):
            if seen[y][x] or px[x, y][3] == 0:
                continue
            stack, n = [(x, y)], 0
            seen[y][x] = True
            x0 = x1 = x
            y0 = y1 = y
            while stack:
                cx, cy = stack.pop()
                n += 1
                x0, x1, y0, y1 = min(x0, cx), max(x1, cx), min(y0, cy), max(y1, cy)
                for dy in (-1, 0, 1):
                    for dx in (-1, 0, 1):
                        nx, ny = cx + dx, cy + dy
                        if 0 <= nx < w and 0 <= ny < h and not seen[ny][nx] and px[nx, ny][3] > 0:
                            seen[ny][nx] = True
                            stack.append((nx, ny))
            if n >= min_pixels:
                boxes.append((x0, y0, x1 + 1, y1 + 1))
    # Reading order: rows of pieces whose tops are close, then left to right.
    boxes.sort(key=lambda b: (b[1] // 8, b[0]))
    return boxes


def main(sheet, out):
    os.makedirs(out, exist_ok=True)
    img = Image.open(sheet).convert("RGBA")
    boxes = pieces(img)
    scale = 4
    preview = img.resize((img.width * scale, img.height * scale), Image.NEAREST).convert("RGB")
    draw = ImageDraw.Draw(preview)
    for i, b in enumerate(boxes, 1):
        img.crop(b).save(os.path.join(out, f"piece_{i}.png"))
        draw.rectangle([b[0] * scale - 2, b[1] * scale - 2, b[2] * scale + 1, b[3] * scale + 1], outline=(0, 255, 120))
        draw.text((b[0] * scale, b[1] * scale - 12), str(i), fill=(0, 255, 120))
        print(i, b, f"{b[2] - b[0]}x{b[3] - b[1]}")
    preview.save(os.path.join(out, "pieces_preview.png"))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])

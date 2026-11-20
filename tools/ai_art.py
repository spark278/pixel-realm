"""Generates game art with the local ComfyUI (D:\\AI Art) and turns it into clean pixel art.

Run it with ComfyUI's own Python, which already has Pillow:
  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" tools\\ai_art.py ^
      --prompt "dark fantasy castle at night" --out data\\ui\\menu_bg.png --size 1344x768 --pixel 4 --count 3

The AI image is only the idea. It is then REPAINTED as clean pixel art (no AI smear):
  1. strict grid: every N x N cell becomes one pixel, coloured with the most common colour in the
     middle of the cell (not an average, so no muddy in-between colours appear);
  2. a small palette (k-means), no dithering;
  3. clean-up: rare in-between colours merge into their nearest main colour, lonely stray pixels
     take the colour of their neighbours;
  4. sprites: hard alpha and a crisp dark 1px outline.

Options worth knowing:
  --pixel N       grid size: N x N source pixels become one game pixel
  --colors K      palette size (16-32 looks hand made)
  --remove-bg     transparent background (for sprites; prompt them "on a plain white background")
  --outline       dark 1px outline around a sprite (implies a transparent background)
  --preview S     also save the result scaled up S times (*_preview.png) to inspect it
  --count N       several seeds at once: out_1.png, out_2.png ... pick the best one
ComfyUI must be running (Start ComfyUI.bat). Every request is a plain SDXL txt2img workflow:
Illustrious-XL + pixel-art-xl LoRA + SDXL VAE.
"""
import argparse
import io
import json
import os
import random
import sys
import time
import urllib.parse
import urllib.request

import numpy as np
from PIL import Image

SERVER = "http://127.0.0.1:8188"
NEGATIVE = ("text, letters, watermark, signature, logo, ui, frame, border, blurry, jpeg artifacts, "
            "lowres, worst quality, photo, 3d render")


def workflow(args, seed):
    return {
        "1": {"class_type": "CheckpointLoaderSimple", "inputs": {"ckpt_name": args.checkpoint}},
        "2": {"class_type": "LoraLoader", "inputs": {
            "model": ["1", 0], "clip": ["1", 1], "lora_name": args.lora,
            "strength_model": args.lora_strength, "strength_clip": args.lora_strength}},
        "3": {"class_type": "CLIPTextEncode", "inputs": {"clip": ["2", 1], "text": args.prefix + args.prompt}},
        "4": {"class_type": "CLIPTextEncode", "inputs": {"clip": ["2", 1], "text": args.negative}},
        "5": {"class_type": "EmptyLatentImage", "inputs": {"width": args.w, "height": args.h, "batch_size": 1}},
        "6": {"class_type": "KSampler", "inputs": {
            "model": ["2", 0], "positive": ["3", 0], "negative": ["4", 0], "latent_image": ["5", 0],
            "seed": seed, "steps": args.steps, "cfg": args.cfg, "sampler_name": "dpmpp_2m",
            "scheduler": "karras", "denoise": 1.0}},
        "7": {"class_type": "VAELoader", "inputs": {"vae_name": "sdxl_vae.safetensors"}},
        "8": {"class_type": "VAEDecode", "inputs": {"samples": ["6", 0], "vae": ["7", 0]}},
        "9": {"class_type": "SaveImage", "inputs": {"images": ["8", 0], "filename_prefix": "pixel_realm/ai_art"}},
    }


def call(path, data=None):
    req = urllib.request.Request(SERVER + path, data=json.dumps(data).encode() if data is not None else None,
                                 headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read()


def generate(args, seed):
    prompt_id = json.loads(call("/prompt", {"prompt": workflow(args, seed)}))["prompt_id"]
    started = time.time()
    while True:
        time.sleep(2)
        history = json.loads(call("/history/" + prompt_id))
        if prompt_id in history:
            entry = history[prompt_id]
            if entry.get("status", {}).get("status_str") == "error":
                raise RuntimeError(json.dumps(entry["status"], ensure_ascii=False)[:800])
            for node in entry["outputs"].values():
                for img in node.get("images", []):
                    q = urllib.parse.urlencode({"filename": img["filename"], "subfolder": img["subfolder"], "type": img["type"]})
                    print(f"  seed {seed}: {time.time() - started:.0f} s")
                    return Image.open(io.BytesIO(call("/view?" + q))).convert("RGBA")
        if time.time() - started > args.timeout:
            raise TimeoutError("ComfyUI did not finish in time")


def remove_background(img, tolerance=40):
    """Flood fill from the borders: everything connected to the edge and close to the edge colour becomes transparent."""
    from PIL import ImageDraw
    rgb = img.convert("RGB")
    w, h = rgb.size
    bg = rgb.getpixel((0, 0))
    magic = (255, 0, 254)  # a colour no AI image uses; marks the filled background
    seeds = [(x, y) for x in range(0, w, 32) for y in (0, h - 1)] + [(x, y) for y in range(0, h, 32) for x in (0, w - 1)]
    for seed in seeds:
        c = rgb.getpixel(seed)
        if c != magic and sum(abs(c[i] - bg[i]) for i in range(3)) <= tolerance:
            ImageDraw.floodfill(rgb, seed, magic, thresh=tolerance)  # C implementation: fast on big images
    a = np.array(img.convert("RGBA"))
    a[(np.array(rgb) == magic).all(axis=2)] = 0
    return Image.fromarray(a, "RGBA")


def grid_sample(a, g):
    """One pixel per g x g cell: the most common colour among the cell's central pixels."""
    H, W = a.shape[:2]
    h, w = H // g, W // g
    cells = a[:h * g, :w * g].reshape(h, g, w, g, 4).transpose(0, 2, 1, 3, 4)
    lo, hi = (g // 4, g - g // 4) if g >= 4 else (0, g)
    c = cells[:, :, lo:hi, lo:hi, :].reshape(h, w, -1, 4).astype(np.int32)
    # Colours that differ only in the lowest bits count as the same colour.
    keys = ((c[..., 0] >> 3) << 10) | ((c[..., 1] >> 3) << 5) | (c[..., 2] >> 3)
    votes = (keys[:, :, :, None] == keys[:, :, None, :]).sum(axis=3)  # h, w, n
    winner = keys[np.arange(h)[:, None], np.arange(w)[None, :], votes.argmax(axis=2)]
    same = (keys == winner[:, :, None])[..., None]
    rgb = (c[..., :3] * same).sum(axis=2) / np.maximum(same.sum(axis=2), 1)
    opaque = (c[..., 3] >= 128).sum(axis=2) * 2 > c.shape[2]
    out = np.zeros((h, w, 4), np.uint8)
    out[..., :3] = np.clip(rgb, 0, 255)
    out[..., 3] = np.where(opaque, 255, 0)
    return out


def palette_indices(a, colors):
    """Small k-means palette without dithering; returns (index map, palette rows)."""
    rgb = a[..., :3].copy()
    opaque = a[..., 3] > 0
    if opaque.any():
        rgb[~opaque] = rgb[opaque][0]  # transparent pixels must not steal palette entries
    q = Image.fromarray(rgb).quantize(colors=colors, method=Image.Quantize.MEDIANCUT, kmeans=4,
                                      dither=Image.Dither.NONE)
    pal = np.array(q.getpalette()[:colors * 3], np.int32).reshape(-1, 3)
    return np.array(q, np.int32), pal


def merge_rare(idx, pal, opaque, min_share=0.002):
    counts = np.bincount(idx[opaque], minlength=len(pal))
    common = np.where(counts >= max(3, min_share * opaque.sum()))[0]
    if len(common) == 0:
        return idx
    remap = np.arange(len(pal))
    for i in np.where((counts > 0) & (counts < max(3, min_share * opaque.sum())))[0]:
        remap[i] = common[np.argmin(((pal[common] - pal[i]) ** 2).sum(axis=1))]
    return remap[idx]


def despeckle(idx, opaque, passes):
    """A pixel with no same-coloured neighbour (of 8) takes its neighbours' most common colour."""
    h, w = idx.shape
    for _ in range(passes):
        padded = np.pad(np.where(opaque, idx, -1), 1, constant_values=-1)
        nbs = np.stack([padded[1 + dy:1 + dy + h, 1 + dx:1 + dx + w]
                        for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx])
        lonely = opaque & ((nbs == idx).sum(axis=0) == 0)
        changed = 0
        for y, x in zip(*np.nonzero(lonely)):
            vals = nbs[:, y, x]
            vals = vals[vals >= 0]
            if len(vals):
                best = np.bincount(vals).argmax()
                if (vals == best).sum() >= 3:  # only when the neighbourhood clearly agrees
                    idx[y, x] = best
                    changed += 1
        if not changed:
            break
    return idx


def add_outline(a):
    """Crisp dark outline on transparent pixels touching the sprite (4-neighbours)."""
    opaque = a[..., 3] > 0
    p = np.pad(opaque, 1)
    touch = (p[:-2, 1:-1] | p[2:, 1:-1] | p[1:-1, :-2] | p[1:-1, 2:]) & ~opaque
    dark = a[..., :3][opaque].min(axis=0) * 0.4 if opaque.any() else np.zeros(3)
    a[touch, :3] = dark.astype(np.uint8)
    a[touch, 3] = 255
    return a


def pixelize(img, args):
    """Repaint an AI image as clean pixel art (see the top of this file)."""
    if args.remove_bg or args.outline:
        img = remove_background(img)
    a = np.array(img.convert("RGBA"))
    if args.pixel > 1:
        a = grid_sample(a, args.pixel)
    else:
        a[..., 3] = np.where(a[..., 3] >= 128, 255, 0)
    if args.colors:
        opaque = a[..., 3] > 0
        idx, pal = palette_indices(a, args.colors)
        idx = merge_rare(idx, pal, opaque)
        idx = despeckle(idx, opaque, args.despeckle)
        a[..., :3] = pal[idx].astype(np.uint8)
    if args.outline:
        a = add_outline(a)
    return Image.fromarray(a, "RGBA")


def save_result(img, path, args):
    img.save(path)
    if args.preview > 1:
        img.resize((img.width * args.preview, img.height * args.preview), Image.NEAREST).save(
            os.path.splitext(path)[0] + "_preview.png")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--prompt", help="what to draw (required unless --from is given)")
    ap.add_argument("--from", dest="source", help="re-process an existing image instead of generating one")
    ap.add_argument("--negative", default=NEGATIVE)
    ap.add_argument("--out", required=True, help="output PNG path")
    ap.add_argument("--size", default="1024x1024", help="WxH, multiples of 64 (SDXL likes ~1 megapixel)")
    ap.add_argument("--pixel", type=int, default=1)
    ap.add_argument("--colors", type=int, default=0)
    ap.add_argument("--remove-bg", action="store_true")
    ap.add_argument("--outline", action="store_true")
    ap.add_argument("--despeckle", type=int, default=2, help="clean-up passes for stray pixels")
    ap.add_argument("--preview", type=int, default=0)
    ap.add_argument("--count", type=int, default=1)
    ap.add_argument("--seed", type=int, default=None)
    ap.add_argument("--steps", type=int, default=28)
    ap.add_argument("--cfg", type=float, default=6.0)
    ap.add_argument("--checkpoint", default="Illustrious-XL-v0.1.safetensors")
    ap.add_argument("--lora", default="pixel-art-xl.safetensors")
    ap.add_argument("--lora-strength", type=float, default=1.0,
                    help="0 = clean illustration (often better for single characters/objects); the repaint makes it pixel art")
    ap.add_argument("--prefix", default="pixel art, ", help='prepended to the prompt; use "" with --lora-strength 0')
    ap.add_argument("--keep-raw", action="store_true", help="also save the full-size image as *_raw.png")
    ap.add_argument("--timeout", type=int, default=600)
    args = ap.parse_args()
    args.w, args.h = (int(v) for v in args.size.lower().split("x"))

    if args.source:  # only pixelize / recolour / cut out an image you already have
        save_result(pixelize(Image.open(args.source).convert("RGBA"), args), args.out, args)
        print(f"saved {args.out}")
        return
    if not args.prompt:
        ap.error("--prompt is required")

    try:
        call("/system_stats")
    except OSError:
        sys.exit("ComfyUI is not running: start 'D:\\AI Art\\ComfyUI_windows_portable\\Start ComfyUI.bat' first")

    os.makedirs(os.path.dirname(os.path.abspath(args.out)) or ".", exist_ok=True)
    base, ext = os.path.splitext(args.out)
    seed0 = args.seed if args.seed is not None else random.randrange(1 << 31)
    for i in range(args.count):
        seed = seed0 + i
        raw = generate(args, seed)
        path = args.out if args.count == 1 else f"{base}_{i + 1}{ext}"
        if args.keep_raw:
            raw.save(os.path.splitext(path)[0] + "_raw.png")
        save_result(pixelize(raw, args), path, args)
        print(f"saved {path} (seed {seed})")


if __name__ == "__main__":
    main()

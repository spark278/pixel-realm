"""Turns a downloaded track into a seamless game music loop (numpy + ffmpeg).

Usage: python tools/audio/make_loop.py input.mp3 data/sounds/out.ogg [--crossfade 1.5] [--trim START END]
Decodes with ffmpeg, drops the MP3 encoder padding (iTunSMPB, if present), optionally keeps only
START..END seconds, then blends the last `crossfade` seconds over the start with an equal-power fade,
so the end flows back into the beginning without a click. Encodes OGG Vorbis.
"""
import argparse
import os
import re
import subprocess
import wave

import numpy as np

RATE = 44100


def gapless_range(path):
    """(priming, samples) from the iTunes gapless tag, or None."""
    probe = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format_tags=iTunSMPB", "-of",
                            "default=nw=1:nk=1", path], capture_output=True, text=True).stdout.split()
    if len(probe) < 4 or not all(re.fullmatch(r"[0-9A-Fa-f]+", p) for p in probe[:4]):
        return None
    return int(probe[1], 16), int(probe[3], 16)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("input")
    ap.add_argument("output")
    ap.add_argument("--crossfade", type=float, default=1.5)
    ap.add_argument("--trim", type=float, nargs=2, metavar=("START", "END"))
    args = ap.parse_args()

    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", args.input, "-f", "s16le", "-ac", "2", "-ar", str(RATE), "-"],
                         capture_output=True, check=True).stdout
    x = np.frombuffer(raw, "<i2").reshape(-1, 2).astype(np.float64) / 32768
    gap = gapless_range(args.input)
    if gap:
        x = x[gap[0]:gap[0] + gap[1]]
    if args.trim:
        x = x[int(args.trim[0] * RATE):int(args.trim[1] * RATE)]

    fade = int(args.crossfade * RATE)
    if fade:
        a = np.sin(np.linspace(0, np.pi / 2, fade))[:, None]
        head = x[:fade] * a + x[-fade:] * np.cos(np.linspace(0, np.pi / 2, fade))[:, None]
        x = np.concatenate([head, x[fade:-fade]])

    d = np.abs(np.diff(x, axis=0)).max(1)
    print(f"{len(x) / RATE:.2f} s, seam jump {np.abs(x[-1] - x[0]).max():.4f} (typical step {np.percentile(d, 99):.4f})")
    wav = os.path.splitext(args.output)[0] + ".tmp.wav"
    with wave.open(wav, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", wav, "-c:a", "libvorbis", "-q:a", "5", args.output], check=True)
    os.remove(wav)
    print(f"written {args.output}")


if __name__ == "__main__":
    main()

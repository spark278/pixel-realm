"""Synthesizes the placeholder sound effects in data/sounds (stdlib only).

Usage: python tools/gen_placeholder_sfx.py [data/sounds]
Replace any of the WAV files with real recordings later; names must stay the same
or be updated in data/sounds/sounds.lua.
"""
import math
import os
import random
import struct
import sys
import wave

RATE = 44100


def write(path, samples):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1, min(1, s)) * 32000)) for s in samples))


def env(t, attack, decay):
    return min(1.0, t / attack) * math.exp(-t / decay) if attack > 0 else math.exp(-t / decay)


def noise_burst(dur, decay, lowpass, gain=1.0, seed=0):
    rnd = random.Random(seed)
    out, y = [], 0.0
    for i in range(int(dur * RATE)):
        t = i / RATE
        y += (rnd.uniform(-1, 1) - y) * lowpass
        out.append(y * env(t, 0.002, decay) * gain)
    return out


def tone(dur, freq, decay, gain=1.0, freq_end=None, shape=math.sin):
    out, phase = [], 0.0
    n = int(dur * RATE)
    for i in range(n):
        t = i / RATE
        f = freq if freq_end is None else freq + (freq_end - freq) * i / n
        phase += 2 * math.pi * f / RATE
        out.append(shape(phase) * env(t, 0.003, decay) * gain)
    return out


def mix(*parts):
    n = max(len(p) for p in parts)
    return [sum(p[i] for p in parts if i < len(p)) for i in range(n)]


def concat(*parts):
    return [s for p in parts for s in p]


def square(phase):
    return 1.0 if math.sin(phase) >= 0 else -1.0


def menu_ambience(seconds=14.0, fade=2.0):
    """Dark menu loop: gusting wind, crackling embers and a low drone; the end crossfades into the start."""
    rnd = random.Random(99)
    n, nf = int(seconds * RATE), int(fade * RATE)
    total = n + nf
    out = [0.0] * total
    # Wind: noise through a low-pass filter whose cutoff and loudness drift slowly.
    y = 0.0
    for i in range(total):
        t = i / RATE
        gust = 0.55 + 0.45 * math.sin(t * 0.37) * math.sin(t * 0.13 + 1.0)
        cutoff = 0.012 + 0.02 * gust
        y += (rnd.uniform(-1, 1) - y) * cutoff
        out[i] += y * (0.9 + 1.6 * gust)
    # Drone: an open fifth an octave apart, breathing slowly.
    for i in range(total):
        t = i / RATE
        breath = 0.6 + 0.4 * math.sin(t * 0.5)
        out[i] += (math.sin(2 * math.pi * 55 * t) * 0.07 + math.sin(2 * math.pi * 82.4 * t) * 0.05
                   + math.sin(2 * math.pi * 110 * t) * 0.025) * breath
    # Embers: short, quiet pops at random moments.
    t = 0.0
    while t < seconds:
        t += rnd.expovariate(7.0)
        start, amp = int(t * RATE), rnd.uniform(0.05, 0.22)
        for k in range(int(0.012 * RATE)):
            if start + k < total:
                out[start + k] += rnd.uniform(-1, 1) * amp * math.exp(-k / (0.002 * RATE))
    # Seamless loop: blend the extra tail over the beginning.
    for i in range(nf):
        a = i / nf
        out[i] = out[i] * a + out[n + i] * (1 - a)
    peak = max(abs(v) for v in out[:n]) or 1
    return [v / peak * 0.8 for v in out[:n]]


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join("data", "sounds")
    os.makedirs(out, exist_ok=True)
    sounds = {
        "chop_1": mix(noise_burst(0.18, 0.04, 0.35, 0.9, 1), tone(0.18, 140, 0.05, 0.6, 90)),
        "chop_2": mix(noise_burst(0.18, 0.035, 0.3, 0.9, 2), tone(0.18, 160, 0.05, 0.6, 100)),
        "tree_fall": mix(noise_burst(0.9, 0.35, 0.06, 1.0, 3), tone(0.9, 90, 0.3, 0.5, 40)),
        "stone_hit_1": mix(noise_burst(0.12, 0.02, 0.8, 0.6, 4), tone(0.12, 1200, 0.03, 0.3, 900)),
        "stone_hit_2": mix(noise_burst(0.12, 0.018, 0.8, 0.6, 5), tone(0.12, 1400, 0.03, 0.3, 1000)),
        "stone_break": concat(noise_burst(0.1, 0.03, 0.7, 0.8, 6), noise_burst(0.35, 0.1, 0.4, 0.8, 7)),
        "rustle": noise_burst(0.3, 0.09, 0.9, 0.35, 8),
        "pickup": concat(tone(0.06, 660, 0.05, 0.35, shape=square), tone(0.1, 990, 0.06, 0.35, shape=square)),
        "place": mix(noise_burst(0.15, 0.03, 0.2, 0.9, 9), tone(0.15, 110, 0.04, 0.7, 70)),
        "eat": concat(noise_burst(0.07, 0.02, 0.6, 0.5, 10), [0.0] * 1500, noise_burst(0.07, 0.02, 0.6, 0.5, 11),
                      [0.0] * 1500, noise_burst(0.08, 0.02, 0.6, 0.5, 12)),
        "craft": concat(tone(0.09, 523, 0.08, 0.35), tone(0.09, 659, 0.08, 0.35), tone(0.2, 784, 0.12, 0.35)),
        "message": concat(tone(0.08, 880, 0.06, 0.25), tone(0.14, 1175, 0.09, 0.25)),
        "ui_click": tone(0.04, 1500, 0.01, 0.3, shape=square),
        "ui_hover": tone(0.03, 900, 0.008, 0.12),
        "menu_ambience": menu_ambience(),
    }
    for name, samples in sounds.items():
        write(os.path.join(out, name + ".wav"), samples)
    print(f"{len(sounds)} sounds written to {out}")


if __name__ == "__main__":
    main()

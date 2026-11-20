"""Synthesizes the main menu music: a slow dark-fantasy ambient loop (numpy + scipy).

Usage: python tools/audio/menu_music.py [data/sounds/menu_music.ogg]
Warm detuned pads move through a D minor progression, sparse glassy bells ring out into a long
reverb, under them a low drone, soft wind and campfire embers. Every event's tail wraps around to
the start, so the loop has no seam. Encodes to OGG Vorbis with ffmpeg (WAV if the path ends in .wav).
"""
import os
import subprocess
import sys
import wave

import numpy as np
from scipy.signal import butter, fftconvolve, sosfilt

RATE = 44100
CHORD_SECONDS = 12.0
SEED = 1954

# MIDI notes. Dm9 - Bbmaj7 - Gm9 - Asus4 - Dm(add9) - Fmaj7/C - Bbmaj7(#11) - A7sus4
CHORDS = [
    [38, 50, 53, 57, 64],
    [34, 50, 53, 57, 62],
    [31, 50, 53, 58, 62],
    [33, 52, 57, 62, 64],
    [38, 50, 57, 60, 64],
    [36, 48, 57, 60, 64],
    [34, 50, 57, 62, 64],
    [33, 52, 55, 57, 62],
]
# Bell notes per chord (D minor pentatonic-ish, chosen to sit on each chord).
BELLS = [
    [69, 72, 74, 76, 81],
    [69, 70, 74, 77, 81],
    [67, 70, 74, 77, 79],
    [69, 71, 74, 76, 81],
    [69, 72, 74, 76, 79],
    [67, 69, 72, 76, 79],
    [69, 74, 76, 77, 81],
    [67, 69, 74, 76, 79],
]


def hz(midi):
    return 440.0 * 2 ** ((midi - 69) / 12)


def smooth(x):
    """0..1 ramp with soft ends."""
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def lowpass(x, cutoff, order=2):
    return sosfilt(butter(order, cutoff, fs=RATE, output="sos"), x, axis=0)


def add_wrapped(buf, start, stereo):
    """Adds a stereo event at sample `start`; whatever runs past the end comes back at the start."""
    n = len(buf)
    for k in range(0, len(stereo), n):
        part = stereo[k:k + n]
        s = (start + k) % n
        end = min(n, s + len(part))
        buf[s:end] += part[:end - s]
        if s + len(part) > n:
            buf[:s + len(part) - n] += part[end - s:]


def pad_note(freq, seconds, rnd):
    """A warm pad voice: three detuned saw-like oscillators, slow swell and release."""
    attack, release = 4.0, 5.0
    t = np.arange(int((seconds + release) * RATE)) / RATE
    out = np.zeros((len(t), 2))
    for detune, pan in ((-0.0035, 0.2), (0.0, 0.5), (0.0035, 0.8)):
        f = freq * (1 + detune)
        phase = rnd.uniform(0, 2 * np.pi)
        voice = sum(np.sin(2 * np.pi * f * h * t + phase * h) / h ** 1.6 for h in range(1, 7))
        out[:, 0] += voice * (1 - pan)
        out[:, 1] += voice * pan
    swell = smooth(t / attack) * (1 - smooth((t - seconds) / release))
    shimmer = 0.85 + 0.15 * np.sin(2 * np.pi * t / rnd.uniform(5, 9) + rnd.uniform(0, 6))
    return out * (swell * shimmer)[:, None]


def bell(freq, rnd):
    """A soft glassy bell: FM with an inharmonic ratio whose brightness fades faster than the tone."""
    t = np.arange(int(6.0 * RATE)) / RATE
    index = 1.4 * np.exp(-t / 0.6)
    tone = np.sin(2 * np.pi * freq * t + index * np.sin(2 * np.pi * freq * 3.5 * t))
    tone += 0.25 * np.sin(2 * np.pi * freq * 2.01 * t) * np.exp(-t / 0.9)
    amp = np.minimum(1, t / 0.004) * np.exp(-t / 1.8)
    pan = rnd.uniform(0.2, 0.8)
    mono = tone * amp
    return np.stack([mono * (1 - pan), mono * pan], axis=1)


def reverb_ir(seconds=5.5):
    """Stereo hall impulse: decaying noise that darkens as it fades."""
    rnd = np.random.default_rng(SEED + 1)
    t = np.arange(int(seconds * RATE)) / RATE
    ir = rnd.standard_normal((len(t), 2)) * np.exp(-t / 1.4)[:, None]
    dark = lowpass(ir, 2500)
    mix = np.clip(t / seconds * 1.6, 0, 1)[:, None]
    ir = ir * (1 - mix) + dark * mix
    ir[: int(0.02 * RATE)] *= np.linspace(0, 1, int(0.02 * RATE))[:, None]
    return ir / np.sqrt(np.sum(ir ** 2) / 2)


def loop_reverb(dry, ir):
    """Reverb on a loop: the tail of the end wraps over the start."""
    n = len(dry)
    wet = np.stack([fftconvolve(dry[:, c], ir[:, c]) for c in range(2)], axis=1)
    out = wet[:n].copy()
    add_wrapped(out, n, wet[n:])
    return out


def crossfaded(make, n, fade):
    """A continuous texture made seamless by blending its extra tail over the start."""
    x = make(n + fade)
    a = np.linspace(0, 1, fade)[:, None]
    x[:fade] = x[:fade] * a + x[n:n + fade] * (1 - a)
    return x[:n]


def texture(total, rnd):
    """Low drone, soft wind and campfire embers."""
    t = np.arange(total) / RATE
    breath = 0.6 + 0.4 * np.sin(2 * np.pi * t / 11)
    drone = (np.sin(2 * np.pi * hz(26) * t) * 0.5 + np.sin(2 * np.pi * hz(38) * t) * 0.35
             + np.sin(2 * np.pi * hz(45) * t) * 0.12) * breath
    gust = 0.5 + 0.5 * np.sin(2 * np.pi * t / 17) * np.sin(2 * np.pi * t / 7.3 + 1)
    wind = lowpass(rnd.standard_normal((total, 2)), 500) * (0.4 + 0.8 * gust)[:, None]
    embers = np.zeros((total, 2))
    pos = 0
    while True:
        pos += int(rnd.exponential(0.25) * RATE)
        if pos + 600 >= total:
            break
        k = np.arange(600)
        pop = rnd.standard_normal(600) * np.exp(-k / (0.0015 * RATE)) * rnd.uniform(0.02, 0.12)
        pan = rnd.uniform(0.3, 0.7)
        embers[pos:pos + 600, 0] += pop * (1 - pan)
        embers[pos:pos + 600, 1] += pop * pan
    embers = lowpass(embers, 3500)
    return drone[:, None] * 0.12 + wind * 0.05 + embers * 0.5


def render():
    rnd = np.random.default_rng(SEED)
    chord_len = int(CHORD_SECONDS * RATE)
    n = chord_len * len(CHORDS)
    music = np.zeros((n, 2))
    bells = np.zeros((n, 2))
    for i, (chord, bell_notes) in enumerate(zip(CHORDS, BELLS)):
        start = i * chord_len
        for note in chord:
            gain = 0.10 if note < 40 else 0.055
            add_wrapped(music, start, pad_note(hz(note), CHORD_SECONDS, rnd) * gain)
        # A few bells, on a slow 1.5 s grid, never two on the same step.
        steps = rnd.choice(np.arange(1, 8), size=rnd.integers(2, 5), replace=False)
        for step in sorted(steps):
            note = rnd.choice(bell_notes)
            add_wrapped(bells, start + int(step * 1.5 * RATE), bell(hz(note), rnd) * rnd.uniform(0.05, 0.09))
    music = lowpass(np.concatenate([music[-RATE * 2:], music]), 1800)[RATE * 2:]  # warm the pads, no seam click
    ir = reverb_ir()
    mix = music * 0.7 + bells * 0.45 + loop_reverb(music * 0.5 + bells, ir) * 0.55
    mix += crossfaded(lambda m: texture(m, rnd), n, 3 * RATE)
    mix = np.tanh(mix * 1.2)
    return mix / np.max(np.abs(mix)) * 0.85


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join("data", "sounds", "menu_music.ogg")
    samples = (render() * 32767).astype("<i2")
    wav = out if out.endswith(".wav") else out[:-4] + ".tmp.wav"
    with wave.open(wav, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(samples.tobytes())
    if wav != out:
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", wav, "-c:a", "libvorbis", "-q:a", "4", out],
                       check=True)
        os.remove(wav)
    print(f"{len(samples) / RATE:.0f} s written to {out}")


if __name__ == "__main__":
    main()

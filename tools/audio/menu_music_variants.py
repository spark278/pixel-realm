"""Alternative menu music loops for the player to pick from (previews, not used by the game).

Usage: python tools/audio/menu_music_variants.py [art_prototype/music]
  lute  - tavern: plucked lute arpeggios in A minor, soft bass and pad, small room reverb.
  choir - cave: slow wordless choir in D minor, distant drum booms, water drips, huge reverb.
  flute - wanderer: a lonely breathy flute melody in D dorian over a drone and slow harp chords.
Shares the helpers of menu_music.py; every loop is seamless the same way.
"""
import os
import subprocess
import sys
import wave

import numpy as np
from scipy.signal import butter, lfilter, sosfilt

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the embedded Python skips the script dir
from menu_music import RATE, add_wrapped, crossfaded, hz, loop_reverb, lowpass, pad_note, reverb_ir, smooth


def bandpass(x, lo, hi):
    return sosfilt(butter(2, [lo, hi], btype="band", fs=RATE, output="sos"), x, axis=0)


def panned(mono, pan):
    return np.stack([mono * (1 - pan), mono * pan], axis=1)


def pluck(freq, seconds, rnd, bright=0.5, decay=0.997):
    """Karplus-Strong string: a noise burst circulating in a damped delay line."""
    period = max(2, int(round(RATE / freq)))
    n = int(seconds * RATE)
    burst = lfilter([bright], [1, bright - 1], rnd.uniform(-1, 1, period))  # duller burst = softer pluck
    x = np.zeros(n)
    x[:period] = burst - burst.mean()
    a = np.zeros(period + 2)
    a[0], a[period], a[period + 1] = 1, -decay / 2, -decay / 2
    y = lfilter([1], a, x)
    y *= 1 - smooth(np.arange(n) / n * 4 - 3)  # fade the last quarter
    return y


def wavetable_voice(freq, seconds, harmonic_amp, rnd, vibrato=0.004, attack=3.0, release=4.0):
    """A sustained voice read from a one-period table, with gentle vibrato and a slow swell."""
    table_size = 4096
    ph = np.arange(table_size) / table_size * 2 * np.pi
    table = sum(a * np.sin(h * ph) for h, a in enumerate(harmonic_amp, 1) if a > 0)
    n = int((seconds + release) * RATE)
    t = np.arange(n) / RATE
    rate = rnd.uniform(4.5, 5.5)
    f = freq * (1 + vibrato * np.sin(2 * np.pi * rate * t + rnd.uniform(0, 6)) * smooth(t / 1.5))
    phase = np.cumsum(f) / RATE * table_size % table_size
    y = np.interp(phase, np.arange(table_size + 1), np.append(table, table[0]))
    return y * smooth(t / attack) * (1 - smooth((t - seconds) / release))


VOWELS = {  # formant frequencies and relative strength
    "ah": [(800, 1.0), (1150, 0.5), (2900, 0.15)],
    "oo": [(350, 1.0), (600, 0.35), (2700, 0.05)],
    "oh": [(450, 1.0), (800, 0.45), (2830, 0.08)],
}


def choir_amps(freq, vowel):
    amps = []
    for h in range(1, int(3500 / freq) + 1):
        fh = h * freq
        amps.append(sum(g * np.exp(-((fh - fc) / 110) ** 2) for fc, g in VOWELS[vowel]) / h ** 0.3)
    return amps


def boom(rnd):
    """A distant drum: a falling low sine with a muffled hit."""
    t = np.arange(int(3.0 * RATE)) / RATE
    f = 45 + 40 * np.exp(-t / 0.08)
    body = np.sin(2 * np.pi * np.cumsum(f) / RATE) * np.exp(-t / 0.7)
    hit = lowpass(rnd.standard_normal(len(t)), 300) * np.exp(-t / 0.05)
    return panned(body + hit * 0.8, rnd.uniform(0.35, 0.65))


def drip(rnd):
    """A water drop: a short rising blip."""
    t = np.arange(int(0.15 * RATE)) / RATE
    f0 = rnd.uniform(900, 1600)
    f = f0 * (1 + 1.5 * t / 0.15)
    y = np.sin(2 * np.pi * np.cumsum(f) / RATE) * np.minimum(1, t / 0.002) * np.exp(-t / 0.03)
    return panned(y, rnd.uniform(0.1, 0.9))


def flute(freq, seconds, rnd):
    """Breathy flute: a soft near-sine with delayed vibrato and band-passed breath noise."""
    n = int((seconds + 0.25) * RATE)
    t = np.arange(n) / RATE
    f = freq * (1 + 0.006 * np.sin(2 * np.pi * 5.2 * t) * smooth((t - 0.35) / 0.6))
    ph = 2 * np.pi * np.cumsum(f) / RATE
    tone = np.sin(ph) + 0.22 * np.sin(2 * ph) + 0.07 * np.sin(3 * ph)
    breath = bandpass(rnd.standard_normal(n), freq * 0.8, min(freq * 3, 12000))
    env = smooth(t / 0.09) * (1 - smooth((t - seconds) / 0.25)) * (0.85 + 0.15 * smooth(t / seconds))
    chiff = np.exp(-t / 0.04)
    return tone * env + breath * (0.12 * env + 0.25 * chiff * smooth(t / 0.01))


def lute(rnd):
    chords = [  # A minor: Am F C G Am Dm Esus4 E
        [45, 57, 60, 64, 69], [41, 57, 60, 65, 69], [48, 55, 60, 64, 67], [43, 55, 59, 62, 67],
        [45, 57, 60, 64, 69], [38, 57, 62, 65, 69], [40, 57, 59, 64, 69], [40, 56, 59, 64, 68],
    ]
    pattern = [0, 2, 3, 4, 3, 2, 1, 2, 0, 2, 3, 4, 3, 4, 2, 1]
    step = 0.625
    chord_len = int(step * len(pattern) * RATE)
    n = chord_len * len(chords)
    dry = np.zeros((n, 2))
    for i, chord in enumerate(chords):
        start = i * chord_len
        add_wrapped(dry, start, panned(pluck(hz(chord[0] - 12), 9, rnd, 0.35, 0.999), 0.5) * 0.5)
        for k, idx in enumerate(pattern):
            if k > 0 and rnd.random() < 0.18:
                continue  # leave some breath between notes
            jitter = int(rnd.uniform(0, 0.02) * RATE)
            note = pluck(hz(chord[idx]), 4, rnd, rnd.uniform(0.45, 0.65)) * rnd.uniform(0.22, 0.32)
            add_wrapped(dry, start + int(k * step * RATE) + jitter, panned(note, 0.3 + 0.1 * idx))
        if i % 2 == 1:  # a high answer note now and then
            top = chord[rnd.integers(2, 5)] + 12
            add_wrapped(dry, start + int(rnd.choice([4, 10, 12]) * step * RATE),
                        panned(pluck(hz(top), 4, rnd, 0.6), rnd.uniform(0.6, 0.8)) * 0.25)
        for note in chord[1:4]:
            add_wrapped(dry, start, pad_note(hz(note), step * len(pattern), rnd) * 0.012)
    mix = dry + loop_reverb(dry, reverb_ir(2.5)) * 0.35
    fire = crossfaded(lambda m: lowpass(rnd.standard_normal((m, 2)), 400) * 0.02, n, 2 * RATE)
    return mix + fire


def choir(rnd):
    chords = [  # D minor, slow and dark: Dm Bb Gm A Dm Eb(phrygian)
        [50, 57, 62, 65], [46, 58, 62, 65], [43, 58, 62, 67], [45, 57, 61, 64], [50, 57, 62, 65], [51, 58, 63, 67],
    ]
    chord_sec = 16.0
    chord_len = int(chord_sec * RATE)
    n = chord_len * len(chords)
    dry = np.zeros((n, 2))
    fx = np.zeros((n, 2))
    for i, chord in enumerate(chords):
        start = i * chord_len
        vowel = ["oo", "ah", "oh"][i % 3]
        for note in chord:
            for pan in (0.3, 0.7):
                f = hz(note) * (1 + rnd.uniform(-0.003, 0.003))
                voice = wavetable_voice(f, chord_sec, choir_amps(f, vowel), rnd, attack=5.0, release=6.0)
                add_wrapped(dry, start, panned(voice, pan) * 0.05)
        add_wrapped(dry, start, pad_note(hz(chord[0] - 12), chord_sec, rnd) * 0.08)
        for beat in ([0.0, 9.5] if i % 2 == 0 else [5.0]):
            add_wrapped(fx, start + int(beat * RATE), boom(rnd) * 0.5)
    pos = 0
    while True:
        pos += int(rnd.exponential(3.5) * RATE)
        if pos >= n:
            break
        add_wrapped(fx, pos, drip(rnd) * rnd.uniform(0.04, 0.1))
    mix = dry * 0.5 + fx * 0.6 + loop_reverb(dry + fx, reverb_ir(7.0)) * 0.6
    wind = crossfaded(lambda m: lowpass(rnd.standard_normal((m, 2)), 250) * 0.06, n, 3 * RATE)
    return mix + wind


def flute_song(rnd):
    beat = 1.25
    melody = [  # (beats, midi or None for a rest), D dorian, four phrases of 16 beats
        (2, 69), (1.5, 74), (0.5, 72), (2, 69), (1, 67), (1, 65), (2, 64), (4, 62), (2, None),
        (2, 65), (1, 67), (1, 69), (2, 72), (1, 71), (1, 69), (3, 67), (1, 69), (4, None),
        (2, 74), (1, 76), (1, 77), (2, 76), (1, 74), (1, 72), (4, 69), (4, None),
        (1.5, 67), (0.5, 69), (2, 65), (1, 64), (1, 62), (2, 64), (4, 62), (4, None),
    ]
    chords = [[38, 50, 57, 62, 65], [36, 48, 55, 60, 64], [41, 53, 57, 60, 65], [43, 50, 55, 59, 62],
              [38, 50, 57, 62, 65], [45, 52, 57, 60, 64], [36, 48, 55, 60, 64], [38, 50, 57, 62, 69]]
    n = int(sum(b for b, _ in melody) * beat * RATE)
    chord_len = n // len(chords)
    dry = np.zeros((n, 2))
    lead = np.zeros((n, 2))
    pos = 0.0
    for beats, note in melody:
        if note is not None:
            add_wrapped(lead, int(pos * beat * RATE), panned(flute(hz(note), beats * beat * 0.95, rnd), 0.55) * 0.16)
        pos += beats
    for i, chord in enumerate(chords):
        start = i * chord_len
        for roll in (0, chord_len // 2):  # a slow rolled harp chord twice per bar
            for k, note in enumerate(chord[1:]):
                add_wrapped(dry, start + roll + int(k * 0.12 * RATE),
                            panned(pluck(hz(note), 5, rnd, 0.4), 0.25 + 0.15 * k) * 0.13)
        add_wrapped(dry, start, pad_note(hz(chord[0]), chord_len / RATE, rnd) * 0.07)
        add_wrapped(dry, start, pad_note(hz(chord[2]), chord_len / RATE, rnd) * 0.03)
    mix = dry + lead + loop_reverb(dry * 0.6 + lead, reverb_ir(4.5)) * 0.45
    wind = crossfaded(lambda m: lowpass(rnd.standard_normal((m, 2)), 600) * 0.025, n, 3 * RATE)
    return mix + wind


VARIANTS = {"lute": lute, "choir": choir, "flute": flute_song}


def save(samples, out):
    samples = np.tanh(samples * 1.2)
    samples = (samples / np.max(np.abs(samples)) * 0.85 * 32767).astype("<i2")
    wav = out[:-4] + ".tmp.wav"
    with wave.open(wav, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(samples.tobytes())
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", wav, "-c:a", "libvorbis", "-q:a", "4", out], check=True)
    os.remove(wav)
    print(f"{len(samples) / RATE:.0f} s written to {out}")


def main():
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join("art_prototype", "music")
    os.makedirs(out_dir, exist_ok=True)
    for name, make in VARIANTS.items():
        save(make(np.random.default_rng(7)), os.path.join(out_dir, f"menu_{name}.ogg"))


if __name__ == "__main__":
    main()

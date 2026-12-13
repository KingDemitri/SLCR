"""Synthesize two original 2-bar test loops at 150 BPM (bass phrase + breakbeat)."""
import numpy as np, sys, os
from scipy.io import wavfile
from scipy.signal import butter, lfilter

sr = 44100
bpm = 150
beat = 60 / bpm
bars = 2
N = int(bars * 4 * beat * sr)
out_dir = sys.argv[1]
rng = np.random.default_rng(7)

def env(n, a, d):
    t = np.arange(n) / sr
    e = np.minimum(1, t / max(a, 1e-4)) * np.exp(-t / d)
    return e

# ---------------- bass: detuned saws through a moving low-pass + drive, F minor
def saw(f, n, ph=0.0):
    t = np.arange(n) / sr
    return 2 * ((f * t + ph) % 1) - 1

notes = [  # (start in 16ths, length in 16ths, midi note, filter movement)
    (0, 3, 29, 'open'), (3, 1, 29, 'pluck'), (4, 2, 41, 'pluck'), (6, 2, 36, 'wob'),
    (8, 4, 32, 'wob'), (12, 2, 29, 'pluck'), (14, 2, 34, 'open'),
    (16, 3, 29, 'open'), (19, 1, 41, 'pluck'), (20, 4, 39, 'wob'), (24, 2, 36, 'pluck'),
    (26, 2, 37, 'pluck'), (28, 4, 24, 'sweep'),
]
bass = np.zeros((N, 2))
s16 = beat / 4
for st, ln, m, mv in notes:
    n0 = int(st * s16 * sr); n = int(ln * s16 * sr * 0.92)
    f = 440 * 2 ** ((m - 69) / 12)
    v = np.zeros((n, 2))
    for k, det in enumerate([-0.12, 0.0, 0.12]):
        fr = f * 2 ** (det / 12)
        pan = [0.3, 0.5, 0.7][k]
        w = saw(fr, n, rng.random()) + 0.5 * np.sign(np.sin(2 * np.pi * fr * 0.5 * np.arange(n) / sr))
        v[:, 0] += w * (1 - pan); v[:, 1] += w * pan
    t = np.arange(n) / sr
    if mv == 'open': cut = 400 + 2500 * np.exp(-t / 0.15)
    elif mv == 'pluck': cut = 200 + 3500 * np.exp(-t / 0.04)
    elif mv == 'wob': cut = 300 + 1800 * (0.5 + 0.5 * np.sin(2 * np.pi * t * (bpm / 60) * 1.5 - np.pi / 2))
    else: cut = 200 + 4000 * (t / t[-1]) ** 2
    # block-wise time-varying low-pass
    y = np.zeros_like(v); blk = 256
    zi = None
    for i in range(0, n, blk):
        b, a = butter(2, min(cut[i], sr * 0.45) / (sr / 2))
        if zi is None: zi = np.zeros((2, max(len(a), len(b)) - 1))
        for ch in range(2):
            y[i:i + blk, ch], zi[ch] = lfilter(b, a, v[i:i + blk, ch], zi=zi[ch])
    y = np.tanh(2.2 * y) * env(n, 0.003, 10)[:, None]
    y[-200:] *= np.linspace(1, 0, 200)[:, None]
    # sub
    sub = np.sin(2 * np.pi * f * t) * 0.5
    y += sub[:, None]
    bass[n0:n0 + n] += y
bass *= 0.7 / np.max(np.abs(bass))

# ---------------- drums: a break
def kick(n):
    t = np.arange(n) / sr
    f = 45 + 120 * np.exp(-t / 0.035)
    ph = 2 * np.pi * np.cumsum(f) / sr
    return np.tanh(1.5 * np.sin(ph) * env(n, 0.001, 0.22))

def snare(n):
    t = np.arange(n) / sr
    noise = rng.standard_normal(n)
    b, a = butter(2, [1200 / (sr / 2), 9000 / (sr / 2)], 'band')
    nz = lfilter(b, a, noise) * env(n, 0.001, 0.12)
    tone = np.sin(2 * np.pi * 190 * t) * env(n, 0.001, 0.06)
    return 0.8 * nz + 0.6 * tone

def hat(n, open_=False):
    noise = rng.standard_normal(n)
    b, a = butter(2, 7000 / (sr / 2), 'high')
    return lfilter(b, a, noise) * env(n, 0.0005, 0.12 if open_ else 0.025) * 0.5

drums = np.zeros((N, 2))
pat = {  # 16ths over 2 bars
    'k': [0, 3, 10, 16, 19, 22, 26],
    's': [4, 12, 15, 20, 28, 30],
    'h': [0, 2, 4, 6, 8, 9, 10, 12, 14, 16, 18, 20, 21, 22, 24, 26, 27, 28],
    'o': [7, 23, 31],
}
for name, steps in pat.items():
    for st in steps:
        n0 = int(st * s16 * sr); n = min(int(0.4 * sr), N - n0)
        x = {'k': kick, 's': snare, 'h': hat, 'o': lambda n: hat(n, True)}[name](n)
        pan = {'k': 0.5, 's': 0.45, 'h': 0.65, 'o': 0.35}[name]
        drums[n0:n0 + n, 0] += x * (1 - pan) * 1.6; drums[n0:n0 + n, 1] += x * pan * 1.6
drums *= 0.8 / np.max(np.abs(drums))

os.makedirs(out_dir, exist_ok=True)
wavfile.write(os.path.join(out_dir, 'test_bass_150.wav'), sr, bass.astype(np.float32))
wavfile.write(os.path.join(out_dir, 'test_break_150.wav'), sr, drums.astype(np.float32))
print('ok', N / sr, 's')

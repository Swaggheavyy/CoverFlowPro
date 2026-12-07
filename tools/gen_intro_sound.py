#!/usr/bin/env python3
"""gen_intro_sound.py - 1.6.2: Cover Flow Pro's start-up sound, made here
from nothing (oscillators, noise, filters, a reverb), timed to the intro
(ui.c draw_title_black, RAIN_*; app.h TITLE_SHOW_TIME):

  0.00 - 1.40 s  the code rain begins: a soft rising swell of digital air,
                 a deep tone fading in, faint glitter of data
  1.45 - 2.62 s  the name's 13 letters lock into place: a crystal tick each,
                 climbing a pentatonic scale (an arpeggio)
  2.65 s         the name settles: a warm wide chord blooms
  3.85 s         the circle opens onto the games: a soft whoosh, a deep
                 bloom, a high bell ringing out

Writes src/core/intro_sound_data.c (48 kHz mono 16-bit) and, with
--wav FILE, a WAV to listen to. Needs numpy.
"""
import os
import sys
import numpy as np

SR = 48000
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DUR = 7.6
N = int(SR * DUR)
t = np.arange(N) / SR
rng = np.random.default_rng(160)

# the name's letters lock at RAIN_N0 + i * RAIN_NL + RAIN_FALL (ui.c), the space skipped
RAIN_N0, RAIN_NL, RAIN_FALL = 0.55, 0.09, 0.90
NAME = "Cover Flow Pro"
LOCKS = [RAIN_N0 + i * RAIN_NL + RAIN_FALL for i, ch in enumerate(NAME) if ch != " "]
SETTLE = LOCKS[-1] + 0.05
OPEN = 3.85


def mtof(m):
    return 440.0 * 2 ** ((m - 69) / 12.0)


def env_ar(t0, att, dec, n=N):
    """0 before t0, a rise over att, then an exponential decay (time constant dec)"""
    x = t - t0
    e = np.where(x < 0, 0.0, np.where(x < att, x / max(att, 1e-6), np.exp(-(x - att) / dec)))
    return e


def onepole_lp(x, fc):
    a = np.exp(-2 * np.pi * np.asarray(fc) / SR)
    y = np.empty_like(x)
    s = 0.0
    if np.ndim(a) == 0:
        a = np.full_like(x, a)
    for i in range(len(x)):
        s = (1 - a[i]) * x[i] + a[i] * s
        y[i] = s
    return y


def svf_bp(x, fc, q=2.0):
    """band-pass, fc may change over time"""
    fc = np.broadcast_to(np.asarray(fc, np.float64), x.shape)
    f = 2 * np.sin(np.pi * np.clip(fc, 20, SR / 6) / SR)
    lp = bp = 0.0
    y = np.empty_like(x)
    for i in range(len(x)):
        hp = x[i] - lp - bp / q
        bp += f[i] * hp
        lp += f[i] * bp
        y[i] = bp
    return y


def bell(f, t0, amp, decay=1.6, ratio=3.5, index=1.2):
    """a glassy FM bell"""
    x = t - t0
    m = x >= 0
    out = np.zeros(N)
    xx = x[m]
    idx = index * np.exp(-xx / 0.35)
    out[m] = np.sin(2 * np.pi * f * xx + idx * np.sin(2 * np.pi * f * ratio * xx)) * np.exp(-xx / decay) * np.minimum(1, xx / 0.002)
    return out * amp


def pad_voice(f, t0, att, rel_at, rel, amp, detune=0.004):
    x = t - t0
    e = np.clip(x / att, 0, 1) ** 2 * np.where(t < rel_at, 1.0, np.exp(-(t - rel_at) / rel))
    e[x < 0] = 0
    ph = 2 * np.pi * f * np.maximum(x, 0)
    s = (np.sin(ph) + 0.45 * np.sin(ph * (1 + detune)) + 0.45 * np.sin(ph * (1 - detune)) + 0.18 * np.sin(2 * ph) + 0.06 * np.sin(3 * ph))
    return s * e * amp


def reverb(x, tail=2.8, seed=3):
    """a smooth hall: the sound convolved with decaying, softened noise"""
    n = int(tail * SR)
    r = np.random.default_rng(seed)
    ir = r.standard_normal(n) * np.exp(-np.arange(n) / (tail * SR / 6.5))
    ir = onepole_lp(ir, 5200.0)
    ir[: int(0.012 * SR)] *= np.linspace(0, 1, int(0.012 * SR))
    ir /= np.sqrt(np.sum(ir ** 2))
    L = len(x) + n
    nf = 1 << int(np.ceil(np.log2(L)))
    y = np.fft.irfft(np.fft.rfft(x, nf) * np.fft.rfft(ir, nf), nf)[: len(x)]
    return y


def make():
    dry = np.zeros(N)
    # 1. the code rain begins: rising air, a deep tone, glitter
    noise = rng.standard_normal(N)
    sweep = 300 * (1 + 12 * np.clip(t / 2.6, 0, 1) ** 2)
    air = svf_bp(noise, sweep, 1.6) * np.clip(t / 1.4, 0, 1) ** 1.5 * np.where(t < SETTLE, 1.0, np.exp(-(t - SETTLE) / 0.5))
    dry += air * 0.10
    deep = np.sin(2 * np.pi * mtof(38) * t) * 0.6 + np.sin(2 * np.pi * mtof(50) * t) * 0.25
    dry += deep * np.clip(t / 1.8, 0, 1) ** 2 * np.where(t < OPEN, 1.0, np.exp(-(t - OPEN) / 0.6)) * 0.14
    for k in range(26):                                   # glitter: the rain's characters
        t0 = 0.15 + rng.random() * 1.35
        f = mtof(rng.choice([86, 88, 91, 93, 95, 98, 100]))
        dry += bell(f, t0, 0.025 + 0.020 * rng.random(), decay=0.05, ratio=2.0, index=0.6)
    # 2. each letter locks: a crystal tick, up a pentatonic scale
    scale = [62, 64, 66, 69, 71, 74, 76, 78, 81, 83, 86, 88, 90]
    for i, tl in enumerate(LOCKS):
        f = mtof(scale[i % len(scale)] + 12)
        dry += bell(f, tl, 0.09 + 0.004 * i, decay=0.22, ratio=3.0, index=0.9)
        dry += bell(f * 2, tl, 0.025, decay=0.06, ratio=1.0, index=0.3)
    # 3. the name settles: a chord blooms (D major 9, wide)
    for m, a in ((38, 0.16), (50, 0.12), (57, 0.10), (62, 0.09), (64, 0.08), (66, 0.08), (69, 0.07), (73, 0.05)):
        dry += pad_voice(mtof(m), SETTLE, 0.35, OPEN + 0.4, 1.6, a)
    dry += bell(mtof(86), SETTLE + 0.02, 0.10, decay=1.4)
    dry += bell(mtof(93), SETTLE + 0.10, 0.05, decay=1.2)
    # 4. the circle opens: a whoosh, a deep bloom, a bell ringing out
    wn = svf_bp(rng.standard_normal(N), 4000 * np.exp(-np.clip(t - OPEN, 0, None) / 0.5) + 250, 1.2)
    dry += wn * env_ar(OPEN - 0.25, 0.25, 0.45) * 0.10
    dry += np.sin(2 * np.pi * mtof(26) * t + 2.0 * np.sin(2 * np.pi * mtof(26) * 0.5 * t) * env_ar(OPEN, 0.01, 0.2)) * env_ar(OPEN, 0.04, 0.9) * 0.30
    dry += bell(mtof(93), OPEN + 0.03, 0.10, decay=2.4)
    dry += bell(mtof(98), OPEN + 0.12, 0.05, decay=2.0)
    dry += bell(mtof(81), OPEN + 0.06, 0.06, decay=2.2, ratio=2.0)
    wet = reverb(dry)
    out = dry * 0.72 + wet * 0.55
    # a soft high cut and a fade at the very end
    out = onepole_lp(out, 11000.0)
    out *= np.where(t > DUR - 0.8, np.clip((DUR - t) / 0.8, 0, 1), 1.0)
    out /= np.max(np.abs(out))
    return out * 0.55                                     # its peak, like the loudest UI sounds (sound.c)


def write_c(x, path):
    pcm = np.clip(np.round(x * 32767), -32768, 32767).astype(np.int16)
    with open(path, "w", newline="\n") as f:
        f.write("/* intro_sound_data.c - generated by tools/gen_intro_sound.py: the start-up\n"
                " * sound, 48 kHz mono 16-bit. Don't edit. */\n#include <stdint.h>\n\n")
        f.write("const int g_intro_sound_len = %d;\n" % len(pcm))
        f.write("const short g_intro_sound[%d] = {\n" % len(pcm))
        for i in range(0, len(pcm), 24):
            f.write("    " + ", ".join(str(int(v)) for v in pcm[i:i + 24]) + ",\n")
        f.write("};\n")
    print("wrote", path, len(pcm), "samples")


def write_wav(x, path):
    import wave
    pcm = np.clip(np.round(x * 32767), -32768, 32767).astype("<i2")
    with wave.open(path, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes(pcm.tobytes())
    print("wrote", path)


if __name__ == "__main__":
    x = make()
    write_c(x, os.path.join(ROOT, "src", "core", "intro_sound_data.c"))
    if "--wav" in sys.argv:
        write_wav(x, sys.argv[sys.argv.index("--wav") + 1])

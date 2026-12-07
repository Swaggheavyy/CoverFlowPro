#!/usr/bin/env python3
"""gen_sfx_styles.py - 1.6.0: the UI sound styles, synthesized.

Four sets of the six UI sounds (sound.h SoundId order: move, tab, open,
close, change, confirm), all original:

  Alien     a spaceship's computer: bloops, warps, whole-tone arpeggios
  Imperial  a battle station: servos, hydraulics, heavy doors, a low minor
            power-up
  Code      digital rain: bit-crushed chirps, data bursts, an "access
            granted" chime
  Aero      glass and water: tinks, drops, bubbly chimes (Frutiger Aero)
  Matrix    (1.6.7) falling green code: digital drops, glitches, a low
            minor pulse
  Y2K       (1.6.7) the early web in chrome: bubbles, sparkles, a chorused
            major arpeggio
  Millennium (1.6.7) early-2000s console menus: FM marimba and electric
            piano

1.6.7: every confirm (select) is a short, soft tick in its style's own
voice; they were up to 1.3 s of arpeggio and reverb, too much for a press.

(The XMB style isn't made here: Cover Flow Pro reads the console's own XMB
sounds from its system files at start-up: sound_load_xmb, sound.c.)

Writes src/core/sfx_styles_data.c (48 kHz mono 16-bit) and, with --wav DIR,
each sound as a WAV to listen to. Needs numpy.
"""
import os
import sys
import struct
import wave
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SR = 48000
NAMES = ["move", "tab", "open", "close", "change", "confirm"]
rng = np.random.default_rng(20261202)


def t_of(dur):
    return np.arange(int(dur * SR)) / SR


def osc(freq, dur, shape="sine"):
    """freq: number or array (Hz) -> waveform"""
    n = int(dur * SR)
    f = np.broadcast_to(np.asarray(freq, dtype=np.float64), (n,)) if np.ndim(freq) == 0 else np.asarray(freq)[:n]
    ph = np.cumsum(f) / SR
    if shape == "sine":
        return np.sin(2 * np.pi * ph)
    if shape == "square":
        return np.sign(np.sin(2 * np.pi * ph))
    if shape == "tri":
        return 2 * np.abs(2 * (ph - np.floor(ph + 0.5))) - 1
    if shape == "saw":
        return 2 * (ph - np.floor(ph + 0.5))
    raise ValueError(shape)


def env(dur, att=0.002, tau=0.05, hold=0.0):
    t = t_of(dur)
    e = np.where(t < att, t / max(att, 1e-6), np.exp(-np.maximum(t - att - hold, 0) / tau))
    return e


def glide(f0, f1, dur, curve="exp"):
    t = t_of(dur) / dur
    if curve == "exp":
        return f0 * (f1 / f0) ** t
    return f0 + (f1 - f0) * t


def onepole_lp(x, fc):
    a = 1 - np.exp(-2 * np.pi * fc / SR)
    y = np.empty_like(x)
    s = 0.0
    for i, v in enumerate(x):
        s += a * (v - s)
        y[i] = s
    return y


def lp(x, fc, order=2):
    for _ in range(order):
        x = onepole_lp(x, fc)
    return x


def hp(x, fc):
    return x - onepole_lp(x, fc)


def bandpass(x, fc, q=4.0):
    """state-variable band-pass, fc may be an array"""
    n = len(x)
    fcs = np.broadcast_to(np.asarray(fc, dtype=np.float64), (n,)) if np.ndim(fc) == 0 else np.asarray(fc)
    f = 2 * np.sin(np.pi * np.minimum(fcs, SR / 6) / SR)
    low = band = 0.0
    y = np.empty(n)
    for i in range(n):
        low += f[i] * band
        high = x[i] - low - band / q
        band += f[i] * high
        y[i] = band
    return y


def noise(dur):
    return rng.uniform(-1, 1, int(dur * SR))


def fm(fc, ratio, index, dur, idx_tau=0.1):
    t = t_of(dur)
    ix = index * np.exp(-t / idx_tau)
    return np.sin(2 * np.pi * fc * t + ix * np.sin(2 * np.pi * fc * ratio * t))


def bell(f, dur, tau=0.4, partials=((1, 1.0), (2.76, 0.35), (5.4, 0.15), (8.93, 0.06))):
    t = t_of(dur)
    y = np.zeros_like(t)
    for r, a in partials:
        y += a * np.sin(2 * np.pi * f * r * t) * np.exp(-t * r ** 0.5 / tau)
    return y * np.minimum(t / 0.002, 1)


def crush(x, bits=4, hold=4):
    q = 2 ** (bits - 1)
    y = np.round(x * q) / q
    if hold > 1:
        y = np.repeat(y[::hold], hold)[:len(x)]
    return y


def place(total, parts):
    """parts: list of (start seconds, array) -> mixed array of total seconds"""
    out = np.zeros(int(total * SR))
    for st, a in parts:
        i = int(st * SR)
        n = min(len(a), len(out) - i)
        if n > 0:
            out[i:i + n] += a[:n]
    return out


def reverb(x, tail=0.6, mix=0.25, seed=1):
    """a soft tail: convolution with decaying noise"""
    r = np.random.default_rng(seed)
    n = int(tail * SR)
    ir = r.standard_normal(n) * np.exp(-np.arange(n) / (tail * SR / 6.0))
    ir = lp(ir, 5000, 1)
    ir /= np.sqrt(np.sum(ir ** 2))
    wet = np.convolve(x, ir)
    y = np.concatenate([x, np.zeros(len(wet) - len(x))])
    return y * (1 - mix * 0.3) + wet * mix


def fade_tail(x, ms=8):
    n = min(len(x), int(ms / 1000 * SR))
    if n > 1:
        x = x.copy()
        x[-n:] *= np.linspace(1, 0, n)
    return x


def trim(x, rel=0.003):
    """cut the tail where it has faded to -50 dB of the peak"""
    floor = np.max(np.abs(x)) * rel if len(x) else 0.0
    idx = np.nonzero(np.abs(x) > floor)[0]
    if len(idx) == 0:
        return x[:1]
    return fade_tail(x[:idx[-1] + 1])


def mtof(m):
    return 440.0 * 2 ** ((m - 69) / 12.0)


# ---------------------------------------------------------------- Alien
def alien():
    s = {}
    d = 0.06
    s["move"] = osc(glide(1500, 880, d), d) * env(d, 0.002, 0.018) * 0.9 + osc(glide(3000, 1760, d), d) * env(d, 0.002, 0.01) * 0.15
    d = 0.12
    a = osc(glide(1100, 1100, d), d) * env(d, 0.001, 0.015)
    b = osc(glide(1650, 1650, d), d) * env(d, 0.001, 0.02)
    s["change"] = place(0.12, [(0, a * 0.8), (0.045, b * 0.7)])
    d = 0.32
    sw = glide(350, 2600, d)
    nz = bandpass(noise(d), sw, 6) * 1.6
    th = osc(glide(300, 950, d), d) * (0.6 + 0.4 * np.sin(2 * np.pi * 28 * t_of(d)))
    s["tab"] = (nz * 0.6 + th * 0.4) * env(d, 0.02, 0.08, 0.08)
    notes = [76, 78, 80, 82, 86]   # whole-tone run
    parts = [(i * 0.055, fm(mtof(m), 1.41, 1.2, 0.5, 0.08) * env(0.5, 0.002, 0.16) * (0.75 + 0.06 * i)) for i, m in enumerate(notes)]
    s["open"] = reverb(place(0.75, parts), 0.6, 0.35)
    notes = [84, 80, 76]
    parts = [(i * 0.06, fm(mtof(m), 1.41, 1.0, 0.45, 0.08) * env(0.45, 0.002, 0.13) * 0.8) for i, m in enumerate(notes)]
    parts.append((0.10, osc(glide(420, 140, 0.35), 0.35) * env(0.35, 0.01, 0.12) * 0.5))
    s["close"] = reverb(place(0.7, parts), 0.5, 0.3)
    a = osc(1320, 0.04) * env(0.04, 0.001, 0.014)
    b = osc(1980, 0.05) * env(0.05, 0.001, 0.018)
    s["confirm"] = reverb(place(0.12, [(0, a * 0.7), (0.035, b * 0.55)]), 0.25, 0.15)
    return s


# ---------------------------------------------------------------- Imperial
def imperial():
    s = {}
    d = 0.07
    click = bandpass(noise(d), 2400, 3) * env(d, 0.0005, 0.006) * 1.6
    thump = osc(glide(140, 70, d), d) * env(d, 0.001, 0.02)
    s["move"] = click * 0.5 + thump * 0.8
    d = 0.11
    beep = lp(osc(880, d, "square"), 2500) * env(d, 0.002, 0.05, 0.03) * 0.5 + osc(440, d, "square") * env(d, 0.002, 0.04) * 0.15
    s["change"] = lp(beep, 3500, 1)
    d = 0.32
    hiss = hp(noise(d), 1800) * env(d, 0.004, 0.07) * 0.8
    clunk = osc(glide(95, 55, 0.12), 0.12) * env(0.12, 0.001, 0.04)
    s["tab"] = place(0.32, [(0, hiss * 0.7), (0.0, clunk * 0.9)])
    d = 0.75
    t = t_of(d)
    hum = lp(osc(glide(62, 108, d), d, "saw"), 600) * np.minimum(t / 0.35, 1) * np.exp(-np.maximum(t - 0.5, 0) / 0.1)
    air = hp(noise(d), 1200) * np.minimum(t / 0.5, 1) * np.exp(-np.maximum(t - 0.55, 0) / 0.06) * 0.35
    ring = sum(osc(f, d) * env(d, 0.2, 0.25, 0.2) * a for f, a in ((331, 0.08), (512, 0.05), (791, 0.03)))
    s["open"] = reverb(hum * 0.9 + air + ring, 0.6, 0.25)
    d = 0.6
    hiss = hp(noise(0.25), 1500) * env(0.25, 0.01, 0.06) * 0.5
    slam = osc(glide(110, 45, 0.25), 0.25) * env(0.25, 0.0008, 0.07) * 1.1
    metal = sum(osc(f, 0.5) * env(0.5, 0.001, 0.12) * a for f, a in ((330, 0.18), (512, 0.12), (791, 0.08), (1220, 0.05)))
    s["close"] = reverb(place(d, [(0, hiss), (0.1, slam), (0.1, metal)]), 0.6, 0.3)
    click = bandpass(noise(0.03), 1800, 4) * env(0.03, 0.0005, 0.006) * 1.2
    beep = lp(osc(523, 0.07, "square"), 1500) * env(0.07, 0.002, 0.025) * 0.4
    s["confirm"] = place(0.1, [(0, click * 0.6), (0.012, beep)])
    return s


# ---------------------------------------------------------------- Code
def code():
    s = {}
    d = 0.035
    s["move"] = crush(osc(2400, d, "square") * env(d, 0.0005, 0.008), 3, 3) * 0.5
    d = 0.06
    k1 = hp(noise(0.012), 2500) * env(0.012, 0.0003, 0.003)
    sq = crush(osc(1800, 0.03, "square") * env(0.03, 0.0005, 0.01), 3, 2) * 0.35
    s["change"] = place(d, [(0, k1 * 0.8), (0.018, k1 * 0.6), (0.005, sq)])
    pitches = [1760, 2637, 1318, 3520, 2093, 1568, 2794, 2349]
    parts = [(i * 0.016, crush(osc(f, 0.014, "square") * env(0.014, 0.0005, 0.006), 3, 4) * 0.45) for i, f in enumerate(pitches)]
    s["tab"] = place(0.16, parts)
    parts = []
    for i in range(14):
        f = 600 * 2 ** (i / 5.0 + rng.uniform(-0.3, 0.3))
        parts.append((i * 0.022, crush(osc(f, 0.02, "square") * env(0.02, 0.0005, 0.008), 3, 3) * 0.4))
    parts.append((0.31, osc(mtof(88), 0.3) * env(0.3, 0.002, 0.08) * 0.35))
    s["open"] = reverb(place(0.62, parts), 0.4, 0.2)
    parts = []
    for i in range(9):
        f = 3000 * 2 ** (-i / 3.5 + rng.uniform(-0.2, 0.2))
        parts.append((i * 0.025, crush(osc(f, 0.022, "square") * env(0.022, 0.0005, 0.01), 3, 2 + i) * 0.4))
    s["close"] = place(0.3, parts)
    blip = lp(crush(osc(1568, 0.05, "square") * env(0.05, 0.001, 0.015), 4, 2), 3000) * 0.5
    tick = hp(noise(0.01), 2500) * env(0.01, 0.0003, 0.003) * 0.4
    s["confirm"] = place(0.07, [(0, tick), (0.004, blip)])
    return s


# ---------------------------------------------------------------- Aero
def aero():
    s = {}
    d = 0.09
    s["move"] = bell(2093, d, 0.05, ((1, 1.0), (2.76, 0.2))) * 0.6
    d = 0.09
    s["change"] = osc(glide(750, 1600, 0.03, "exp").tolist() + [1600] * (int(d * SR) - int(0.03 * SR)), d) * env(d, 0.001, 0.03) * 0.7
    d = 0.3
    drop1 = osc(glide(900, 1900, 0.04).tolist() + [1900] * int(0.04 * SR), 0.08) * env(0.08, 0.001, 0.025)
    drop2 = osc(glide(1250, 2600, 0.035).tolist() + [2600] * int(0.045 * SR), 0.08) * env(0.08, 0.001, 0.025)
    air = bandpass(noise(0.22), glide(1500, 5000, 0.22), 2) * env(0.22, 0.03, 0.05) * 0.25
    s["tab"] = reverb(place(d, [(0, drop1 * 0.6), (0.055, drop2 * 0.5), (0, air)]), 0.4, 0.25)
    notes = [84, 88, 91, 95, 98]       # Cmaj9
    parts = [(i * 0.04, bell(mtof(m), 1.0, 0.35) * (0.5 - 0.03 * i)) for i, m in enumerate(notes)]
    s["open"] = reverb(place(1.0, parts), 0.9, 0.4)
    parts = [(0, bell(mtof(91), 0.8, 0.3) * 0.5), (0.09, bell(mtof(84), 0.8, 0.35) * 0.5)]
    s["close"] = reverb(place(0.8, parts), 0.7, 0.35)
    s["confirm"] = reverb(bell(mtof(96), 0.35, 0.12, ((1, 1.0), (2.76, 0.25), (5.4, 0.08))) * 0.6, 0.35, 0.2)
    return s


# ---------------------------------------------------------------- Matrix (1.6.7)
def matrix():
    s = {}

    def drip(f, d=0.05):
        """a digital drop: a quick fall in pitch"""
        return osc(glide(f, f * 0.62, d), d) * env(d, 0.0008, d * 0.28)

    s["move"] = crush(drip(2400, 0.045), 5, 2) * 0.7
    s["change"] = place(0.09, [(0, crush(drip(2000, 0.04), 5, 2) * 0.6), (0.035, crush(drip(2800, 0.04), 5, 2) * 0.5)])
    parts = [(i * 0.022, crush(drip(3200 * 2 ** (-i / 6 + rng.uniform(-0.15, 0.15)), 0.035), 4, 2) * 0.45) for i in range(6)]
    parts.append((0, bandpass(noise(0.18), 6000, 2) * env(0.18, 0.01, 0.05) * 0.12))
    s["tab"] = place(0.2, parts)
    parts = [(i * 0.028, crush(drip(2600 * 2 ** rng.uniform(-0.5, 0.4), 0.05), 4, 2) * 0.4) for i in range(12)]
    d = 0.7
    t = t_of(d)
    pad = lp(osc(mtof(45), d, "saw") + osc(mtof(52), d, "saw") * 0.6, 900) * np.minimum(t / 0.15, 1) * np.exp(-np.maximum(t - 0.35, 0) / 0.12) * 0.35
    parts.append((0.05, pad))
    s["open"] = reverb(place(0.8, parts), 0.5, 0.25)
    parts = [(i * 0.03, crush(drip(1200 * 2 ** (i / 5.0), 0.04), 4, 3) * 0.4) for i in range(6)]
    parts.append((0.18, crush(noise(0.05), 3, 6) * env(0.05, 0.001, 0.015) * 0.3))
    s["close"] = place(0.3, parts)
    k = crush(hp(noise(0.01), 3000) * env(0.01, 0.0003, 0.003), 4, 2)
    s["confirm"] = place(0.08, [(0, k * 0.5), (0.008, drip(1760, 0.05) * 0.5)])
    return s


# ---------------------------------------------------------------- Y2K (1.6.7)
def y2k():
    s = {}

    def bubble(f0, f1, d):
        t = t_of(d)
        return osc(glide(f0, f1, d) * (1 + 0.01 * np.sin(2 * np.pi * 30 * t)), d) * env(d, 0.003, d * 0.35)

    def chorus(f, d, tau):
        return (osc(f, d, "tri") + osc(f * 1.006, d, "tri") * 0.7 + osc(f * 0.994, d, "tri") * 0.7) * env(d, 0.004, tau) / 2.4

    s["move"] = bubble(900, 1500, 0.06) * 0.8
    ping = osc(2637, 0.05) * env(0.05, 0.001, 0.015) * 0.6 + osc(3951, 0.05) * env(0.05, 0.001, 0.01) * 0.3
    s["change"] = place(0.1, [(0, ping), (0.04, osc(3520, 0.05) * env(0.05, 0.001, 0.015) * 0.5)])
    d = 0.3
    sweep = bandpass(noise(d), glide(800, 7000, d), 3) * env(d, 0.06, 0.06, 0.08) * 0.6
    s["tab"] = reverb(place(0.35, [(0, sweep), (0.2, osc(2637, 0.12) * env(0.12, 0.001, 0.04) * 0.5)]), 0.3, 0.2)
    parts = [(i * 0.05, chorus(mtof(m), 0.5, 0.15) * 0.6) for i, m in enumerate((72, 76, 79, 84, 88))]   # C major up
    parts.append((0.25, bubble(1200, 2400, 0.08) * 0.4))
    s["open"] = reverb(place(0.8, parts), 0.6, 0.3)
    parts = [(i * 0.055, chorus(mtof(m), 0.4, 0.12) * 0.6) for i, m in enumerate((84, 79, 72))]
    s["close"] = reverb(place(0.6, parts), 0.5, 0.25)
    s["confirm"] = bubble(700, 1400, 0.07) * 0.7       # a soft pop
    return s


# ---------------------------------------------------------------- Millennium (1.6.7)
def millennium():
    s = {}

    def marimba(f, d=0.35, tau=0.09):
        return fm(f, 4.0, 2.2, d, 0.02) * env(d, 0.001, tau)

    def epiano(f, d=0.8, tau=0.3):
        return fm(f, 1.0, 1.6, d, 0.25) * env(d, 0.004, tau)

    s["move"] = marimba(mtof(88), 0.12, 0.035) * 0.8
    s["change"] = place(0.16, [(0, marimba(mtof(84), 0.12, 0.035) * 0.7), (0.06, marimba(mtof(91), 0.12, 0.035) * 0.6)])
    d = 0.28
    swish = bandpass(noise(d), glide(400, 3000, d), 2) * env(d, 0.05, 0.05, 0.05) * 0.3
    s["tab"] = place(0.3, [(0, swish), (0.12, marimba(mtof(88), 0.15, 0.05) * 0.5)])
    parts = [(i * 0.035, epiano(mtof(m + 12), 0.9, 0.35) * 0.4) for i, m in enumerate((60, 64, 67, 71))]   # Cmaj7, rolled
    s["open"] = reverb(place(1.0, parts), 0.7, 0.3)
    s["close"] = reverb(place(0.45, [(0, marimba(mtof(91), 0.3, 0.08) * 0.6), (0.08, marimba(mtof(84), 0.3, 0.1) * 0.6)]), 0.4, 0.2)
    s["confirm"] = reverb(marimba(mtof(84), 0.25, 0.06) * 0.7, 0.3, 0.15)
    return s


# per sound: the peak it's set to (the frequent ones softer)
PEAK = {"move": 0.22, "change": 0.24, "tab": 0.30, "open": 0.32, "close": 0.30, "confirm": 0.22}   # 1.6.7: confirm softer
STYLES = [("alien", alien), ("imperial", imperial), ("code", code), ("aero", aero),
          ("matrix", matrix), ("y2k", y2k), ("millennium", millennium)]   # 1.6.7: SFX_STYLE_* order


def finish(x, name):
    x = trim(np.asarray(x, dtype=np.float64))
    pk = np.max(np.abs(x)) if len(x) else 1.0
    if pk > 0:
        x = x * (PEAK[name] / pk)
    return np.clip(np.round(x * 32767), -32768, 32767).astype(np.int16)


def main():
    wav_dir = None
    if "--wav" in sys.argv:
        wav_dir = sys.argv[sys.argv.index("--wav") + 1]
        os.makedirs(wav_dir, exist_ok=True)
    L = ["/* sfx_styles_data.c - GENERATED by tools/gen_sfx_styles.py. Do not edit.",
         " * The UI sound styles (sound.h SFX_STYLE_*): 48 kHz mono 16-bit, in SoundId order. */",
         '#include "sound.h"', ""]
    tables = []
    total = 0
    for sname, fn in STYLES:
        snd = fn()
        for n in NAMES:
            d = finish(snd[n], n)
            total += len(d)
            print("%-9s %-8s %6d samples (%.3f s)" % (sname, n, len(d), len(d) / SR))
            L.append("static const short k_%s_%s[%d] = {" % (sname, n, len(d)))
            vals = d.tolist()
            for i in range(0, len(vals), 24):
                L.append("  " + ",".join(str(v) for v in vals[i:i + 24]) + ",")
            L.append("};")
            if wav_dir:
                w = wave.open(os.path.join(wav_dir, "%s_%s.wav" % (sname, n)), "wb")
                w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
                w.writeframes(struct.pack("<%dh" % len(vals), *vals)); w.close()
        tables.append(sname)
    L.append("const short *const g_sfx_style[%d][SND_COUNT] = {" % len(STYLES))
    for sname in tables:
        L.append("    { %s }," % ", ".join("k_%s_%s" % (sname, n) for n in NAMES))
    L.append("};")
    L.append("const int g_sfx_style_len[%d][SND_COUNT] = {" % len(STYLES))
    for sname in tables:
        L.append("    { %s }," % ", ".join("(int)(sizeof(k_%s_%s) / sizeof(short))" % (sname, n) for n in NAMES))
    L.append("};")
    out = os.path.join(ROOT, "src", "core", "sfx_styles_data.c")
    with open(out, "w", newline="\n") as f:
        f.write("\n".join(L) + "\n")
    print("wrote %s (%d samples, %.1f s)" % (out, total, total / SR))


if __name__ == "__main__":
    main()

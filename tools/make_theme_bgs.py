#!/usr/bin/env python3
"""make_theme_bgs.py - 1.6.0: the theme backgrounds (Y2K, Frutiger Aero).

Eight original pictures, drawn here from nothing (gradients, noise, shapes):

  Y2K - Liquid Chrome    chrome blobs mirroring a sky and a horizon, sparkles
  Y2K - Cyber Grid       a glowing grid to the horizon, a glass orb, light streaks
  Y2K - Holo Bubbles     holographic foil, iridescent bubbles, four-point stars
  Y2K - Tech Rings       silver-blue HUD rings, arcs and panels
  Aero - Sky Meadow      blue sky, soft clouds, glossy green hills, the sun
  Aero - Bubbles         aqua water, glossy bubbles, light rays from above
  Aero - Aurora          ribbons of light over deep blue, bokeh
  Aero - Glass Waves     glossy translucent waves over aqua and green

1.6.1: they are the still part of each scene: Cover Flow Pro draws what
moves over them (ui.c theme_anim: bubbles, rays, the grid's lines, the
rings, clouds, aurora curtains, waves, the chrome's shine and sparkles), so
those are left out here or kept faint.

Writes pkgfiles/USRDIR/themes/<name>.jpg (1920x1080): the package installs
them, Cover Flow Pro copies them into its backgrounds folder at start-up.
--preview DIR also writes small PNGs. Needs numpy and Pillow.
"""
import os
import sys
import numpy as np
from PIL import Image, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W, H = 1920, 1080
OUT = os.path.join(ROOT, "pkgfiles", "USRDIR", "themes")

yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
U = xx / W
V = yy / H


def rgb(h):
    h = h.lstrip("#")
    return np.array([int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4)], np.float32)


def lerp(a, b, t):
    t = np.asarray(t, np.float32)[..., None] if np.ndim(t) else t
    return a + (b - a) * t


def smooth(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def vgrad(stops):
    """vertical gradient: [(v, color)...]"""
    img = np.zeros((H, W, 3), np.float32)
    for (v0, c0), (v1, c1) in zip(stops[:-1], stops[1:]):
        m = (V >= v0) & (V <= v1)
        t = ((V - v0) / max(v1 - v0, 1e-6))[m]
        img[m] = rgb(c0) + (rgb(c1) - rgb(c0)) * t[:, None]
    return img


def over(img, col, a):
    a = np.clip(a, 0, 1)[..., None]
    return img * (1 - a) + np.asarray(col, np.float32) * a


def add(img, col, a):
    return img + np.asarray(col, np.float32) * np.clip(a, 0, None)[..., None]


def blob(cx, cy, r, soft=1.0):
    d = np.sqrt(((xx - cx) / r) ** 2 + ((yy - cy) / r) ** 2)
    return np.exp(-d * d * 2.2 / soft)


def fbm(seed, scale=6, octaves=5, w=W, h=H):
    """smooth value noise, 0..1"""
    rng = np.random.default_rng(seed)
    out = np.zeros((h, w), np.float32)
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        n = int(scale * 2 ** o) + 2
        g = rng.random((n, int(n * w / h) + 2)).astype(np.float32)
        im = Image.fromarray((g * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC)
        out += np.asarray(im, np.float32) / 255.0 * amp
        tot += amp
        amp *= 0.5
    return out / tot


def sparkle(img, x, y, size, col=(1, 1, 1), a=1.0):
    """a four-point star with a soft glow"""
    dx, dy = np.abs(xx - x), np.abs(yy - y)
    ray = np.exp(-dy / (size * 0.035)) * np.exp(-dx / size) + np.exp(-dx / (size * 0.035)) * np.exp(-dy / size)
    glow = np.exp(-(dx * dx + dy * dy) / (size * size * 0.06))
    return add(img, col, (ray * 0.9 + glow * 0.6) * a)


def finish(img, name, preview=None):
    img = np.clip(img, 0, 1)
    # a hair of grain: no banding in the gradients
    img = img + (np.random.default_rng(len(name)).random((H, W, 1)).astype(np.float32) - 0.5) / 255.0
    im = Image.fromarray((np.clip(img, 0, 1) * 255 + 0.5).astype(np.uint8), "RGB")
    os.makedirs(OUT, exist_ok=True)
    p = os.path.join(OUT, name + ".jpg")
    im.save(p, quality=90, optimize=True, progressive=False, subsampling=0)
    print("wrote", p, os.path.getsize(p), "bytes")
    if preview:
        os.makedirs(preview, exist_ok=True)
        im.resize((480, 270), Image.LANCZOS).save(os.path.join(preview, name + ".png"))


# ======================================================================== Y2K
def box_blur(a, r, passes=3):
    """an approximately Gaussian blur at full precision (box filters by cumulative sums)"""
    a = a.astype(np.float64)
    for _ in range(passes):
        for ax in (0, 1):
            pad = [(0, 0), (0, 0)]
            pad[ax] = (r + 1, r)
            c = np.cumsum(np.pad(a, pad, mode="edge"), axis=ax)
            if ax == 0:
                a = (c[2 * r + 1:, :] - c[:-2 * r - 1, :]) / (2 * r + 1)
            else:
                a = (c[:, 2 * r + 1:] - c[:, :-2 * r - 1]) / (2 * r + 1)
    return a.astype(np.float32)


def env_map(e, stops):
    """a colour for each value of e from [(e, '#rrggbb')...] stops"""
    es = np.array([x for x, _ in stops], np.float32)
    cs = np.array([rgb(c) for _, c in stops], np.float32)
    return np.stack([np.interp(e, es, cs[:, k]) for k in range(3)], -1).astype(np.float32)


def liquid_chrome():
    img = vgrad([(0, "#050a26"), (0.55, "#0c2a70"), (1, "#16093a")])
    img = add(img, rgb("#2f7bff"), blob(W * 0.5, H * 0.55, 700) * 0.30)
    balls = [(0.20, 0.52, 95), (0.27, 0.60, 62), (0.43, 0.42, 125), (0.52, 0.50, 80), (0.69, 0.47, 105),
             (0.78, 0.60, 58), (0.36, 0.74, 48), (0.60, 0.26, 44), (0.88, 0.36, 40), (0.11, 0.33, 34)]
    f = np.zeros((H, W), np.float32)
    for bx, by, r in balls:
        d2 = (xx - bx * W) ** 2 + (yy - by * H) ** 2 + 1.0
        f += r * r / d2
    hgt = np.sqrt(np.clip(1.0 - 1.0 / np.maximum(f, 1e-6), 0, 1)) * 1.6   # a smooth dome over each drop
    hgt = box_blur(hgt, 5)
    inside = smooth(0.97, 1.03, f)
    gy_, gx_ = np.gradient(hgt)
    k = 70.0
    nx, ny, nz = -gx_ * k, -gy_ * k, np.ones_like(hgt)
    nl = np.sqrt(nx * nx + ny * ny + nz * nz)
    nx, ny, nz = nx / nl, ny / nl, nz / nl
    e = ny * 1.3 + nx * 0.12 - 0.38             # what the surface mirrors: sky, the horizon just below the middle, ground
    chrome = env_map(e, [(-1.0, "#2a5cff"), (-0.55, "#9fd0ff"), (-0.12, "#ffffff"), (-0.03, "#f4fbff"), (0.0, "#0b0d22"),
                         (0.12, "#24163e"), (0.55, "#a64fcf"), (1.0, "#ffc4f2")])
    fres = (1 - nz) ** 2.5
    chrome = lerp(chrome, rgb("#bfe4ff"), fres * 0.45)
    lx, ly, lz = -0.45, -0.6, 0.66
    spec = np.clip(nx * lx + ny * ly + nz * lz, 0, 1) ** 60
    chrome = chrome + spec[..., None] * 1.2
    img = img * (1 - inside[..., None]) + chrome * inside[..., None]
    img = add(img, rgb("#5aa0ff"), blob(W * 0.5, H * 0.78, 650, 0.5) * 0.12)
    return img


def cyber_grid():
    img = vgrad([(0, "#020414"), (0.48, "#0a1d5a"), (0.6, "#173a9a"), (1, "#02061a")])
    hz = 0.6 * H
    # the floor grid in perspective
    below = yy > hz
    z = np.where(below, (H - hz) * 0.9 / np.maximum(yy - hz, 1.0), 1e6)
    gxw = (xx - W / 2) * z / (W * 0.9)
    lx = np.abs(gxw * 8 - np.round(gxw * 8))
    lz = np.abs(z * 4 - np.round(z * 4))
    fadez = np.exp(-z * 0.25)
    thick = 0.035 / np.maximum(z, 0.3) ** 0.0
    line = (np.exp(-(lx / 0.035) ** 2) + np.exp(-(lz / (0.04 * np.maximum(z, 0.3))) ** 2)) * fadez
    img = add(img, rgb("#38c8ff"), np.where(below, line * 0.12, 0))     # 1.6.1: faint: the lines are drawn moving
    img = add(img, rgb("#1a6dff"), np.where(below, line * 0.5, 0) * 0 + np.exp(-((yy - hz) / 6) ** 2) * 0.9)
    img = add(img, rgb("#4fd2ff"), np.exp(-((yy - hz) / 60) ** 2) * 0.35)
    # a glass orb over the horizon
    cx, cy, r = W * 0.5, H * 0.42, 210
    d = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2) / r
    orb = smooth(1.0, 0.985, d)
    nzz = np.sqrt(np.clip(1 - d * d, 0, 1))
    body = lerp(rgb("#00a8ff"), rgb("#002a7a"), np.clip((yy - cy) / r * 0.6 + 0.5, 0, 1))
    body = body + rgb("#7ef0ff") * (np.clip(1 - nzz, 0, 1) ** 2)[..., None] * 0.8
    hl = smooth(0.55, 0.0, np.sqrt(((xx - cx) / (r * 0.75)) ** 2 + ((yy - (cy - r * 0.55)) / (r * 0.32)) ** 2))
    body = body + hl[..., None] * 0.85
    img = img * (1 - orb[..., None] * 0.95) + body * orb[..., None] * 0.95
    img = add(img, rgb("#3fb6ff"), blob(cx, cy, r * 2.2, 0.5) * 0.25 * (1 - orb))
    # light streaks
    for y0, a in ((0.25, 0.5), (0.31, 0.3), (0.7, 0.25)):
        img = add(img, rgb("#9fe6ff"), np.exp(-((yy - y0 * H) / 2.5) ** 2) * np.exp(-((xx - W * 0.5) / (W * 0.35)) ** 2) * a)
    return img


def holo_bubbles():
    n = fbm(7, 1.0, 3)
    t = (U * 0.9 + V * 0.6 + n * 0.9) * 1.6
    holo = np.stack([0.80 + 0.20 * np.cos(2 * np.pi * (t + 0.00)),
                     0.78 + 0.20 * np.cos(2 * np.pi * (t + 0.33)),
                     0.88 + 0.12 * np.cos(2 * np.pi * (t + 0.66))], -1)
    img = lerp(holo, rgb("#c8d4ff"), 0.25)
    img = add(img, rgb("#ffffff"), blob(W * 0.3, H * 0.2, 500, 0.7) * 0.25)
    rng = np.random.default_rng(11)
    for i in range(5):                     # 1.6.1: a few far ones, faint; the near ones move
        cx, cy, r = rng.uniform(0.05, 0.95) * W, rng.uniform(0.08, 0.92) * H, rng.uniform(25, 70)
        d = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2) / r
        m = d < 1.02
        if not m.any():
            continue
        film = 0.5 + 0.5 * np.cos(2 * np.pi * (d * 3.0 + (yy - cy) / r * 0.8 + i * 0.37))
        iri = np.stack([0.5 + 0.5 * np.cos(2 * np.pi * (film + 0.0)), 0.5 + 0.5 * np.cos(2 * np.pi * (film + 0.33)),
                        0.5 + 0.5 * np.cos(2 * np.pi * (film + 0.66))], -1)
        edge = smooth(0.6, 1.0, d) * smooth(1.03, 0.99, d)
        a = edge * 0.55 + smooth(1.0, 0.0, d) * 0.06
        img = over(img, iri * 0.6 + 0.45, a * 0.5)
        hl = smooth(0.35, 0.0, np.sqrt(((xx - (cx - r * 0.35)) / (r * 0.35)) ** 2 + ((yy - (cy - r * 0.4)) / (r * 0.18)) ** 2))
        img = add(img, (1, 1, 1), hl * 0.4)
    return img


def tech_rings():
    img = vgrad([(0, "#d6e4f2"), (0.5, "#a9c3df"), (1, "#7d9cc2")])
    img = add(img, rgb("#ffffff"), blob(W * 0.62, H * 0.45, 600, 0.8) * 0.35)
    cx, cy = W * 0.62, H * 0.48
    r = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2)
    ang = np.arctan2(yy - cy, xx - cx)
    rings = [(120, 3, 1.0, None), (180, 1.5, 0.7, (0.2, 2.4)), (240, 6, 0.35, (-2.6, -0.4)), (300, 1.2, 0.6, None),
             (360, 2.5, 0.45, (0.8, 3.0)), (430, 1.0, 0.5, None), (520, 8, 0.18, (-1.0, 1.6))]
    for rad, w, a, arc in rings:
        m = np.exp(-((r - rad) / w) ** 2) * a
        if arc:
            m = m * ((ang > arc[0]) & (ang < arc[1]))
        img = over(img, rgb("#2c5f9e"), m * 0.22)    # 1.6.1: the tracks, faint: the rings turn over them
    # translucent panels
    for x0, y0, x1, y1 in ((0.06, 0.12, 0.30, 0.34), (0.08, 0.62, 0.26, 0.86), (0.80, 0.70, 0.96, 0.92)):
        m = (U > x0) & (U < x1) & (V > y0) & (V < y1)
        img = over(img, rgb("#f4f9ff"), m * 0.35)
        edge = m & ((np.abs(U - x0) < 0.0015) | (np.abs(U - x1) < 0.0015) | (np.abs(V - y0) < 0.0026) | (np.abs(V - y1) < 0.0026))
        img = over(img, rgb("#ffffff"), edge * 0.9)
        for k in range(4):
            yl = y0 + (y1 - y0) * (0.25 + 0.15 * k)
            ln = (U > x0 + 0.015) & (U < x0 + (x1 - x0) * (0.4 + 0.12 * ((k * 37) % 5))) & (np.abs(V - yl) < 0.004)
            img = over(img, rgb("#5b86b8"), ln * 0.6)
    # dots grid
    dots = (np.abs((xx % 40) - 20) < 1.5) & (np.abs((yy % 40) - 20) < 1.5)
    img = over(img, rgb("#ffffff"), dots * 0.25)
    return img


# =================================================================== Frutiger Aero
def sky_meadow():
    img = vgrad([(0, "#1f78e0"), (0.45, "#6cc0ff"), (0.62, "#d8f1ff"), (1, "#ffffff")])
    # 1.6.1: only a haze of cloud: the clouds drift by, drawn over it
    n = fbm(3, 3.0, 6)
    c = smooth(0.52, 0.72, n) * smooth(0.75, 0.15, V)
    img = over(img, rgb("#ffffff"), c * 0.25)
    img = add(img, rgb("#ffffff"), blob(W * 0.78, H * 0.18, 260) * 0.9)
    # sun rays
    ang = np.arctan2(yy - H * 0.18, xx - W * 0.78)
    rays = (0.5 + 0.5 * np.cos(ang * 18)) ** 6 * blob(W * 0.78, H * 0.18, 900, 1.2)
    img = add(img, rgb("#fffbe0"), rays * 0.18)
    # hills, back to front, glossy
    hills = [(0.66, 0.05, 1.3, 0.0, "#7ed957", "#3b9b2b"), (0.74, 0.06, 0.9, 1.7, "#5fd03a", "#24811e"), (0.84, 0.05, 1.6, 3.1, "#88e65a", "#2f9a25")]
    for base, amp, freq, ph, c0, c1 in hills:
        top = (base - amp * np.sin(U * np.pi * freq + ph) * (0.6 + 0.4 * np.sin(U * 5.3 + ph))) * H
        m = smooth(top - 1.5, top + 1.5, yy)
        dep = np.clip((yy - top) / (H * 0.25), 0, 1)
        col = lerp(rgb(c0), rgb(c1), dep)
        gloss = np.exp(-((yy - top - 18) / 14) ** 2) * 0.55
        col = col + gloss[..., None] * rgb("#f6ffe8")
        img = img * (1 - m[..., None]) + col * m[..., None]
    return img


def aero_bubbles():
    img = vgrad([(0, "#bff4ff"), (0.35, "#37c3e8"), (0.75, "#0a6aa8"), (1, "#053a6b")])
    # light rays from above
    ang = (xx - W * 0.4) / (yy + H * 0.3)
    rays = (0.5 + 0.5 * np.sin(ang * 22 + np.sin(ang * 5) * 2)) ** 4 * smooth(1.0, 0.0, V)
    img = add(img, rgb("#ffffff"), rays * 0.12)        # 1.6.1: softer: more light comes and goes over it
    caust = fbm(5, 8.0, 3)
    img = add(img, rgb("#d8ffff"), smooth(0.62, 0.8, caust) * smooth(0.6, 0.0, V) * 0.25)
    # 1.6.0: the top a little deeper, so the tabs' white stays readable on it
    img = over(img, rgb("#1688c0"), 0.5 * smooth(0.26, 0.0, V))
    rng = np.random.default_rng(21)
    for i in range(10):                    # 1.6.1: only small far ones, faint: the rest rise
        cx, cy, r = rng.uniform(0.0, 1.0) * W, rng.uniform(0.1, 1.0) * H, rng.uniform(8, 22)
        d = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2) / r
        if r < 30 and d.min() > 1:
            continue
        rim = smooth(0.7, 1.0, d) * smooth(1.03, 0.99, d)
        img = over(img, rgb("#e8ffff"), rim * 0.35 + smooth(1.0, 0.0, d) * 0.04)
        hl = smooth(0.4, 0.0, np.sqrt(((xx - (cx - r * 0.3)) / (r * 0.38)) ** 2 + ((yy - (cy - r * 0.42)) / (r * 0.2)) ** 2))
        img = add(img, (1, 1, 1), hl * 0.5)
        lo = smooth(0.35, 0.0, np.sqrt(((xx - (cx + r * 0.25)) / (r * 0.3)) ** 2 + ((yy - (cy + r * 0.5)) / (r * 0.12)) ** 2))
        img = add(img, rgb("#bff8ff"), lo * 0.35)
    return img


def aurora():
    img = vgrad([(0, "#02102a"), (0.5, "#06305a"), (1, "#021428")])
    n = fbm(9, 2.0, 4)
    for k, (yc, col, a) in enumerate(((0.42, "#36f0b0", 0.9), (0.5, "#1fb8ff", 0.8), (0.36, "#8cff7a", 0.5), (0.58, "#4a7bff", 0.6))):
        yline = yc * H + np.sin(U * 5.5 + k * 1.9) * H * 0.07 + (n - 0.5) * H * 0.18
        band = np.exp(-((yy - yline) / (H * (0.035 + 0.01 * k))) ** 2)
        curtain = np.exp(-np.clip(yline - yy, 0, None) / (H * 0.18)) * (yy < yline)
        streaks = 0.6 + 0.4 * np.sin(xx / W * 140 + n * 20)
        img = add(img, rgb(col), (band * 0.55 + curtain * 0.18 * streaks) * a * 0.25)   # 1.6.1: faint: the curtains are drawn moving
    rng = np.random.default_rng(31)
    for i in range(22):     # bokeh
        cx, cy, r = rng.uniform(0, 1) * W, rng.uniform(0, 1) * H, rng.uniform(8, 40)
        d = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2) / r
        img = add(img, rgb(rng.choice(["#7dffd6", "#7ac8ff", "#c9ffb0"])), smooth(1.0, 0.7, d) * rng.uniform(0.08, 0.25))
    stars = (np.random.default_rng(2).random((H, W)) > 0.9993) * smooth(0.6, 0.0, V)
    img = add(img, (1, 1, 1), stars * 0.8)
    return img


def glass_waves():
    img = vgrad([(0, "#d9fbff"), (0.4, "#7fe0f0"), (0.75, "#2fb59a"), (1, "#0f7d5c")])
    img = add(img, rgb("#ffffff"), blob(W * 0.25, H * 0.15, 650, 0.8) * 0.45)
    for k in range(0):                     # 1.6.1: the waves are drawn moving (ui.c ta_waves)
        yc = H * (0.42 + 0.09 * k)
        yl = yc + np.sin(U * (3.2 + k * 0.7) + k * 1.3) * H * 0.06 + np.sin(U * 9 + k) * H * 0.012
        th = H * (0.05 + 0.012 * k)
        m = smooth(yl - th, yl - th + 3, yy) * smooth(yl + th, yl + th - 3, yy)
        img = over(img, rgb("#ffffff"), m * (0.18 + 0.03 * k))
        edge = np.exp(-((yy - (yl - th)) / 2.2) ** 2)
        img = add(img, rgb("#ffffff"), edge * 0.65)
        sheen = np.exp(-((yy - (yl - th * 0.55)) / (th * 0.25)) ** 2) * m
        img = add(img, rgb("#ffffff"), sheen * 0.25)
    rng = np.random.default_rng(41)
    for i in range(18):
        cx, cy, r = rng.uniform(0, 1) * W, rng.uniform(0.0, 0.6) * H, rng.uniform(10, 45)
        d = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2) / r
        img = add(img, (1, 1, 1), smooth(1.0, 0.6, d) * rng.uniform(0.15, 0.35))
    img = sparkle(img, W * 0.25, H * 0.15, 120, (1, 1, 1), 0.7)
    return img


PICS = [
    ("Y2K - Liquid Chrome", liquid_chrome), ("Y2K - Cyber Grid", cyber_grid),
    ("Y2K - Holo Bubbles", holo_bubbles), ("Y2K - Tech Rings", tech_rings),
    ("Aero - Sky Meadow", sky_meadow), ("Aero - Bubbles", aero_bubbles),
    ("Aero - Aurora", aurora), ("Aero - Glass Waves", glass_waves),
]

if __name__ == "__main__":
    prev = sys.argv[sys.argv.index("--preview") + 1] if "--preview" in sys.argv else None
    only = [a for a in sys.argv[1:] if not a.startswith("--") and a != prev]
    for name, fn in PICS:
        if only and not any(o.lower() in name.lower() for o in only):
            continue
        finish(fn(), name, prev)

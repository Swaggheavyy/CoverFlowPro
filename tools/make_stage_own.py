#!/usr/bin/env python3
"""make_stage_own.py - 1.4.2: the Stage background, Cover Flow Pro's own.

Everything is generated here (no outside pictures): the same files, sizes
and layout tools/make_stage.py made from an art pack, so the app draws them
the same way. Needs numpy + Pillow.

  art/stage.jpg         1280x720 scene, brightness (tinted by the app): a
                        polished floor with a faint perspective grid, a double
                        arch of light standing on the horizon behind the
                        selected game, four light columns rising from floor
                        lights, all mirrored softly in the floor
  art/stage_rib.jpg     1024x904 light arcs: left | right sets (bodies on top,
                        white-hot cores below), sweeping up from the sides
  art/stage_glow.jpg    512x512 bloom: the scene (top), the arc sets (bottom)
  art/stage_fx.png/json 1024x1024 atlas: floor flare, horizon line, particles, mist
  art/stage_shapes.png  1024x896: (glass body, white-hot edges) of the
                        controller's four symbols, triangle, circle, cross
                        and square (row 0, 1.5.0) and four glass objects, a
                        game case, a ring, a gem and a cube (row 1)

usage: python3 tools/make_stage_own.py && python3 tools/make_stage.py --embed
"""
import json
import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
ART = os.path.join(ROOT, 'art')
W, H = 1280, 720
HY = H * 0.627                       # LY_HORIZON_Y
LIGHTS_X = (0.10, 0.28, 0.72, 0.90)  # floor lights (ui.c k_stage_lights)


def save_l(a, name, q=92):
    Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), 'L').save(os.path.join(ART, name), quality=q, optimize=True)


# ---- 1. the scene -------------------------------------------------------
def scene():
    y, x = np.mgrid[0:H, 0:W].astype(np.float32) + 0.5
    sky = y < HY
    out = np.zeros((H, W), np.float32)
    # sky: near black, a little lighter toward the horizon
    t = np.clip(y / HY, 0, 1)
    out += np.where(sky, 3.0 + 16.0 * t ** 2.2, 0.0)
    up = np.zeros((H, W), np.float32)            # everything above the floor (mirrored below)
    # the double arch, standing on the horizon behind the middle
    for rx, ry, k in ((W * 0.265, H * 0.355, 1.0), (W * 0.215, H * 0.300, 0.45)):
        e = np.sqrt(((x - W / 2) / rx) ** 2 + ((y - HY) / ry) ** 2)
        d = np.abs(e - 1.0) * min(rx, ry)
        a = k * (200.0 * np.exp(-(d / 1.5) ** 2) + 66.0 * np.exp(-(d / 9.0) ** 2) + 22.0 * np.exp(-(d / 38.0) ** 2))
        up += np.where(sky, a, 0.0)
    e = ((x - W / 2) / (W * 0.25)) ** 2 + ((y - HY) / (H * 0.33)) ** 2
    up += np.where(sky, 18.0 * np.exp(-1.6 * e), 0.0)          # a faint light inside
    # light columns from the floor lights
    for lx in LIGHTS_X:
        cx = W * lx
        dx = np.abs(x - cx)
        h = np.clip((HY - y) / (H * 0.55), 0, 1)
        col = (95.0 * np.exp(-(dx / 5.0) ** 2) + 38.0 * np.exp(-(dx / 26.0) ** 2)) * np.exp(-h * 3.2) * (1.0 - h)
        up += np.where(sky, col, 0.0)
        spot = 250.0 * np.exp(-((x - cx) ** 2 + ((y - HY) * 1.8) ** 2) / 9.0 ** 2) + 70.0 * np.exp(-((x - cx) ** 2 + ((y - HY) * 2.2) ** 2) / 34.0 ** 2)
        up += spot * (y < HY + 6)
    # the horizon line
    dy = np.abs(y - HY)
    taper = 0.55 + 0.45 * np.exp(-((x - W / 2) / (W * 0.45)) ** 2)
    up += (205.0 * np.exp(-(dy / 1.3) ** 2) + 55.0 * np.exp(-(dy / 7.0) ** 2)) * taper
    out += np.where(sky, up, 0.0)
    # the floor: dark, polished, a faint perspective grid
    fl = ~sky
    depth = np.clip((y - HY) / (H - HY), 0, 1)
    out += np.where(fl, 5.0 + 22.0 * np.exp(-(y - HY) / 28.0), 0.0)
    grid = np.zeros((H, W), np.float32)
    for k in range(-14, 15):                      # lines running to the middle of the horizon
        bx = W / 2 + k * 150.0
        sx = (bx - W / 2) / (H - HY)
        lx = W / 2 + sx * (y - HY)
        grid = np.maximum(grid, np.exp(-((x - lx) / (0.7 + 0.9 * depth)) ** 2))
    for n in range(1, 16):                        # lines across, closer toward the horizon
        ly = HY + 300.0 / (n + 0.7)
        if ly < H:
            grid = np.maximum(grid, np.exp(-((y - ly) / (0.6 + 1.2 * (ly - HY) / (H - HY))) ** 2))
    out += np.where(fl, 16.0 * grid * np.clip((y - HY) / (H * 0.07), 0, 1) * (0.6 + 0.4 * depth), 0.0)
    # the floor mirrors what stands above it: softened, fading with distance
    src = np.where(sky, up, 0.0)
    mir = np.zeros_like(src)
    rows = np.clip((2 * HY - y[:, 0]).astype(int), 0, H - 1)
    mir[:] = src[rows]
    im = Image.fromarray(np.clip(mir, 0, 255).astype(np.uint8), 'L')
    soft = np.asarray(im.resize((W // 2, H // 2), Image.LANCZOS).filter(ImageFilter.GaussianBlur(2.5)).resize((W, H), Image.LANCZOS)).astype(np.float32)
    vblur = np.asarray(Image.fromarray(soft.astype(np.uint8), 'L').filter(ImageFilter.BoxBlur(1))).astype(np.float32)
    out += np.where(fl, 0.34 * vblur * np.exp(-(y - HY) / (H * 0.22)), 0.0)
    # the floor lights' long reflections straight down
    for lx in LIGHTS_X:
        dx = np.abs(x - W * lx)
        out += np.where(fl, 70.0 * np.exp(-(dx / 4.0) ** 2) * np.exp(-(y - HY) / (H * 0.18)), 0.0)
    return np.clip(out, 0, 255)


# ---- 2. the light arcs ---------------------------------------------------
def arcs(side):
    """one set (side 0 left, 1 right) in screen pixels above the horizon:
    thin arcs of big circles sweeping up from the side, brighter in places"""
    sky = int(round(HY))
    y, x = np.mgrid[0:sky, 0:W].astype(np.float32) + 0.5
    body = np.zeros((sky, W), np.float32)
    hot = np.zeros((sky, W), np.float32)
    sets = [((-0.20, 1.30), (0.82, 0.90, 0.99, 1.10), (0.0, 1.7, 3.1, 4.4)),
            ((1.24, 1.38), (0.80, 0.89, 0.97, 1.07), (0.9, 2.4, 3.8, 5.6))]
    (cxf, cyf), radii, phases = sets[side]
    cx, cy = W * cxf, H * cyf
    ang = np.arctan2(x - cx, cy - y)              # 0 = straight up from the centre
    r = np.hypot(x - cx, y - cy)
    for i, (rf, ph) in enumerate(zip(radii, phases)):
        rad = H * rf
        d = np.abs(r - rad)
        along = 0.25 + 0.75 * np.exp(-((ang - (0.55 if side == 0 else -0.55) - 0.18 * math.sin(ph)) / (0.30 + 0.05 * i)) ** 2)
        along *= 0.55 + 0.45 * np.cos(ang * 9.0 + ph) ** 2
        k = 1.0 - 0.17 * i
        body += k * along * (190.0 * np.exp(-(d / 3.2) ** 2) + 78.0 * np.exp(-(d / 15.0) ** 2) + 24.0 * np.exp(-(d / 48.0) ** 2))
        if i < 2:
            hot += k * along ** 2 * 255.0 * np.exp(-(d / 1.1) ** 2)
    fade = np.clip((sky - y) / (H * 0.08), 0, 1) ** 1.5      # tips fade out well above the horizon
    top = np.clip(y / (H * 0.10), 0, 1)                       # and don't touch the top
    return np.clip(body * fade * top, 0, 255), np.clip(hot * fade * top, 0, 255)


def ribbons_and_glow(scene_px):
    sky = int(round(HY))
    out = np.zeros((904, 1024), np.float32)
    xs = np.arange(W) / W
    wl = np.clip((0.6 - xs) / 0.2, 0, 1)[None, :]
    wr = 1.0 - wl
    for side, (wgt, x0) in enumerate(((wl, 0.0), (wr, 0.4))):
        b, h = arcs(side)
        for k, m in enumerate((b, h)):
            part = (m * wgt)[:, int(x0 * W):int((x0 + 0.6) * W)]
            im = Image.fromarray(np.clip(part, 0, 255).astype(np.uint8), 'L').resize((512, 452), Image.LANCZOS)
            out[k * 452:(k + 1) * 452, side * 512:(side + 1) * 512] = np.asarray(im)
    save_l(out, 'stage_rib.jpg')

    def bloom(v, scale):
        b = 255.0 * np.clip((v - 105.0) / 150.0, 0, 1) ** 1.5
        im = Image.fromarray(b.astype(np.uint8), 'L')
        acc = np.zeros(b.shape, np.float32)
        for r, wt in ((6, 0.45), (18, 0.35), (48, 0.30)):
            acc += wt * np.asarray(im.filter(ImageFilter.GaussianBlur(r * scale))).astype(np.float32)
        return 255.0 * np.clip(acc / max(acc.max(), 1.0), 0, 1) ** 0.8
    glow = np.zeros((512, 512), np.float32)
    glow[:288] = np.asarray(Image.fromarray(bloom(scene_px, 1.0).astype(np.uint8)).resize((512, 288), Image.LANCZOS))
    ribs = np.maximum(out[:452], out[452:])
    for side in range(2):
        g = bloom(ribs[:, side * 512:(side + 1) * 512], 0.8)
        glow[288:, side * 256:(side + 1) * 256] = np.asarray(Image.fromarray(g.astype(np.uint8)).resize((256, 224), Image.LANCZOS))
    save_l(glow, 'stage_glow.jpg')


# ---- 3. the effects atlas (floor flare, horizon line, particles, mist) ----
def flare(w=256, h=80):
    x = (np.arange(w) - (w - 1) / 2.0)[None, :] / (w / 2.0)
    y = (np.arange(h) - (h - 1) / 2.0)[:, None] / (h / 2.0)
    core = np.exp(-(x / 0.10) ** 2 - (y / 0.22) ** 2)
    halo = 0.45 * np.exp(-(x / 0.30) ** 2 - (y / 0.55) ** 2)
    streak = 0.75 * np.exp(-(y / 0.06) ** 2) * np.clip(1.0 - np.abs(x), 0, 1) ** 1.6
    edge = np.clip(1.0 - np.maximum(np.abs(x), np.abs(y)), 0, 1) / 0.08
    return 255.0 * np.clip(core + halo + streak, 0, 1) * np.clip(edge, 0, 1)


def hline(w=256, h=44):
    x = (np.arange(w) - (w - 1) / 2.0)[None, :] / (w / 2.0)
    y = (np.arange(h) - (h - 1) / 2.0)[:, None] / (h / 2.0)
    along = np.clip(1.0 - np.abs(x), 0, 1) ** 0.8
    v = along * (np.exp(-(y / 0.07) ** 2) + 0.35 * np.exp(-(y / 0.30) ** 2))
    return 255.0 * np.clip(v, 0, 1) * np.clip((1.0 - np.abs(y)) / 0.15, 0, 1)


def dots():
    """8 small sparks (cells 0-7) and 5 soft glow dots (8-12), even and round"""
    out = np.zeros((64, 1024), np.float32)
    yy, xx = np.mgrid[0:64, 0:64].astype(np.float32) + 0.5
    d = np.hypot(xx - 32.0, yy - 32.0)
    for n in range(13):
        r, soft = (13.0 + 0.6 * (n % 4), 3.0) if n < 8 else (17.0 + 1.2 * (n - 8), 7.0)
        a = np.clip((r - d) / soft + 0.5, 0.0, 1.0)
        out[:, n * 64:(n + 1) * 64] = 255.0 * a * a * (3.0 - 2.0 * a)
    return out


def fog(w=1024, h=256, seed=11):
    rng = np.random.default_rng(seed)
    fy = np.fft.fftfreq(h)[:, None]
    fx = np.fft.fftfreq(w)[None, :] * 3.0
    f = np.sqrt(fx * fx + fy * fy)
    f[0, 0] = 1.0
    spec = np.fft.fft2(rng.standard_normal((h, w))) / f ** 1.8
    spec[np.sqrt(fx * fx + fy * fy) < 7.5 / w] = 0
    spec[0, 0] = 0
    spec *= np.exp(-(f / 0.06) ** 2)
    n = np.real(np.fft.ifft2(spec))
    n = (n - n.mean()) / n.std()
    d = np.clip((n + 1.1) / 3.4, 0, 1) ** 1.5
    yy = (np.arange(h) / (h - 1))[:, None]
    a = 255.0 * d * np.exp(-((yy - 0.55) / 0.22) ** 2)
    return 1.4 * 90.0 * np.tanh(a / 90.0)


def feather(v, px):
    h, w = v.shape
    yy, xx = np.mgrid[0:h, 0:w]
    e = np.minimum(np.minimum(xx, w - 1 - xx), np.minimum(yy, h - 1 - yy)).astype(np.float32)
    return v * np.clip(e / px, 0, 1)


def fx_atlas():
    AW = AH = 1024
    atlas = np.zeros((AH, AW), np.float32)
    rects = {}
    x = y = rowh = 0
    for name, v in (('glow', feather(flare(), 4)), ('line', feather(hline(), 4)), ('dots', dots()), ('mist', fog())):
        h, w = v.shape
        if x + w > AW:
            x = 0; y += rowh + 4; rowh = 0
        atlas[y:y + h, x:x + w] = v
        rects[name] = (x, y, w, h)
        x += w + 4
        rowh = max(rowh, h)
    assert y + rowh <= AH
    Image.fromarray(np.clip(atlas, 0, 255).astype(np.uint8), 'L').save(os.path.join(ART, 'stage_fx.png'), optimize=True)
    json.dump({'size': [AW, AH], 'rects': rects}, open(os.path.join(ART, 'stage_fx.json'), 'w'), indent=1)


# ---- 4. the glass objects -------------------------------------------------
def rot(yaw, pitch, roll):
    cy, sy, cp, sp, cr, sr = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    rx = np.array([[1, 0, 0], [0, cp, -sp], [0, sp, cp]])
    rz = np.array([[cr, -sr, 0], [sr, cr, 0], [0, 0, 1]])
    return rz @ rx @ ry


def box(sx, sy, sz):
    v = np.array([[x, y, z] for x in (-sx, sx) for y in (-sy, sy) for z in (-sz, sz)], np.float64)
    f = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    return v, f, None


def gem():
    n = 8
    v = [[0, -1.25, 0], [0, 0.85, 0]]
    for i in range(n):
        a = 2 * math.pi * i / n
        v.append([math.cos(a), -0.30, math.sin(a)])
    f = []
    for i in range(n):
        j = (i + 1) % n
        f.append((0, 2 + j, 2 + i))
        f.append((1, 2 + i, 2 + j))
    return np.array(v, np.float64), f, None


def torus(R=1.0, r=0.28, nu=56, nv=14):
    v = []
    for i in range(nu):
        a = 2 * math.pi * i / nu
        for j in range(nv):
            b = 2 * math.pi * j / nv
            v.append([(R + r * math.cos(b)) * math.cos(a), r * math.sin(b), (R + r * math.cos(b)) * math.sin(a)])
    f = []
    for i in range(nu):
        for j in range(nv):
            i2, j2 = (i + 1) % nu, (j + 1) % nv
            f.append((i * nv + j, i2 * nv + j, i2 * nv + j2, i * nv + j2))
    return np.array(v, np.float64), f, 'smooth'


def prism_ring(outer, inner, d):
    """a flat frame (outer and inner outline, same number of corners)
    extruded to +-d: the controller symbols' glass bars, with their normals"""
    n = len(outer)
    v = [[x, y, d] for x, y in outer] + [[x, y, d] for x, y in inner] + \
        [[x, y, -d] for x, y in outer] + [[x, y, -d] for x, y in inner]
    faces, normals = [], []
    for i in range(n):
        j = (i + 1) % n
        faces.append((i, j, n + j, n + i)); normals.append((0.0, 0.0, 1.0))
        faces.append((2 * n + i, 3 * n + i, 3 * n + j, 2 * n + j)); normals.append((0.0, 0.0, -1.0))
        for ring, sign in ((outer, 1.0), (inner, -1.0)):
            ax, ay = ring[i]; bx, by = ring[j]
            nx, ny = by - ay, -(bx - ax)
            mx, my = (ax + bx) / 2, (ay + by) / 2
            if (nx * mx + ny * my) * sign < 0:
                nx, ny = -nx, -ny
            ln = math.hypot(nx, ny) or 1.0
            o = 0 if ring is outer else n
            faces.append((o + i, o + j, 2 * n + o + j, 2 * n + o + i)); normals.append((nx / ln, ny / ln, 0.0))
    return np.array(v, np.float64), faces, 'normals', normals


def poly(r, k, a0):
    return [(r * math.cos(a0 + 2 * math.pi * i / k), r * math.sin(a0 + 2 * math.pi * i / k)) for i in range(k)]


def sym_triangle():
    return prism_ring(poly(1.0, 3, -math.pi / 2), poly(0.56, 3, -math.pi / 2), 0.15)


def sym_square():
    return prism_ring(poly(1.0, 4, math.pi / 4), poly(0.68, 4, math.pi / 4), 0.15)


def sym_cross():
    """two bars across each other, as one mesh"""
    vs, fs, ns = [], [], []
    for ang in (math.pi / 4, -math.pi / 4):
        v, f, _ = box(1.0, 0.16, 0.14)
        c, s = math.cos(ang), math.sin(ang)
        rz = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
        v = v @ rz.T
        base = len(vs)
        for face in f:
            q = v[list(face)]
            nn = np.cross(q[1] - q[0], q[2] - q[0])
            if np.dot(nn, q.mean(0)) < 0:
                nn = -nn
            fs.append(tuple(base + k for k in face)); ns.append(tuple(nn / np.linalg.norm(nn)))
        vs.extend(v.tolist())
    return np.array(vs, np.float64), fs, 'normals', ns


def case_mesh():
    """a game case: a slab with a window (the cover) set into its front"""
    v, f, _ = box(0.80, 1.0, 0.11)
    return v, f, 'case'


def render_object(mesh, R, S=1024, SH=896):
    """glass body (brightness) and white-hot edges, at 4x, as two L arrays"""
    v, faces, kind = mesh[:3]
    normals = mesh[3] if len(mesh) > 3 else None
    p = v @ R.T
    span = max(p[:, 0].max() - p[:, 0].min(), (p[:, 1].max() - p[:, 1].min()) * S / SH)
    sc = S * 0.86 / span
    cx, cy = (p[:, 0].max() + p[:, 0].min()) / 2, (p[:, 1].max() + p[:, 1].min()) / 2
    pts = np.stack([S / 2 + (p[:, 0] - cx) * sc, SH / 2 + (p[:, 1] - cy) * sc], 1)
    light = np.array([-0.45, -0.65, 0.62]); light /= np.linalg.norm(light)
    view = np.array([0.0, 0.0, 1.0])
    half = light + view; half /= np.linalg.norm(half)
    body = Image.new('L', (S, SH), 0)
    hot = Image.new('L', (S, SH), 0)
    db, dh = ImageDraw.Draw(body), ImageDraw.Draw(hot)
    info = []
    for fi, face in enumerate(faces):
        qo = v[list(face)]
        c = qo.mean(0)
        if normals is not None:                              # given (the symbols' frames aren't convex)
            n = np.array(normals[fi], np.float64)
        elif kind == 'smooth':                               # the ring: away from its core circle
            rc = np.array([c[0], 0.0, c[2]])
            rc = rc / max(np.linalg.norm(rc), 1e-9)
            n = c - rc
        else:                                                # convex: away from the middle
            n = np.cross(qo[1] - qo[0], qo[2] - qo[0])
            if np.dot(n, c) < 0:
                n = -n
        ln = np.linalg.norm(n)
        if ln == 0:
            continue
        n = R @ (n / ln)
        info.append((p[list(face)][:, 2].mean(), fi, n))
    info.sort(key=lambda z: z[0])                            # far to near (z toward the viewer: +)
    for _, fi, n in info:
        face = faces[fi]
        poly = [tuple(pts[k]) for k in face]
        front = n[2] > 0
        diff = max(0.0, float(np.dot(n, light)))
        fres = (1.0 - abs(n[2])) ** 2
        val = (34 + 70 * diff + 95 * fres) if front else 22 + 30 * fres
        db.polygon(poly, fill=int(min(255, val)))
        spec = max(0.0, float(np.dot(n, half))) ** 40
        if front and spec > 0.25 and kind != 'smooth':   # the ring's facets would show as bars
            dh.polygon(poly, fill=int(min(255, 255 * spec)))
    # edges: every edge of the hard objects (back ones dim, seen through the glass); the ring's outline
    if kind != 'smooth':
        edges = set()
        for face in faces:
            for a, b in zip(face, face[1:] + face[:1]):
                edges.add((min(a, b), max(a, b)))
        nf = {}
        for _, fi, n in info:
            for a, b in zip(faces[fi], faces[fi][1:] + faces[fi][:1]):
                nf.setdefault((min(a, b), max(a, b)), []).append(n[2] > 0)
        for e in edges:
            front = any(nf.get(e, [False]))
            dh.line([tuple(pts[e[0]]), tuple(pts[e[1]])], fill=255 if front else 105, width=9 if front else 5)
        if kind == 'case':                                   # the cover's window on the front face
            fz = max((z for z in info), key=lambda z: z[2][2])
            face = faces[fz[1]]
            q = pts[list(face)]
            c = q.mean(0)
            win = [tuple(c + (qq - c) * np.array([0.80, 0.86])) for qq in q]
            db.polygon(win, fill=26)
            dh.line(win + [win[0]], fill=170, width=5)
            spine = [tuple(q[0] + (q[1] - q[0]) * 0.0), tuple(q[0] + (q[3] - q[0]) * 0.11)]
    else:
        # the ring's silhouette: edges between faces facing the viewer and faces facing away
        nu = 56; nv = 14
        facing = {}
        for _, fi, n in info:
            facing[fi] = n[2] > 0
        for fi, face in enumerate(faces):
            i, j = divmod(fi, nv)
            for nb in (((i + 1) % nu) * nv + j, i * nv + (j + 1) % nv):
                if facing.get(fi) != facing.get(nb):
                    a = set(face) & set(faces[nb])
                    if len(a) == 2:
                        a = list(a)
                        dh.line([tuple(pts[a[0]]), tuple(pts[a[1]])], fill=235, width=7)
    body = body.filter(ImageFilter.GaussianBlur(2.0))
    hot = hot.filter(ImageFilter.GaussianBlur(1.4))
    return np.asarray(body).astype(np.float32), np.asarray(hot).astype(np.float32)


def shapes():
    CW, CH = 256, 224
    # column k: row 0 = the controller's symbols (1.5.0), row 1 = the glass objects
    views = [
        ((sym_triangle(), rot(0.42, -0.30, 0.0)), (case_mesh(), rot(0.55, -0.20, 0.10))),
        ((torus(0.88, 0.17), rot(0.30, 1.30, 0.0)), (torus(), rot(0.30, 1.05, 0.18))),
        ((sym_cross(), rot(-0.45, 0.30, 0.0)), (gem(), rot(0.30, 0.22, 0.05))),
        ((sym_square(), rot(0.50, 0.32, 0.10)), (box(0.75, 0.75, 0.75), rot(0.62, 0.52, 0.0))),
    ]
    out = np.zeros((CH * 4, CW * 4, 4), np.uint8)
    for k, pair in enumerate(views):
        for vi, (mesh, R) in enumerate(pair):
            b, h = render_object(mesh, R)
            for layer, (rgb, a) in enumerate(((np.clip(b * 1.1, 0, 255), np.clip(b * 1.6, 0, 255)), (np.full_like(h, 255.0), h))):
                im = Image.fromarray(np.dstack([rgb, rgb, rgb, a]).astype(np.uint8), 'RGBA')
                im = im.resize((CW - 4, CH - 4), Image.LANCZOS)
                cell = Image.new('RGBA', (CW, CH), (0, 0, 0, 0))
                cell.paste(im, (2, 2))
                row = vi * 2 + layer
                out[row * CH:(row + 1) * CH, k * CW:(k + 1) * CW] = np.asarray(cell)
    Image.fromarray(out, 'RGBA').save(os.path.join(ART, 'stage_shapes.png'), optimize=True)


if __name__ == '__main__':
    sc = scene()
    save_l(sc, 'stage.jpg')
    ribbons_and_glow(sc)
    fx_atlas()
    shapes()
    print('wrote art/stage.jpg, stage_rib.jpg, stage_glow.jpg, stage_fx.png (+ .json), stage_shapes.png')

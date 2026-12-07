#!/usr/bin/env python3
"""Generate src/core/icons_data.c: button icons drawn like a DualShock 3,
rendered at 2x and downsampled.

  0 cross    - black round button, blue X
  1 triangle - black round button, green outline triangle (optically lowered)
  2 circle   - black round button, red ring
  3 start    - black right-pointing arrow button, like the DualShock 3's START
  4..7 L1 R1 L2 R2 - black rounded shoulder buttons, white label
  8 select   - black flat rounded-rectangle button, like the DualShock 3's SELECT
  9 square   - black round button, pink outline square
  17 dpad-lr - 0.8.2: the D-pad's left / right buttons ("Change")
  10..16     - 0.8.0: Background thumbnails (Drift, Aurora, Fireflies, Ribbons,
               Halo, Twilight, Stage), gray: drawn tinted with the UI color.
               From art/bg_thumbs.png; rebuild that with
               `gen_icons.py --thumbs <preview dir>` after
               `SF_PREVIEW_THUMBS=1 ./build-host/preview <dir>` (see README).
Every button has the same near-black body and the same thin gray rim, so they
read as one family and stay visible on the dark UI.
Stored as planar R,G,B,A in one RLE stream (same codec as the fonts), with a
rect table (x, width) per icon; height is the atlas height. RGB is extended
under transparent pixels so bilinear filtering never produces dark fringes.
"""
import math
import os
import sys
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_font import rle, unrle  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = 64          # final badge size (px)
SS = 2            # supersampling factor
S = OUT * SS

BODY = (0x17, 0x17, 0x1A)       # button plastic
RIM = (0x5A, 0x5A, 0x63)        # thin edge so black buttons read on the dark bar
SYMBOL = {                       # DualShock 3 symbol colors
    "cross":    (0x7F, 0xB2, 0xF0),
    "triangle": (0x3C, 0xD0, 0xA0),
    "circle":   (0xF2, 0x5C, 0x6A),
    "square":   (0xE7, 0x8C, 0xC9),
}
BADGES = ["cross", "triangle", "circle", "start", "L1", "R1", "L2", "R2", "select", "square"]
SHOULDER_W = 104   # final px width of shoulder buttons (height = OUT)
START_W = 150      # final px width of the START pill
FONT_BOLD = "/usr/share/fonts/opentype/inter/Inter-Bold.otf"   # 1.4.0: Inter (was DejaVu Sans Bold)

def pill(label, width, font_frac):
    WS = width * SS
    pad = 2 * SS
    rim = round(S * 0.045)
    rgb = Image.new("RGB", (WS, S), RIM)
    d = ImageDraw.Draw(rgb)
    d.rounded_rectangle([pad + rim, pad + rim, WS - pad - 1 - rim, S - pad - 1 - rim],
                        radius=int(S * 0.30) - rim, fill=BODY)
    font = ImageFont.truetype(FONT_BOLD, int(S * font_frac))
    d.text((WS / 2, S / 2 + S * 0.01), label, font=font, fill=(255, 255, 255), anchor="mm")
    alpha = Image.new("L", (WS, S), 0)
    ImageDraw.Draw(alpha).rounded_rectangle([pad, pad, WS - pad - 1, S - pad - 1], radius=int(S * 0.30), fill=255)
    return rgb.resize((width, OUT), Image.LANCZOS), alpha.resize((width, OUT), Image.LANCZOS)

def rounded_tri(draw, pts, r, fill):
    """filled triangle with rounded corners of radius r (pts = outer shape)"""
    cx = sum(p[0] for p in pts) / 3.0
    cy = sum(p[1] for p in pts) / 3.0
    inner = []
    for (x, y) in pts:          # pull each corner toward the center by ~2r
        dx, dy = cx - x, cy - y
        d = math.hypot(dx, dy)
        inner.append((x + dx / d * 2.0 * r, y + dy / d * 2.0 * r))
    draw.polygon(inner, fill=fill)
    draw.line(inner + [inner[0]], fill=fill, width=int(2 * r), joint="curve")
    for (x, y) in inner:
        draw.ellipse([x - r, y - r, x + r, y + r], fill=fill)


def start_button():
    """DualShock 3 START: a small black right-pointing arrow-shaped button"""
    pad = 2 * SS
    rim = round(S * 0.045)
    outer = [(S * 0.20, pad + S * 0.06), (S * 0.20, S - pad - S * 0.06), (S - pad - S * 0.04, S * 0.5)]
    alpha = Image.new("L", (S, S), 0)
    rounded_tri(ImageDraw.Draw(alpha), outer, S * 0.08, 255)
    rgb = Image.new("RGB", (S, S), RIM)
    body = Image.new("L", (S, S), 0)
    rounded_tri(ImageDraw.Draw(body), outer, S * 0.08, 255)
    from PIL import ImageFilter
    body = body.filter(ImageFilter.MinFilter(2 * rim + 1))      # inset by the rim width
    rgb.paste(Image.new("RGB", (S, S), BODY), (0, 0), body)
    return rgb.resize((OUT, OUT), Image.LANCZOS), alpha.resize((OUT, OUT), Image.LANCZOS)


def select_button():
    """DualShock 3 SELECT: a small flat black rounded rectangle, wider than tall"""
    rim = round(S * 0.045)
    x0, x1, y0, y1 = S * 0.10, S * 0.90, S * 0.29, S * 0.71
    rad = (y1 - y0) * 0.42
    alpha = Image.new("L", (S, S), 0)
    ImageDraw.Draw(alpha).rounded_rectangle([x0, y0, x1, y1], radius=rad, fill=255)
    rgb = Image.new("RGB", (S, S), RIM)
    ImageDraw.Draw(rgb).rounded_rectangle([x0 + rim, y0 + rim, x1 - rim, y1 - rim], radius=rad - rim, fill=BODY)
    return rgb.resize((OUT, OUT), Image.LANCZOS), alpha.resize((OUT, OUT), Image.LANCZOS)


def dpad_lr():
    """0.8.2: the D-pad's left and right buttons (a black pill with two arrows): "<- -> Change" """
    WS = 96 * SS
    rim = round(S * 0.045)
    pad = 2 * SS
    alpha = Image.new("L", (WS, S), 0)
    ImageDraw.Draw(alpha).rounded_rectangle([pad, S * 0.16, WS - pad - 1, S * 0.84], radius=int(S * 0.22), fill=255)
    rgb = Image.new("RGB", (WS, S), RIM)
    d = ImageDraw.Draw(rgb)
    d.rounded_rectangle([pad + rim, S * 0.16 + rim, WS - pad - 1 - rim, S * 0.84 - rim], radius=int(S * 0.22) - rim, fill=BODY)
    c, h = S / 2, S * 0.17
    for sx, dirn in ((WS * 0.28, -1), (WS * 0.72, 1)):    # two filled arrowheads
        tip = sx + dirn * h * 0.9
        back = sx - dirn * h * 0.6
        d.polygon([(tip, c), (back, c - h), (back, c + h)], fill=(235, 236, 240))
    return rgb.resize((96, OUT), Image.LANCZOS), alpha.resize((96, OUT), Image.LANCZOS)


def glyph(kind):
    """1.4.1: white line symbols (tinted when drawn): 'globe' (the Web tab),
    'home' and 'power' (the settings drawer's round buttons). Drawn as
    distance fields at 8x and averaged down, so every edge is anti-aliased
    and the lines join cleanly (they were drawn from separate lines and
    boxes at run time: jagged, the house too tall)."""
    import numpy as np
    K = 8
    N = OUT * K
    t = (np.arange(N) + 0.5) / N
    X, Y = np.meshgrid(t, t)
    def seg(ax, ay, bx, by):
        dx, dy = bx - ax, by - ay
        h = np.clip(((X - ax) * dx + (Y - ay) * dy) / (dx * dx + dy * dy), 0.0, 1.0)
        return np.hypot(X - ax - h * dx, Y - ay - h * dy)
    def poly(pts):
        d = None
        for (ax, ay), (bx, by) in zip(pts, pts[1:]):
            e = seg(ax, ay, bx, by)
            d = e if d is None else np.minimum(d, e)
        return d
    def ellipse(cx, cy, rx, ry, n=360):
        a = np.linspace(0.0, 2.0 * math.pi, n + 1)
        return poly(list(zip(cx + rx * np.cos(a), cy + ry * np.sin(a))))
    def arc(cx, cy, r, a0, a1):
        # angles in degrees, 0 = up, clockwise; the arc runs from a0 to a1
        ang = (np.degrees(np.arctan2(X - cx, -(Y - cy))) + 360.0) % 360.0
        span = (a1 - a0) % 360.0
        inside = ((ang - a0) % 360.0) <= span
        d = np.abs(np.hypot(X - cx, Y - cy) - r)
        ends = []
        for a in (a0, a1):
            px, py = cx + r * math.sin(math.radians(a)), cy - r * math.cos(math.radians(a))
            ends.append(np.hypot(X - px, Y - py))
        return np.where(inside, d, np.minimum(ends[0], ends[1]))
    if kind == "globe":
        sw, R = 0.066, 0.435
        d = np.abs(np.hypot(X - 0.5, Y - 0.5) - R)                       # the rim
        inner = np.minimum(ellipse(0.5, 0.5, R * 0.46, R),                 # a meridian
                           seg(0.5, 0.5 - R, 0.5, 0.5 + R))                # the middle one
        inner = np.minimum(inner, seg(0.5 - R, 0.5, 0.5 + R, 0.5))         # the equator
        for yy in (0.5 - R * 0.52, 0.5 + R * 0.52):                        # two parallels
            hw = math.sqrt(R * R - (yy - 0.5) ** 2)
            inner = np.minimum(inner, seg(0.5 - hw, yy, 0.5 + hw, yy))
        inner = np.where(np.hypot(X - 0.5, Y - 0.5) <= R, inner, 9.0)    # inside the rim only
        d = np.minimum(d, inner)
    elif kind == "home":
        sw = 0.074
        d = poly([(0.15, 0.50), (0.50, 0.165), (0.85, 0.50)])              # the roof
        d = np.minimum(d, poly([(0.265, 0.39), (0.265, 0.835), (0.735, 0.835), (0.735, 0.39)]))
        d = np.minimum(d, poly([(0.43, 0.835), (0.43, 0.64), (0.57, 0.64), (0.57, 0.835)]))   # the door
    elif kind == "star":                                               # 1.5.0: Favorites, a filled star
        pts = []
        for i in range(10):
            a = -math.pi / 2 + i * math.pi / 5
            r = 0.44 if i % 2 == 0 else 0.185
            pts.append((0.5 + r * math.cos(a), 0.53 + r * math.sin(a)))
        inside = np.zeros_like(X, dtype=bool)
        for i in range(10):                                            # even-odd fill of the outline
            (ax, ay), (bx, by) = pts[i], pts[(i + 1) % 10]
            cond = ((ay > Y) != (by > Y)) & (X < (bx - ax) * (Y - ay) / (by - ay + 1e-12) + ax)
            inside ^= cond
        d = poly(pts + [pts[0]])
        sw = 0.05
        d = np.where(inside, 0.0, d)
    elif kind == "search":                                             # 1.5.0: Search, a magnifier
        sw = 0.085
        d = np.minimum(np.abs(np.hypot(X - 0.43, Y - 0.43) - 0.235), seg(0.605, 0.605, 0.82, 0.82))
    else:  # power
        sw = 0.078
        d = np.minimum(arc(0.5, 0.545, 0.305, 38.0, 322.0), seg(0.5, 0.16, 0.5, 0.50))
    px = 1.0 / N                                         # one supersample in glyph units
    cov = np.clip((sw * 0.5 - d) / px + 0.5, 0.0, 1.0)
    cov = cov.reshape(OUT, K, OUT, K).mean(axis=(1, 3))
    a = Image.fromarray((cov * 255.0 + 0.5).astype("uint8"), "L")
    rgb = Image.new("RGB", (OUT, OUT), (255, 255, 255))
    return rgb, a


def badge(kind):
    pad = 2 * SS
    stroke = round(S * 0.085)
    rim = round(S * 0.045)
    rgb = Image.new("RGB", (S, S), RIM)
    d = ImageDraw.Draw(rgb)
    d.ellipse([pad + rim, pad + rim, S - pad - 1 - rim, S - pad - 1 - rim], fill=BODY)
    white = SYMBOL[kind]
    c = S / 2
    if kind == "cross":
        k = S * 0.20
        for a, b in (((c - k, c - k), (c + k, c + k)), ((c - k, c + k), (c + k, c - k))):
            d.line([a, b], fill=white, width=stroke)
        for p in ((c - k, c - k), (c + k, c + k), (c - k, c + k), (c + k, c - k)):
            r = stroke / 2
            d.ellipse([p[0] - r, p[1] - r, p[0] + r, p[1] + r], fill=white)
    elif kind == "triangle":
        R = S * 0.235                   # circumradius
        cy = c + S * 0.035              # optical correction: sit a little low
        pts = [(c + R * math.sin(a), cy - R * math.cos(a)) for a in (0, 2 * math.pi / 3, 4 * math.pi / 3)]
        d.line(pts + [pts[0]], fill=white, width=stroke, joint="curve")
        for p in pts:
            r = stroke / 2
            d.ellipse([p[0] - r, p[1] - r, p[0] + r, p[1] + r], fill=white)
    elif kind == "circle":
        r = S * 0.215
        d.ellipse([c - r, c - r, c + r, c + r], outline=white, width=stroke)
    elif kind == "square":
        k = S * 0.185
        d.rounded_rectangle([c - k, c - k, c + k, c + k], radius=stroke * 0.55, outline=white, width=stroke)
    alpha = Image.new("L", (S, S), 0)
    ImageDraw.Draw(alpha).ellipse([pad, pad, S - pad - 1, S - pad - 1], fill=255)
    rgb = rgb.resize((OUT, OUT), Image.LANCZOS)
    alpha = alpha.resize((OUT, OUT), Image.LANCZOS)
    return rgb, alpha

THUMB_BGS = [0, 2, 3, 4, 5, 6, 7]      # BG_* ids, in icon order (no BG_CUSTOM)
THUMB_W = 114                          # 16:9 at the atlas height


def make_thumbs(prev_dir):
    """the thumbnail strip from the preview's thumb_<bg>.ppm renders: gray, levels stretched"""
    import numpy as np
    strip = Image.new("RGBA", (THUMB_W * len(THUMB_BGS), OUT), (0, 0, 0, 255))
    for i, b in enumerate(THUMB_BGS):
        im = Image.open(os.path.join(prev_dir, "thumb_%d.ppm" % b)).convert("L")
        im = im.resize((THUMB_W * 4, OUT * 4), Image.LANCZOS).resize((THUMB_W, OUT), Image.LANCZOS)
        a = np.asarray(im).astype(np.float32)
        lo, hi = np.percentile(a, 2), np.percentile(a, 99.5)
        a = np.clip((a - lo) / max(8.0, hi - lo), 0, 1) ** 0.85 * 235 + 12
        g = Image.fromarray(a.astype(np.uint8), "L")
        strip.paste(Image.merge("RGBA", (g, g, g, Image.new("L", g.size, 255))), (i * THUMB_W, 0))
    strip.save(os.path.join(ROOT, "art", "bg_thumbs.png"))
    print("wrote art/bg_thumbs.png")


def thumbs():
    p = os.path.join(ROOT, "art", "bg_thumbs.png")
    if not os.path.exists(p):
        return []
    s = Image.open(p).convert("RGBA")
    out = []
    for i in range(len(THUMB_BGS)):
        t = s.crop((i * THUMB_W, 0, (i + 1) * THUMB_W, OUT))
        # rounded corners
        m = Image.new("L", (THUMB_W * SS, OUT * SS), 0)
        ImageDraw.Draw(m).rounded_rectangle([0, 0, THUMB_W * SS - 1, OUT * SS - 1], radius=9 * SS, fill=255)
        m = m.resize((THUMB_W, OUT), Image.LANCZOS)
        out.append((t.convert("RGB"), m))
    return out


def make_images(tabs_dir, cases_dir):
    """the built-in console tab images (0.8.4) and case images (0.8.5): the PNG
    files themselves, ps1/ps2/ps3.png from each folder, decoded on the PS3
    like files in its tabs / cases folders (which still replace them) ->
    src/core/images_data.c"""
    names = ["ps1", "ps2", "ps3"]
    L = ["/* images_data.c - GENERATED by tools/gen_icons.py --images from ps1/ps2/ps3.png. Do not edit.",
         " * The built-in console tab and case images (files in /dev_hdd0/tmp/coverflowpro/tabs/ and",
         " * /dev_hdd0/tmp/coverflowpro/cases/ replace them). */",
         ""]
    for kind, folder in (("tab", tabs_dir), ("case", cases_dir)):
        sizes = []
        for n in names:
            data = open(os.path.join(folder, n + ".png"), "rb").read()
            if data[:8] != b"\x89PNG\r\n\x1a\n":
                raise SystemExit(os.path.join(folder, n + ".png") + " is not a PNG")
            sizes.append(len(data))
            L.append("static const unsigned char k_%s_%s[%d] = {" % (kind, n, len(data)))
            for i in range(0, len(data), 24):
                L.append("  " + ",".join(str(b) for b in data[i:i + 24]) + ",")
            L.append("};")
        L.append("const unsigned char *const g_%s_png[3] = { k_%s_ps1, k_%s_ps2, k_%s_ps3 };" % (kind, kind, kind, kind))
        L.append("const unsigned int g_%s_png_size[3] = { %s };" % (kind, ", ".join(str(v) for v in sizes)))
        print(kind, sizes)
    with open(os.path.join(ROOT, "src", "core", "images_data.c"), "w") as f:
        f.write("\n".join(L) + "\n")
    print("wrote src/core/images_data.c")


def main():
    if len(sys.argv) > 3 and sys.argv[1] == "--images":
        make_images(sys.argv[2], sys.argv[3])
        return
    if len(sys.argv) > 2 and sys.argv[1] == "--thumbs":
        make_thumbs(sys.argv[2])
    imgs = []
    for kind in BADGES:
        if kind == "start":
            imgs.append(start_button())
        elif kind == "select":
            imgs.append(select_button())
        elif kind[0] in "LR":
            imgs.append(pill(kind, SHOULDER_W, 0.42))
        else:
            imgs.append(badge(kind))
    imgs += thumbs()
    imgs.append(dpad_lr())       # 17: after the thumbnails (their numbers stay)
    for g in ("globe", "home", "power", "star", "search"):   # 18..20 (1.4.1), 21..22 (1.5.0): white symbols, drawn tinted
        imgs.append(glyph(g))
    gap = 1                      # 1.5.0: was 2 (the atlas stays 2048 wide with two more symbols)
    total = sum(im[0].size[0] + gap for im in imgs)
    W = 1
    while W < total:
        W *= 2
    H = OUT
    rgb_all = Image.new("RGB", (W, H), RIM)
    a_all = Image.new("L", (W, H), 0)
    rects = []
    x = 0
    for rgb, a in imgs:
        rgb_all.paste(rgb, (x, 0))
        a_all.paste(a, (x, 0))
        rects.append((x, rgb.size[0]))
        x += rgb.size[0] + gap
    r, g, b = rgb_all.split()
    planar = r.tobytes() + g.tobytes() + b.tobytes() + a_all.tobytes()
    comp = rle(planar)
    assert unrle(comp, len(planar)) == planar
    preview = rgb_all.convert("RGBA")
    preview.putalpha(a_all)
    preview.save(os.path.join(ROOT, "tools", "atlas_icons.png"))
    L = ["/* GENERATED by tools/gen_icons.py - do not edit. */",
         '#include "icons.h"', "",
         "static const unsigned char icons_rle[%d] = {" % len(comp)]
    for i in range(0, len(comp), 24):
        L.append("  " + ",".join(str(x) for x in comp[i:i + 24]) + ",")
    L.append("};")
    L.append("static const IconRect icons_rects[%d] = {" % len(rects))
    for x0, w in rects:
        L.append("  {%d, %d}," % (x0, w))
    L.append("};")
    L.append("const IconAtlas g_icons = { %d, %d, %d, icons_rects, icons_rle, %d };" % (W, H, len(imgs), len(comp)))
    with open(os.path.join(ROOT, "src", "core", "icons_data.c"), "w") as f:
        f.write("\n".join(L) + "\n")
    print("icons: %dx%d, rle %d bytes (raw %d)" % (W, H, len(comp), len(planar)))

if __name__ == "__main__":
    main()

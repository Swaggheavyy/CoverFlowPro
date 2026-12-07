"""Cover Flow Pro - ICON0.PNG (320x176), 1.3.1: flat and minimal, in the PS3
XMB's own glass style: white see-through glass shapes on a TRANSPARENT
background, no outlines, no shadow. Three game cases in cover-flow
perspective; the cover-flow mark is pressed into the front case as darker
frosted glass. Drawn at 4x, downsampled with premultiplied alpha."""
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

SS = 4
W, H = 320, 176


def glass(w, h, a_top, a_bot, r):
    """a flat glass pane: white, more see-through towards the bottom, a soft
    gloss band near the top and a fine bright rim"""
    t = np.linspace(0, 1, h)[:, None]
    alpha = (a_top + (a_bot - a_top) * t) * np.ones((1, w))
    rgb = np.full((h, w, 3), 255.0)
    # the gloss: a little more opaque in the upper third
    gloss = np.clip(1.0 - np.abs(t - 0.16) / 0.16, 0, 1) * 22.0
    alpha = np.clip(alpha + gloss, 0, 255)
    img = Image.fromarray(np.dstack([rgb, alpha]).astype(np.uint8), "RGBA")
    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, w - 1, h - 1], r, fill=255)
    rim = Image.new("L", (w, h), 0)
    ImageDraw.Draw(rim).rounded_rectangle([0, 0, w - 1, h - 1], r, outline=255, width=max(2, w // 90))
    a = np.array(img.getchannel("A"), np.float32)
    a = np.maximum(a, np.array(rim, np.float32) * (a_top + 25) / 255.0)
    a = a * (np.array(mask, np.float32) / 255.0)
    img.putalpha(Image.fromarray(a.clip(0, 255).astype(np.uint8), "L"))
    return img


def quad_coeffs(dst, w, h):
    src = [(0, 0), (w, 0), (w, h), (0, h)]
    A, B = [], []
    for (x, y), (u, v) in zip(dst, src):
        A.append([x, y, 1, 0, 0, 0, -u * x, -u * y]); B.append(u)
        A.append([0, 0, 0, x, y, 1, -v * x, -v * y]); B.append(v)
    return np.linalg.solve(np.array(A, float), np.array(B, float)).tolist()


def paste_quad(canvas, tile, quad):
    warped = tile.transform(canvas.size, Image.PERSPECTIVE, quad_coeffs(quad, *tile.size), Image.BICUBIC)
    canvas.alpha_composite(warped)


def emboss(face):
    """the cover-flow mark as darker frosted glass, pressed in: a grey see-through
    fill, a darker upper edge and a light lower edge (lit from above)"""
    w, h = face.size
    cx, cy, cw, ch = w * 0.5, h * 0.52, w * 0.24, h * 0.30
    shapes = [
        [(cx - cw * 1.42, cy - ch * 0.36), (cx - cw * 0.70, cy - ch * 0.47), (cx - cw * 0.70, cy + ch * 0.47), (cx - cw * 1.42, cy + ch * 0.36)],
        [(cx + cw * 0.70, cy - ch * 0.47), (cx + cw * 1.42, cy - ch * 0.36), (cx + cw * 1.42, cy + ch * 0.36), (cx + cw * 0.70, cy + ch * 0.47)],
        [(cx - cw * 0.55, cy - ch * 0.5), (cx + cw * 0.55, cy - ch * 0.5), (cx + cw * 0.55, cy + ch * 0.5), (cx - cw * 0.55, cy + ch * 0.5)],
    ]
    off = max(2, int(w * 0.012))
    lit = Image.new("RGBA", face.size, (0, 0, 0, 0))
    shade = Image.new("RGBA", face.size, (0, 0, 0, 0))
    fill = Image.new("RGBA", face.size, (0, 0, 0, 0))
    for s in shapes:
        ImageDraw.Draw(lit).polygon([(x, y + off) for x, y in s], fill=(255, 255, 255, 210))
        ImageDraw.Draw(shade).polygon([(x, y - off * 0.6) for x, y in s], fill=(20, 24, 32, 150))
        ImageDraw.Draw(fill).polygon(s, fill=(58, 64, 76, 255))
    face.alpha_composite(lit)
    face.alpha_composite(shade)
    # the pressed-in area: darker and more see-through than the pane around it
    fa = np.array(face, np.float32)
    m = np.array(fill.getchannel("A"), np.float32)[..., None] / 255.0
    darker = fa.copy()
    darker[..., :3] = fa[..., :3] * 0.30 + np.array([58, 64, 76], np.float32) * 0.70
    darker[..., 3] = fa[..., 3] * 0.62
    out = fa * (1 - m) + darker * m
    return Image.fromarray(out.clip(0, 255).astype(np.uint8), "RGBA")


def make_icon(out):
    cw4, ch4 = W * SS, H * SS
    canvas = Image.new("RGBA", (cw4, ch4), (0, 0, 0, 0))
    cx, base = cw4 / 2, ch4 * 0.90
    fh = int(ch4 * 0.80)
    fw = int(fh * 0.80)
    r = int(fw * 0.07)
    side = glass(fw, fh, 150, 95, r)
    for sgn in (-1, 1):
        near_h, far_h = fh * 0.84, fh * 0.66
        x_in = cx + sgn * fw * 0.56
        x_out = x_in + sgn * fw * 0.46
        yb_in, yb_out = base - fh * 0.08, base - fh * 0.17
        if sgn < 0:
            q = [(x_out, yb_out - far_h), (x_in, yb_in - near_h), (x_in, yb_in), (x_out, yb_out)]
        else:
            q = [(x_in, yb_in - near_h), (x_out, yb_out - far_h), (x_out, yb_out), (x_in, yb_in)]
        paste_quad(canvas, side, q)
    front = emboss(glass(fw, fh, 235, 190, r))
    canvas.alpha_composite(front, (int(cx - fw / 2), int(base - fh)))
    small = canvas.convert("RGBa").resize((W, H), Image.LANCZOS).convert("RGBA")
    small.save(out, optimize=True)
    return small


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "ICON0.PNG"
    make_icon(out)
    print("wrote", out)

/* draw.h - anti-aliased shapes and text built on render.h primitives.
 * Distances called "r", "thick", "em" are in VERTICAL logical units; the
 * horizontal extent is divided by the pixel aspect so circles stay round on
 * any screen mapping (PS3 Tiny3D uses an 848x512 virtual space stretched to
 * 16:9 or 4:3). */
#ifndef SF_DRAW_H
#define SF_DRAW_H

#include <stddef.h>
#include <stdint.h>
#include "font.h"

typedef struct {
    float W, H;   /* logical size */
    float pa;     /* pixel aspect: physical width of 1 logical x unit / physical height of 1 logical y unit */
    float px;     /* physical pixels per logical y unit (for 1px AA feathering) */
} Screen;

enum { ALIGN_LEFT = 0, ALIGN_CENTER = 1, ALIGN_RIGHT = 2 };

void d_set_screen(const Screen *s);
const Screen *d_screen(void);

/* Convert a vertical-unit length to logical x units. */
float d_xu(float v);

void d_rect(float x, float y, float w, float h, uint32_t col);
void d_rect_grad(float x, float y, float w, float h, uint32_t top, uint32_t bot);
/* Horizontal gradient: left color -> right color. */
void d_rect_hgrad(float x, float y, float w, float h, uint32_t left, uint32_t right);
void d_rrect(float x, float y, float w, float h, float r, uint32_t col);
void d_rrect_grad(float x, float y, float w, float h, float r, uint32_t top, uint32_t bot);
void d_rrect_stroke(float x, float y, float w, float h, float r, float thick, uint32_t col);
/* Soft glow around a rounded rect: alpha col at the edge falling to 0 at `spread` outside. */
void d_rrect_glow(float x, float y, float w, float h, float r, float spread, uint32_t col);
void d_rrect_shadow(float x, float y, float w, float h, float r, float spread, uint32_t col);   /* 1.6.4 */
void d_disc(float cx, float cy, float r, uint32_t col);
/* Soft radial blob: col in the middle fading to transparent at r. */
void d_blob(float cx, float cy, float r, uint32_t col);
/* Soft ellipse: rx is a physical (not logical) radius like r in d_blob. */
void d_blob_ellipse(float cx, float cy, float rx, float ry, uint32_t col);
/* Arc stroke from angle a0 to a1 (radians, 0 = up, clockwise). */
void d_arc(float cx, float cy, float r, float thick, float a0, float a1, uint32_t col);
void d_line(float x0, float y0, float x1, float y1, float thick, uint32_t col);

/* Text. y is the vertical CENTER of capital letters. em = font size.
 * Returns the advance width in logical x units. */
float d_text(const Font *f, float x, float y, float em, uint32_t col, const char *s, int align);
float d_text_width(const Font *f, float em, const char *s);
/* 1.3.0: the first n bytes of s (the Web tab's reader draws lines in pieces) */
float d_text_n(const Font *f, float x, float y, float em, uint32_t col, const char *s, size_t n);
float d_text_width_n(const Font *f, float em, const char *s, size_t n);
/* Draw text truncated with an ellipsis to fit maxw. Returns drawn width. */
float d_text_fit(const Font *f, float x, float y, float em, uint32_t col, const char *s, int align, float maxw);
/* Left-aligned text starting at x, shown only between x0 and x1: glyphs fade
 * out over `fade` at both edges (a marquee without a clip rectangle). */
void d_text_window(const Font *f, float x, float y, float em, uint32_t col, const char *s,
                   float x0, float x1, float fade);
/* Word-wrapped, centered block around (cx, cy). Up to maxlines lines. */
void d_text_box(const Font *f, float cx, float cy, float maxw, float em, int maxlines, uint32_t col, const char *s);

/* Pre-rendered button badge (icons.h ICON_*), size = badge HEIGHT in
 * vertical units (shoulder badges are wider, see icons_aspect). tint multiplies the badge (use 0xFFFFFFFF, or alpha). */
void d_badge(int icon, float cx, float cy, float size, uint32_t tint);

/* Whole-texture quad. */
void d_image(int tex, float x, float y, float w, float h, uint32_t tint);
/* 1.4.0: an icon's u range in the icon atlas (TEX_ICONS); 0 = it exists */
int  d_badge_uv(int icon, float *u0, float *u1);
/* 1.4.0: a texture turned like a cover-flow case (left / right edges given) */
void d_tex_tilt(int tex, float u0, float u1, float v0, float v1,
                float xl, float yl0, float yl1, float xr, float yr0, float yr1, uint32_t tint);
/* Part of a texture (v0..v1 down the quad; v0 > v1 flips it) with a
 * top-to-bottom tint gradient. */
/* Rotated sub-image: cell u0..u1 of the texture, centered at (cx, cy), size
 * w x h physical units (h vertical), angle in radians. */
void d_image_rot(int tex, float cx, float cy, float w, float h, float angle, float u0, float u1, float v0, float v1, uint32_t tint);
void d_image_v(int tex, float x, float y, float w, float h, float v0, float v1, uint32_t top, uint32_t bot);

/* Fill TEX_BLOB / TEX_DISC alpha data (size x size) into buf. */
#define D_SHAPE_TEX 128
void d_gen_blob_alpha(unsigned char *buf, int size);
void d_gen_disc_alpha(unsigned char *buf, int size);
/* 1.5.0: a thin ring at the disc's edge (glass rims), width in texels */
void d_gen_ring_alpha(unsigned char *buf, int size, float width);
/* 1.5.0: a rounded rectangle filled with four row colours: the top edge, the
 * end of the top corners, the start of the bottom corners and the bottom
 * edge (a pill's are its top, middle, middle, bottom) */
void d_rrect_rows(float x, float y, float w, float h, float r, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3);
/* 1.5.0: its outline, about a pixel wide, sharp at any size, in the same four colours */
void d_rrect_rim(float x, float y, float w, float h, float r, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3);
/* 1.5.0: liquid glass: fill (a little lighter at the top), a gloss down its
 * upper part and a thin rim of light, bright along the top, a glint along the
 * bottom; lit scales the light (0 = the plain fill) */
void d_glass(float x, float y, float w, float h, float r, uint32_t fill, float al, float lit);
/* 1.5.0: a textured quad drawn in perspective: its left edge from (xl, yl0)
 * to (xl, yl1) at depth scale sl, its right edge (xr, yr0..yr1) at sr; the
 * texture follows the true perspective (strips placed by depth). */
/* 1.5.2: text down a quad in perspective (a case's spine; see draw.c) */
void d_text_down(const Font *f, const float q[8], float k, float cap_k, float t0, float t1, uint32_t col, const char *s);
/* 1.5.2: d_tex_persp's edge fades on / off (off under a panel: cheaper) */
void d_set_persp_aa(int on);
/* 1.5.1: a filled convex polygon (3..8 corners), its edges anti-aliased */
void d_poly(const float *px, const float *py, int n, uint32_t col);
void d_tex_persp(int tex, float u0, float u1, float v0, float v1, float xl, float yl0, float yl1, float sl,
                 float xr, float yr0, float yr1, float sr, uint32_t top, uint32_t bot);

#endif

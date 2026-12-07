/* spines.c - 1.5.1, 1.5.3: paint the case sides (see spines.h).
 *
 * Each side is SPINE_W x SPINE_H texels: across = the case's thickness, down
 * = its height. 1.5.3: models of the real cases, not flat strips:
 *   - corners rounded like the cases' (an ellipse in texels, so it is round
 *     on the case: a texel across is a little longer than one down)
 *   - plastic: a little darker at both rounded edges, a bright rim along
 *     each, a light streak a quarter of the way in (the light: upper left)
 *   PS1  a jewel case's hinge: black, the two hinge knuckles at its ends
 *   PS2  a black DVD case: the "PlayStation 2" header at the top under a
 *        thin line, black below
 *   PS3  a Blu-ray case (1.5.5: from photos of a real one): clear, a little
 *        frosted plastic, see-through at the top (SPINE_PS3_TOP: the clear
 *        cap, a seam down its middle, the sleeve's edge over the insert) and
 *        the bottom (SPINE_PS3_BOT); inside, the paper: the black band with
 *        "PS3" down it, a thin red line under it, then see-through (the
 *        game's own colour is drawn under it)
 *   EDGE, EDGE_PS3, EDGE_PS1: the opening edges (and backs); SHADE: a
 *   cover's own colour round its side (Game Cases off).
 *   PS3_CASE (1.5.4): the Blu-ray case's spine over a game's own printed one
 *   (cut from its cover scan): clear at the ends, a thin sheen over the paper.
 * 1.5.4: no rounded corners here any more: the case model (ui.c) rounds the
 * case, and a side's texture goes on round its corners. */
#include "spines.h"
#include "font.h"   /* sf_rle_decode */
#include <math.h>
#include <stddef.h>

static float clampf01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

/* across a side: darker at both rounded edges, a streak of light a quarter in */
static float shade_k(int x, int w)
{
    float u = ((float)x + 0.5f) / (float)w, edge = u < 1.0f - u ? u : 1.0f - u, d = (u - 0.26f) / 0.05f, d2 = (u - 0.33f) / 0.12f;
    float e = edge / 0.16f;
    if (e > 1.0f) e = 1.0f;
    return 0.60f + 0.40f * powf(e, 0.7f) + 0.16f * expf(-d * d) + 0.06f * expf(-d2 * d2);
}

static unsigned char ch(float v) { return (unsigned char)(v <= 0.0f ? 0 : v >= 255.0f ? 255 : (int)(v + 0.5f)); }

/* a PS3 case's clear plastic. 1.6.2: the front picture's own (images_data.c
 * k_case_ps3: its clear strip at the top is grey 128 at 57%, its frame 128
 * at 73%); it was whitish and half as dark (1.5.5), so over a bright
 * background the spine's clear cap and the opening edge came out lighter
 * than the front's strip */
static void ps3_clear(float k, int rim, float *r, float *g, float *b, float *a)
{
    *r = *g = *b = 140.0f * k + 26.0f * (float)rim;
    *a = 255.0f * (rim ? 0.80f : 0.57f);
}

/* the ends of a PS3 spine: the clear cap and foot, the seam down the cap's
 * middle, the sleeve's edge just over and under the insert */
static void ps3_ends(int sx, int y, int w, int mt, int mb, float k, int rim, float *r, float *g, float *b, float *a)
{
    ps3_clear(k, rim, r, g, b, a);
    if (y < mt && y < mt / 3 && (sx == w / 2 - 1 || sx == w / 2)) { *r *= 0.62f; *g *= 0.62f; *b *= 0.64f; *a += 40.0f; }
    if ((y >= mt - 3 && y < mt - 1) || (y >= mb + 1 && y < mb + 3)) { *r = 240.0f; *g = 242.0f; *b = 246.0f; *a = 185.0f; }
}

int spines_make(unsigned char *out, unsigned char *text, unsigned size)
{
    int W = g_spines.w * g_spines.count, w = g_spines.w, h = g_spines.h, x, y;
    int mt = (int)((float)h * SPINE_PS3_TOP + 0.5f), mb = h - (int)((float)h * SPINE_PS3_BOT + 0.5f);
    int band = mt + (int)((float)h * SPINE_PS3_BAND + 0.5f), red = band + 4;
    int head = (int)((float)h * SPINE_PS2_HEAD + 0.5f);
    unsigned n = (unsigned)W * (unsigned)h;
    if (size < n * 4u) return -1;
    if (sf_rle_decode(g_spines.rle, g_spines.rle_len, text, n) != 0) return -1;
    for (y = 0; y < h; y++) {
        for (x = 0; x < W; x++) {
            int s = x / w, sx = x % w, rim = sx < 2 || sx >= w - 2;
            float k = shade_k(sx, w), r, g, b, a = 255.0f, t = (float)text[y * W + x] / 255.0f;
            unsigned char *p = out + ((size_t)y * (size_t)W + (size_t)x) * 4u;
            switch (s) {
            case SPINE_PS1: {                            /* the hinge, a knuckle near each end */
                int knuckle = sx >= 8 && sx < w - 8 && ((y >= 10 && y < 52) || (y >= h - 52 && y < h - 10));
                r = 20.0f; g = 20.0f; b = 23.0f;
                if (knuckle) { r = 46.0f; g = 47.0f; b = 53.0f; }
                r *= k; g *= k; b *= k;
                if (rim) { r += 40.0f; g += 40.0f; b += 44.0f; }
                break;
            }
            case SPINE_PS2:                              /* black plastic, the logo's header */
                r = 20.0f; g = 21.0f; b = 26.0f;
                if (y < head) { r = 28.0f; g = 29.0f; b = 34.0f; }
                if (y == head || y == head + 1) { r = 78.0f; g = 80.0f; b = 88.0f; }
                r *= k; g *= k; b *= k;
                if (rim) { r += 44.0f; g += 45.0f; b += 50.0f; }
                break;
            case SPINE_PS3:
                if (y < mt || y >= mb) {                 /* clear plastic: see-through */
                    ps3_ends(sx, y, w, mt, mb, k, rim, &r, &g, &b, &a);
                } else if (y < band) {                   /* the paper's black "PS3" band */
                    r = 14.0f * k; g = 14.0f * k; b = 17.0f * k;
                    if (rim) { r = 150.0f; g = 155.0f; b = 165.0f; }
                } else if (y < red) {                    /* the thin red line under it */
                    r = 196.0f * k; g = 28.0f * k; b = 36.0f * k;
                } else {                                 /* the game's colour under the clear plastic */
                    r = 210.0f * k; g = 216.0f * k; b = 226.0f * k;
                    a = 255.0f * (rim ? 0.50f : 0.08f + 0.20f * (1.0f - k) + 0.10f * clampf01((k - 0.95f) * 8.0f));
                }
                break;
            case SPINE_EDGE: {                           /* a DVD case's opening edge: black, the clear sleeves' */
                int lip = (sx >= w / 10 && sx < w / 10 + 2) || (sx >= w - w / 10 - 2 && sx < w - w / 10);   /* edges, the gap */
                int gap = sx >= w / 2 - 2 && sx < w / 2 + 2;                                          /* between the halves */
                r = 30.0f * k; g = 31.0f * k; b = 37.0f * k;
                if (lip) { r += 34.0f; g += 35.0f; b += 40.0f; }
                if (gap) { r *= 0.45f; g *= 0.45f; b *= 0.45f; }
                if (rim) { r += 40.0f; g += 40.0f; b += 44.0f; }
                break;
            }
            case SPINE_EDGE_PS3: {
                /* 1.5.5: the opening side of a real PS3 case (u = 1 the front):
                 * the front cover's edge (its outer third) meeting the tray's,
                 * the latch's two long recesses and three clips moulded in the
                 * tray's edge, the insert's edges near both faces */
                float fy = ((float)y + 0.5f) / (float)h, fu = ((float)sx + 0.5f) / (float)w;
                int seam = sx == (int)(0.70f * (float)w), pap = sx == w / 9 || sx == w - 1 - w / 9;
                int inr = fu >= 0.16f && fu < 0.60f && ((fy >= 0.23f && fy < 0.47f) || (fy >= 0.55f && fy < 0.78f));
                int bdr = inr && (sx == (int)(0.16f * (float)w) || sx == (int)(0.60f * (float)w) - 1 ||
                                  y == (int)(0.23f * (float)h) || y == (int)(0.47f * (float)h) - 1 ||
                                  y == (int)(0.55f * (float)h) || y == (int)(0.78f * (float)h) - 1);
                int clip = fu >= 0.24f && fu < 0.52f && ((fy >= 0.14f && fy < 0.19f) || (fy >= 0.485f && fy < 0.535f) || (fy >= 0.82f && fy < 0.87f));
                ps3_clear(k, rim, &r, &g, &b, &a);
                if (inr) { r *= 0.84f; g *= 0.84f; b *= 0.86f; a = 255.0f * 0.50f; }
                if (clip) { r = 232.0f * k; g = 236.0f * k; b = 242.0f * k; a = 255.0f * 0.50f; }
                if (bdr) { r = 246.0f; g = 248.0f; b = 250.0f; a = 190.0f; }
                if (seam) { r *= 0.55f; g *= 0.55f; b *= 0.58f; a += 50.0f; }
                if (pap && y >= mt && y < mb) { r = 236.0f; g = 238.0f; b = 242.0f; a = 200.0f; }
                break;
            }
            case SPINE_EDGE_PS1: {                       /* clear plastic round the black disc tray */
                int mid = sx >= w / 3 && sx < w - w / 3;
                r = g = b = 205.0f * k + 40.0f * (float)rim;
                a = 255.0f * (0.26f + 0.34f * (float)rim);
                if (mid && !rim) { r = 20.0f * k; g = 20.0f * k; b = 23.0f * k; a = 235.0f; }
                break;
            }
            case SPINE_PS3_CASE:                         /* clear ends; over the paper a thin sheen */
                if (y < mt || y >= mb) {
                    ps3_ends(sx, y, w, mt, mb, k, rim, &r, &g, &b, &a);
                } else {
                    r = 220.0f * k; g = 225.0f * k; b = 232.0f * k;
                    a = 255.0f * (rim ? 0.42f : 0.04f + 0.10f * clampf01((k - 0.95f) * 8.0f));
                }
                break;
            default:                                     /* SPINE_SHADE */
                r = g = b = 0.0f; a = 255.0f * ((1.0f - k) * 0.9f + 0.08f); if (a < 0.0f) a = 0.0f;
                if (rim) { r = g = b = 255.0f; a = 70.0f; }
                break;
            }
            if (t > 0.0f) {                              /* the writing, near white, over it */
                float ao = a / 255.0f, an = t + ao * (1.0f - t);
                r = (236.0f * t + r * ao * (1.0f - t)) / an;
                g = (238.0f * t + g * ao * (1.0f - t)) / an;
                b = (242.0f * t + b * ao * (1.0f - t)) / an;
                a = an * 255.0f;
            }
            p[0] = ch(r); p[1] = ch(g); p[2] = ch(b); p[3] = ch(a);
        }
    }
    return 0;
}

/* 1.5.4: the real cases: PS1 jewel 142 x 125, PS2 DVD 135 x 190, PS3 Blu-ray 135 x 171.5 mm */
static const float k_case_w[3] = { 142.0f, 135.0f, 135.0f }, k_case_h[3] = { 125.0f, 190.0f, 171.5f };
static const float k_case_r[3] = { 1.0f, 3.0f, 5.0f };   /* their corners' radius (1.5.5: PS3 5 mm, measured) */

float spines_case_aspect(int plat)
{
    if (plat < 0 || plat > 2) plat = 1;
    return k_case_w[plat] / k_case_h[plat];
}

void spines_round_case(unsigned char *rgba, int w, int h, int plat)
{
    float r;
    int x, y;
    if (!rgba || w <= 0 || h <= 0 || plat < 0 || plat > 2) return;
    r = k_case_r[plat] / k_case_w[plat] * (float)w;
    if (r < 0.5f) return;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            float fx = (float)x + 0.5f, fy = (float)y + 0.5f, dx, dy, d;
            unsigned char *p;
            if (fx < r) dx = r - fx; else if (fx > (float)w - r) dx = fx - ((float)w - r); else continue;
            if (fy < r) dy = r - fy; else if (fy > (float)h - r) dy = fy - ((float)h - r); else continue;
            d = sqrtf(dx * dx + dy * dy);
            p = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4u;
            p[3] = ch((float)p[3] * clampf01(r - d + 0.5f));
        }
}

void spines_u(int i, float *u0, float *u1)
{
    float W = (float)(g_spines.w * g_spines.count);
    if (i < 0 || i >= g_spines.count) i = SPINE_EDGE;
    *u0 = ((float)(i * g_spines.w) + 0.5f) / W;
    *u1 = ((float)((i + 1) * g_spines.w) - 0.5f) / W;
}

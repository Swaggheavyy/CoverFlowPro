/* ui.c - draws a full frame from App state. Portable: only draw.h/render.h. */
#include "bgthumb.h"
#include "ui.h"
#include "web.h"
#include "icons.h"
#include "spines.h"
#include "ds3.h"
#include "log.h"
#include "render.h"
#include "stage.h"
#include "theme.h"
#include "title.h"
#include "util.h"
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define PI_F 3.14159265f
#define ELLIPSIS "\xE2\x80\xA6"

static const char *const k_plat_short[PLAT_COUNT] = { "PS1", "PS2", "PS3" };
/* Case header label. Plain text only: no platform logos are drawn or bundled. */
static const char *const k_plat_case[PLAT_COUNT] = { "PS1", "PS2", "PS3" };

typedef struct { int present, tex, w, h, tintable; } TabImage;
static TabImage g_tab_img[PLAT_COUNT];

void ui_set_tab_image(int plat, int tex, int w, int h, int tintable)
{
    if (plat < 0 || plat >= PLAT_COUNT || w <= 0 || h <= 0) return;
    g_tab_img[plat].present = 1;
    g_tab_img[plat].tex = tex;
    g_tab_img[plat].w = w;
    g_tab_img[plat].h = h;
    g_tab_img[plat].tintable = tintable;
}

void ui_tab_image_box_px(float *w_px, float *h_px)
{
    UiMetrics m;
    const Screen *s = d_screen();
    layout_ui(s, &m);
    /* logical y units * px = pixels; d_xu(x) * px * pa = x * px pixels */
    *h_px = m.tab_h * 0.80f * s->px;
    *w_px = (m.tab_w - m.tab_h * 0.55f) * s->px;
}

void ui_clear_tab_images(void) { memset(g_tab_img, 0, sizeof(g_tab_img)); }

static int g_case_tex[PLAT_COUNT] = { -1, -1, -1 };
void ui_set_case_image(int plat, int tex) { if (plat >= 0 && plat < PLAT_COUNT) g_case_tex[plat] = tex; }
void ui_clear_case_images(void) { int i; for (i = 0; i < PLAT_COUNT; i++) g_case_tex[i] = -1; layout_clear_case_images(); }

/* ------------------------------------------------------------------ */

int ui_upload_textures(unsigned char *scratch, unsigned scratch_size)
{
    unsigned need_icons = (unsigned)g_icons.w * (unsigned)g_icons.h * 4u;
    if (font_decode_atlas(&g_font_main, scratch, scratch_size) != 0) return -1;
    if (r_texture_upload_alpha(TEX_FONT_MAIN, g_font_main.atlas_w, g_font_main.atlas_h, scratch) != 0) return -2;
    if (font_decode_atlas(&g_font_big, scratch, scratch_size) != 0) return -3;
    if (r_texture_upload_alpha(TEX_FONT_BIG, g_font_big.atlas_w, g_font_big.atlas_h, scratch) != 0) return -4;
    if (scratch_size < need_icons * 2u) return -5;
    if (icons_decode_rgba(scratch, scratch + need_icons, need_icons) != 0) return -6;
    if (r_texture_upload_rgba(TEX_ICONS, g_icons.w, g_icons.h, scratch) != 0) return -7;
    if (scratch_size < (unsigned)(256 * 256)) return -8;
    d_gen_blob_alpha(scratch, D_SHAPE_TEX);
    if (r_texture_upload_alpha(TEX_BLOB, D_SHAPE_TEX, D_SHAPE_TEX, scratch) != 0) return -9;
    d_gen_disc_alpha(scratch, D_SHAPE_TEX);
    if (r_texture_upload_alpha(TEX_DISC, D_SHAPE_TEX, D_SHAPE_TEX, scratch) != 0) return -10;
    {   /* 1.5.0: discs and rings in four sizes (draw.c shape_tex) */
        static const int sz[4] = { 32, 64, 128, 256 };
        static const int dt[4] = { TEX_DISC32, TEX_DISC64, -1, TEX_DISC256 };
        static const int rt[4] = { TEX_RING32, TEX_RING64, TEX_RING128, TEX_RING256 };
        int k;
        for (k = 0; k < 4; k++) {
            if (dt[k] >= 0) {
                d_gen_disc_alpha(scratch, sz[k]);
                if (r_texture_upload_alpha(dt[k], sz[k], sz[k], scratch) != 0) return -12;
            }
            d_gen_ring_alpha(scratch, sz[k], 1.7f);
            if (r_texture_upload_alpha(rt[k], sz[k], sz[k], scratch) != 0) return -13;
        }
    }
    {   /* 1.5.1: the 3D cases' sides (1.5.3: sharper, bigger than the scratch: a buffer of their own for a moment) */
        unsigned n = (unsigned)(g_spines.w * g_spines.count * g_spines.h);
        unsigned char *buf = (unsigned char *)malloc((size_t)n * 5u);
        int rc = buf && spines_make(buf, buf + (size_t)n * 4u, n * 4u) == 0 ?
                 r_texture_upload_rgba(TEX_SPINES, g_spines.w * g_spines.count, g_spines.h, buf) : -1;
        free(buf);
        if (rc != 0) return -16;
    }
    {   /* 1.5.1: the DualShock 3 (bigger than the scratch: a buffer of its own for a moment) */
        unsigned n = (unsigned)(g_ds3.w * g_ds3.h) * 4u;
        unsigned char *buf = (unsigned char *)malloc((size_t)n * 2u);
        int rc = buf && ds3_decode_rgba(buf, buf + n, n) == 0 ? r_texture_upload_rgba(TEX_DS3, g_ds3.w, g_ds3.h, buf) : -1;
        free(buf);
        if (rc != 0) return -17;
    }
    return 0;
}

/* ---- UI color (accent) --------------------------------------------- */
static const uint32_t k_accent[UI_COLOR_COUNT] = {
    0x0070D1FFu,   /* Blue (PlayStation blue) */
    0xE0393EFFu,   /* Red */
    0x2BB35EFFu,   /* Green */
    0x7D4FD9FFu,   /* Purple */
    0xE2559FFFu,   /* Pink */
    0xF28A1EFFu,   /* Orange */
    0xFFFFFFFFu,   /* White (the original look) */
    0x1FB5DEFFu,   /* 1.5.2: Cyan */
    0x14A396FFu,   /* Teal */
    0xE6B12EFFu,   /* Gold */
    0x86C440FFu,   /* Lime */
    0x5060DCFFu,   /* Indigo */
};
static int g_accent = UI_COLOR_BLUE;
static uint32_t g_accent_from = 0x0070D1FFu;   /* 0.8.5: a new UI colour blends in from this one (its hue) */
static float g_white_from;                     /* 0.8.7: ... and from this much White */
static double g_accent_t0 = -100.0, g_ui_time;
#define COLOR_FADE_TIME 0.45f
#define BG_FADE_TIME    0.60f   /* a new background fades in over the old one */

/* at once (tests, the preview) */
void ui_set_color(int idx)
{
    g_accent = (idx >= 0 && idx < UI_COLOR_COUNT) ? idx : UI_COLOR_WHITE;
    g_accent_t0 = -100.0;
    g_white_from = g_accent == UI_COLOR_WHITE ? 1.0f : 0.0f;
    if (g_accent != UI_COLOR_WHITE) g_accent_from = k_accent[g_accent];
}
static float accent_mix(void)
{
    float t = (float)((g_ui_time - g_accent_t0) / COLOR_FADE_TIME);
    return t >= 1.0f ? 1.0f : t <= 0.0f ? 0.0f : t * t * (3.0f - 2.0f * t);
}
/* 0.8.7: how White the colour on screen is (0..1): Orange -> White used
 * to snap, as everything chose its White look with a yes/no */
static float white_w(void)
{
    float m = accent_mix();
    return g_white_from * (1.0f - m) + (g_accent == UI_COLOR_WHITE ? m : 0.0f);
}
/* the colour part (White leaves the hue it came from as it is) */
static uint32_t accent_hue(void)
{
    float m = accent_mix();
    uint32_t to = g_accent == UI_COLOR_WHITE ? g_accent_from : k_accent[g_accent];
    return m >= 1.0f ? to : sf_col_mix(g_accent_from, to, m);
}
static uint32_t accent(void) { return sf_col_mix(accent_hue() | 0xFFu, 0xFFFFFFFFu, white_w()); }
/* a colour that has its own White look, blended by how White the UI is */
static uint32_t wmix(uint32_t coloured, uint32_t white_look) { return sf_col_mix(coloured, white_look, white_w()); }
/* the settings' colour: blends from the colour on screen (0.8.5) */
static void ui_follow_color(int idx, double now)
{
    idx = (idx >= 0 && idx < UI_COLOR_COUNT) ? idx : UI_COLOR_WHITE;
    g_ui_time = now;
    if (idx == g_accent) return;
    {
        float w = white_w();
        g_accent_from = w >= 0.999f ? k_accent[idx] : accent_hue();   /* from White: only the White weight fades */
        g_white_from = w;
    }
    g_accent = idx;
    g_accent_t0 = now;
}

/* All outlines breathe together: a slow, gentle glow (brighter and more
 * opaque at the peak), one cycle every OUTLINE_PULSE_PERIOD seconds. */
#define OUTLINE_PULSE_PERIOD 4.0f
static float g_glow = 1.0f;
static void set_glow(double time)
{
    float ph = (float)fmod(time, (double)OUTLINE_PULSE_PERIOD) / OUTLINE_PULSE_PERIOD;
    g_glow = 0.5f - 0.5f * cosf(ph * 2.0f * PI_F);       /* 0..1, smooth */
}
static uint32_t glow(uint32_t c)
{
    /* 1.4.0: see-through and a little lighter (glass), not solid lines */
    uint32_t lit = sf_col_mix(c, (c & 0xFFFFFF00u) == 0 ? c : (0xFFFFFF00u | (c & 255u)), 0.28f + 0.14f * g_glow);
    return sf_col_alpha(lit, 0.40f + 0.26f * g_glow);
}

/* 1.4.0: the button mapping (Flow Settings > Controls): the controls bar shows
 * the button that does each thing */
static const unsigned char *g_ctl;
static int g_ctl_bar;        /* 1.5.1: the bar being laid out is the cover flow's (menus aren't mapped) */
static const int k_ctl_icon[CTL_COUNT] = { ICON_CROSS, ICON_CIRCLE, ICON_TRIANGLE, ICON_SQUARE,
                                           ICON_L1, ICON_R1, ICON_L2, ICON_R2, ICON_SELECT, ICON_START };
static int phys_icon(int icon)
{
    int f;
    if (!g_ctl || !g_ctl_bar) return icon;
    for (f = 0; f < CTL_COUNT; f++) if (k_ctl_icon[f] == icon) return k_ctl_icon[ctl_button_of(g_ctl, f)];
    return icon;
}
/* accent at a given strength, or the original white at the original strength */
static uint32_t accent_or(uint32_t white_col, float color_alpha)
{
    return wmix(sf_col_alpha(accent_hue(), color_alpha), white_col);
}

static float W(void) { return d_screen()->W; }
static float PA(void) { return d_screen()->pa; }   /* x units -> vertical units */
static float H(void) { return d_screen()->H; }
static float clamp01(float v) { return sf_clampf(v, 0.0f, 1.0f); }

/* ------------------------------------------------------------------ */
/* Background                                                          */

/* ---- Backgrounds (Flow Settings > Background). All procedural, a handful
 * of soft textured quads or thin strips each. ---- */

/* 1.6.1: each background has its own colour. Until 1.6.0 they all took the
 * UI colour, so choosing a UI colour repainted the background; now any UI
 * colour goes with any background (the UI colour colours the interface). */
static const unsigned char k_bg_hue[BG_COUNT] = {
    [BG_ANIMATED] = UI_COLOR_INDIGO,  /* Drift */
    [BG_CUSTOM] = UI_COLOR_BLUE,      /* (a picture: its own colours) */
    [BG_AURORA] = UI_COLOR_TEAL,
    [BG_FIREFLIES] = UI_COLOR_GOLD,
    [BG_RIBBONS] = UI_COLOR_PURPLE,
    [BG_HALO] = UI_COLOR_CYAN,
    [BG_TWILIGHT] = UI_COLOR_ORANGE,
    [BG_STAGE] = UI_COLOR_BLUE,
};
static uint32_t bg_col_of(int bg) { return k_accent[k_bg_hue[(bg >= 0 && bg < BG_COUNT) ? bg : BG_STAGE]] | 0xFFu; }
static uint32_t g_bg_col = 0x0070D1FFu;   /* the colour of the background being drawn */
static uint32_t bg_tint(void) { return g_bg_col; }
/* the UI colour as a tint (white -> a calm silver blue): the cards over the
 * drawn backgrounds */
static uint32_t ui_tint(void) { return wmix(accent_hue() | 0xFFu, 0x6F86B4FFu); }

static uint32_t hue_shift(uint32_t c, float amt)
{
    /* rotate the hue a little (blend each channel towards its neighbor) */
    float r = (float)((c >> 24) & 255), g = (float)((c >> 16) & 255), b = (float)((c >> 8) & 255);
    float k = amt < 0.0f ? -amt : amt;
    if (amt >= 0.0f) { float t = r; r = sf_lerp(r, b, k); b = sf_lerp(b, g, k); g = sf_lerp(g, t, k); }
    else { float t = g; g = sf_lerp(g, b, k); b = sf_lerp(b, r, k); r = sf_lerp(r, t, k); }
    return sf_rgba((int)r, (int)g, (int)b, (int)(c & 255));
}

/* 1.5.0: liquid glass (iOS's, and the XMB's own gloss): the fill a little
 * lighter at the top, a soft gloss fading down its upper part, and a thin
 * rim of light, brightest along the top edge with a faint glint along the
 * bottom one. lit scales the light (0 = plain). */
static void glass(float x, float y, float w, float h, float r, uint32_t fill, float al, float lit)
{
    d_glass(x, y, w, h, r, fill, al, lit);
}

static float hash01(uint32_t i) { uint32_t h = i * 2654435761u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; return (float)(h & 0xFFFF) / 65535.0f; }

static void vignette(float alpha)
{
    float e = W() * 0.16f, v = H() * 0.22f;
    d_rect_hgrad(0, 0, e, H(), sf_col_alpha(0x000000FFu, 0.55f * alpha), 0x00000000u);
    d_rect_hgrad(W() - e, 0, e, H(), 0x00000000u, sf_col_alpha(0x000000FFu, 0.55f * alpha));
    d_rect_grad(0, 0, W(), v, sf_col_alpha(0x000000FFu, 0.45f * alpha), 0x00000000u);
    d_rect_grad(0, H() - v, W(), v, 0x00000000u, sf_col_alpha(0x000000FFu, 0.55f * alpha));
}

/* ---- 1.4.2: the built-in backgrounds, drawn again as Cover Flow Pro's own.
 * Each is a handful of soft quads and thin strips, tinted by the UI colour. ---- */

static float smooth01(float x) { x = clamp01(x); return x * x * (3.0f - 2.0f * x); }

/* 1.5.1: n screen pixels in logical units (up and down), for edge fades */
#define AA_PX(n) ((n) / (d_screen()->px > 0.01f ? d_screen()->px : 1.0f))

/* 1.5.1: anti-aliasing for the drawn backgrounds' strips. A strip's long
 * edges are hard (stair-stepped on the PS3); this lays a fade along one: from
 * the edge (xs[i], ys[i]) in colour c at alpha ks[i]*k (k alone when ks is
 * NULL) out by dy (negative: upwards) to nothing */
static void edge_fade(const float *xs, const float *ys, int n, float dy, uint32_t c, const float *ks, float k)
{
    int i;
    r_strip_begin();
    for (i = 0; i < n; i++) {
        r_vtx(xs[i], ys[i], sf_col_alpha(c, ks ? ks[i] * k : k));
        r_vtx(xs[i], ys[i] + dy, sf_col_alpha(c, 0.0f));
    }
    r_tris_end();
}

/* Drift: a deep colour field with frosted glass lenses rising slowly through
 * it, each lit on its upper left (the app icon's glass) */
static void bg_drift(float t, float alpha)
{
    static const float k_f[4][4] = {
        /* x,    y,     r,     phase */
        { 0.22f, 0.30f, 0.50f, 0.0f }, { 0.82f, 0.28f, 0.44f, 1.9f },   /* 1.4.2: smaller on the PS3: */
        { 0.55f, 0.92f, 0.58f, 3.3f }, { 0.06f, 0.84f, 0.40f, 4.6f },   /* big soft quads cost fill */
    };
    uint32_t field = sf_col_mix(TH_BG_SHAPE, bg_tint(), 0.42f);
    uint32_t glass = sf_col_mix(bg_tint(), 0xFFFFFFFFu, 0.55f);
    int i;
    for (i = 0; i < 4; i++) {
        const float *f = k_f[i];
        d_blob(W() * (f[0] + 0.06f * sinf(t * 0.031f + f[3])), H() * (f[1] + 0.05f * cosf(t * 0.026f + f[3] * 1.3f)),
               H() * f[2], sf_col_alpha(field, sf_minf(1.0f, TH_BG_SHAPE_ALPHA * 1.15f) * alpha));
    }
    for (i = 0; i < 7; i++) {
        float z = 0.25f + 0.75f * hash01((uint32_t)i * 3u + 1u);           /* depth: near = bigger, faster, brighter */
        float r = H() * (0.030f + 0.080f * z), sp = 0.005f + 0.010f * z;
        float y = 1.18f - fmodf(hash01((uint32_t)i * 5u + 2u) + t * sp, 1.36f);
        float x = 0.05f + 0.90f * hash01((uint32_t)i * 7u + 3u) + 0.03f * sinf(t * 0.07f * (1.0f + z) + (float)i);
        float al = alpha * (0.30f + 0.50f * z) * smooth01(sf_minf(y + 0.15f, 1.15f - y) * 4.0f);
        float cx = W() * x, cy = H() * y;
        if (al <= 0.003f) continue;
        d_disc(cx, cy, r, sf_col_alpha(glass, 0.085f * al));                               /* the glass */
        d_arc(cx, cy, r, r * 0.08f, -1.75f, 0.30f, sf_col_alpha(0xFFFFFFFFu, 0.55f * al)); /* lit upper left */
        d_blob(cx - d_xu(r * 0.38f), cy - r * 0.38f, r * 0.42f, sf_col_alpha(0xFFFFFFFFu, 0.10f * al));
    }
    vignette(alpha * 0.6f);
}

/* Aurora: curtains of light over a starry sky, their rays shimmering, a
 * bright hem along the bottom of each */
static void aurora_curtain(float t, float base, float height, float ph, uint32_t c, float k)
{
    enum { N = 60 };
    static float xs[N + 1], ys[N + 1], hs[N + 1], ks[N + 1];
    int i;
    for (i = 0; i <= N; i++) {
        float u = (float)i / N, edge = smooth01(sf_minf(u, 1.0f - u) * 6.0f);
        float rays = 0.55f + 0.45f * sinf(u * 37.0f + t * 0.55f + ph * 3.1f) * sinf(u * 11.0f - t * 0.31f + ph);
        xs[i] = W() * (u * 1.2f - 0.1f);
        ys[i] = H() * (base + 0.060f * sinf(u * 5.0f + t * 0.10f + ph) + 0.022f * sinf(u * 13.0f - t * 0.21f + ph * 1.7f));
        hs[i] = H() * height * (0.60f + 0.40f * sinf(u * 7.0f + t * 0.15f + ph * 2.3f));
        ks[i] = k * rays * edge;
    }
    r_strip_begin();                    /* the curtain: clear at the top, its colour at the hem */
    for (i = 0; i <= N; i++) {
        r_vtx(xs[i], ys[i] - hs[i], sf_col_alpha(c, 0.0f));
        r_vtx(xs[i], ys[i], sf_col_alpha(c, ks[i]));
    }
    r_tris_end();
    edge_fade(xs, ys, N + 1, +AA_PX(1.5f), c, ks, 1.0f);   /* 1.5.1: its bottom edge, smooth */
    {
        static float yh[N + 1];
        uint32_t hc = sf_col_mix(c, 0xFFFFFFFFu, 0.45f);
        for (i = 0; i <= N; i++) yh[i] = ys[i] - H() * 0.010f;
        edge_fade(xs, yh, N + 1, -AA_PX(1.5f), hc, ks, 0.9f);   /* the hem's top edge */
        r_strip_begin();                /* the hem: lighter, fading just below */
        for (i = 0; i <= N; i++) {
            r_vtx(xs[i], yh[i], sf_col_alpha(hc, ks[i] * 0.9f));
            r_vtx(xs[i], ys[i] + H() * 0.018f, sf_col_alpha(c, 0.0f));
        }
        r_tris_end();
    }
}

static void bg_aurora(float t, float alpha)
{
    uint32_t c0 = bg_tint();
    int i;
    for (i = 0; i < 44; i++) {                       /* stars, higher = more */
        float x = hash01((uint32_t)i * 11u + 4u), y = 0.02f + 0.50f * hash01((uint32_t)i * 13u + 9u) * hash01((uint32_t)i * 17u + 2u) * 1.6f;
        float tw = 0.55f + 0.45f * sinf(t * (0.8f + 1.6f * hash01((uint32_t)i * 19u)) + (float)i * 1.7f);
        d_blob(W() * x, H() * y, H() * (0.004f + 0.004f * hash01((uint32_t)i * 23u)), sf_col_alpha(0xFFFFFFFFu, 0.55f * tw * alpha));
    }
    d_blob_ellipse(W() * 0.5f, H() * 0.22f, W() * 0.60f * d_screen()->pa, H() * 0.20f, sf_col_alpha(sf_col_mix(c0, 0x000000FFu, 0.55f), 0.26f * alpha));
    aurora_curtain(t, 0.19f, 0.17f, 0.0f, hue_shift(c0, -0.30f), 0.50f * alpha);   /* high in the sky, over the cases */
    aurora_curtain(t, 0.27f, 0.15f, 2.1f, c0, 0.42f * alpha);
    aurora_curtain(t, 0.86f, 0.10f, 4.4f, hue_shift(c0, 0.35f), 0.24f * alpha);    /* and one low, under them */
    vignette(alpha * 0.75f);
}

/* Fireflies: three depths of glowing motes wandering on slow loops, the
 * middle ones with short trails, big soft ones close by out of focus */
static void bg_fireflies(float t, float alpha)
{
    uint32_t c = sf_col_mix(bg_tint(), 0xFFFFFFFFu, 0.35f);
    int i, k;
    d_blob_ellipse(W() * 0.5f, H() * 1.04f, W() * 0.8f * d_screen()->pa, H() * 0.34f, sf_col_alpha(sf_col_mix(bg_tint(), 0x000000FFu, 0.45f), 0.40f * alpha));
    for (i = 0; i < 56; i++) {
        int layer = i < 24 ? 0 : i < 48 ? 1 : 2;     /* far, middle, near */
        float sp = (0.004f + 0.006f * hash01((uint32_t)i * 7u + 1u)) * (1.0f + (float)layer);
        float x0 = hash01((uint32_t)i * 5u + 3u), y0 = hash01((uint32_t)i * 3u + 2u);
        float fx = 0.11f + 0.17f * hash01((uint32_t)i * 29u), fy = 0.07f + 0.13f * hash01((uint32_t)i * 31u);
        float ax = 0.035f * (1.0f + (float)layer), ay = 0.025f * (1.0f + (float)layer), p = (float)i * 2.17f;
        float blink = smooth01(0.5f + 0.9f * sinf(t * (0.25f + 0.35f * hash01((uint32_t)i * 37u)) + p));
        for (k = layer == 1 ? 3 : 0; k >= 0; k--) {  /* the trail first, then the mote */
            float tt = t - (float)k * 0.35f;
            float x = x0 + ax * sinf(tt * fx + p);
            float y = 1.10f - fmodf(y0 + tt * sp, 1.20f) + ay * sinf(tt * fy + p * 1.3f);
            float edge = smooth01(sf_minf(y, 1.0f - y) * 6.0f), al = alpha * blink * edge * (k ? 0.35f / (float)k : 1.0f);
            if (al <= 0.003f) continue;
            if (layer == 2) {                         /* near: a big soft disc, out of focus */
                d_blob(W() * x, H() * y, H() * 0.075f, sf_col_alpha(c, 0.10f * al));
            } else {
                float r = H() * (layer ? 0.0060f : 0.0032f);
                d_blob(W() * x, H() * y, r * 6.0f, sf_col_alpha(c, (layer ? 0.12f : 0.07f) * al));
                d_blob(W() * x, H() * y, r * 1.6f, sf_col_alpha(0xFFFFFFFFu, (layer ? 0.60f : 0.40f) * al));
            }
        }
    }
    vignette(alpha * 0.7f);
}

/* Ribbons: three bands of silk drifting across, twisting as they go: their
 * width turns with the twist, the back of the band darker than its face, a
 * bright line along each edge */
static void silk(float t, float base, float amp, float freq, float twist, float width, float ph, uint32_t c, float k)
{
    enum { SEG = 56 };
    static float xs[SEG + 1], y1[SEG + 1], y2[SEG + 1], sh[SEG + 1];
    uint32_t face = sf_col_mix(c, 0xFFFFFFFFu, 0.25f), back = sf_col_mix(c, 0x000000FFu, 0.45f);
    int i;
    for (i = 0; i <= SEG; i++) {
        float u = (float)i / SEG * 1.2f - 0.1f;
        float yc = H() * (base + amp * sinf(u * freq * 3.14159f + t * 0.12f + ph) + amp * 0.3f * sinf(u * 7.1f - t * 0.19f + ph));
        float a = u * twist * 6.2832f + t * 0.23f + ph, ca = cosf(a);
        float hw = H() * width * (0.85f + 0.15f * sinf(u * 3.0f + t * 0.1f + ph));
        xs[i] = W() * u;
        y1[i] = yc - hw * ca;
        y2[i] = yc + hw * ca;
        sh[i] = ca;                                   /* > 0: its face, < 0: its back */
    }
    r_strip_begin();                                  /* a wide faint glow under it */
    for (i = 0; i <= SEG; i++) {
        float m = (y1[i] + y2[i]) * 0.5f;
        r_vtx(xs[i], m - H() * width * 2.6f, sf_col_alpha(c, 0.0f));
        r_vtx(xs[i], m, sf_col_alpha(c, 0.10f * k));
    }
    r_tris_end();
    r_strip_begin();
    for (i = 0; i <= SEG; i++) {
        float m = (y1[i] + y2[i]) * 0.5f;
        r_vtx(xs[i], m, sf_col_alpha(c, 0.10f * k));
        r_vtx(xs[i], m + H() * width * 2.6f, sf_col_alpha(c, 0.0f));
    }
    r_tris_end();
    r_strip_begin();                                  /* the band */
    for (i = 0; i <= SEG; i++) {
        float s = sh[i], lit = 0.30f + 0.55f * sf_absf(s);
        uint32_t col = sf_col_alpha(s >= 0.0f ? face : back, k * lit);
        r_vtx(xs[i], y1[i], col);
        r_vtx(xs[i], y2[i], col);
    }
    r_tris_end();
    {   /* its two edges: a bright line, faded on both sides (1.5.1: they
         * were hard, stair-stepped on the PS3), and a fade outside the band */
        int e, sd;
        float hw = H() * 0.0016f, f = AA_PX(1.25f);
        uint32_t lc = sf_col_mix(c, 0xFFFFFFFFu, 0.6f);
        for (e = 0; e < 2; e++) {
            const float *ye = e ? y2 : y1, *yo = e ? y1 : y2;
            r_strip_begin();                          /* outside the band: its colour fading out */
            for (i = 0; i <= SEG; i++) {
                float s = sh[i], out = ye[i] < yo[i] ? -1.0f : 1.0f;
                uint32_t col = s >= 0.0f ? face : back;
                r_vtx(xs[i], ye[i], sf_col_alpha(col, k * (0.30f + 0.55f * sf_absf(s))));
                r_vtx(xs[i], ye[i] + out * (hw + f), sf_col_alpha(col, 0.0f));
            }
            r_tris_end();
            for (sd = -1; sd <= 1; sd += 2) {         /* the line: fading in to its middle, then out */
                r_strip_begin();
                for (i = 0; i <= SEG; i++) {
                    float a = k * (0.45f + 0.45f * sf_absf(sh[i]));
                    r_vtx(xs[i], ye[i], sf_col_alpha(lc, a));
                    r_vtx(xs[i], ye[i] + (float)sd * (hw + f), sf_col_alpha(lc, 0.0f));
                }
                r_tris_end();
            }
        }
    }
}

static void bg_ribbons(float t, float alpha)
{
    uint32_t c0 = bg_tint();
    silk(t, 0.24f, 0.07f, 1.3f, 0.9f, 0.034f, 0.0f, hue_shift(c0, -0.22f), 0.55f * alpha);
    silk(t, 0.55f, 0.09f, 1.0f, 1.3f, 0.046f, 2.2f, c0, 0.50f * alpha);
    silk(t, 0.82f, 0.06f, 1.6f, 0.7f, 0.030f, 4.1f, hue_shift(c0, 0.28f), 0.45f * alpha);
    vignette(alpha * 0.5f);
}

/* Halo: a calm glow behind the selected game and rings of light that
 * spread out from it slowly, one after another */
static void bg_halo(float t, float alpha)
{
    uint32_t c = sf_col_mix(bg_tint(), 0x000000FFu, 0.30f), lite = sf_col_mix(bg_tint(), 0xFFFFFFFFu, 0.35f);
    float cx = W() * 0.5f, cy = H() * layout_flow_cy(), br = 0.85f + 0.15f * sinf(t * 0.35f);
    int k;
    d_blob(cx, cy, H() * 0.58f * br, sf_col_alpha(c, 0.40f * alpha));
    d_blob(cx, cy, H() * 0.26f, sf_col_alpha(sf_col_mix(c, 0xFFFFFFFFu, 0.2f), 0.16f * alpha * br));
    for (k = 0; k < 3; k++) {
        float ph = fmodf(t / 7.5f + (float)k / 3.0f, 1.0f), r = H() * (0.24f + 0.80f * ph);
        float al = alpha * powf(1.0f - ph, 1.6f) * smooth01(ph * 6.0f);
        if (al <= 0.003f) continue;
        d_arc(cx, cy, r, H() * 0.040f, 0.0f, 6.2832f, sf_col_alpha(c, 0.10f * al));      /* soft */
        d_arc(cx, cy, r, H() * 0.0035f, 0.0f, 6.2832f, sf_col_alpha(lite, 0.30f * al)); /* sharp */
    }
    d_blob_ellipse(cx, H() * 1.02f, W() * 0.6f * d_screen()->pa, H() * 0.18f, sf_col_alpha(c, 0.22f * alpha));
    vignette(alpha);
}

/* Twilight: a low sun sinking behind three ranges of hills, the farthest
 * paler; stars come out in the deep sky above, mist between the ranges */
static float ridge(float u, float seed)
{
    /* periodic over u = 0..2 (it drifts and wraps) */
    float x = u * 3.14159f;
    return 0.55f * sinf(x * 1.0f + seed) + 0.28f * sinf(x * 3.0f + seed * 2.3f) + 0.12f * sinf(x * 7.0f + seed * 4.1f)
         + 0.05f * sinf(x * 17.0f + seed * 1.7f);
}

static void hills(float t, float y, float amp, float speed, float seed, uint32_t col)
{
    enum { N = 64 };
    static float xs[N + 1], ys[N + 1];
    int i;
    float off = fmodf(t * speed, 2.0f);
    r_strip_begin();
    for (i = 0; i <= N; i++) {
        float u = (float)i / N;
        xs[i] = W() * u;
        ys[i] = H() * (y - amp * (0.5f + 0.5f * ridge(u + off, seed)));
        r_vtx(xs[i], ys[i], col);
        r_vtx(xs[i], H(), col);
    }
    r_tris_end();
    edge_fade(xs, ys, N + 1, -AA_PX(1.5f), col, NULL, (float)(col & 255u) / 255.0f);   /* 1.5.1: a smooth ridge */
}

static void bg_twilight(float t, float alpha)
{
    uint32_t c = bg_tint(), sky = sf_col_mix(c, 0x05060AFFu, 0.86f), hor = sf_col_mix(c, 0x05060AFFu, 0.55f);
    uint32_t sun = sf_col_mix(c, 0xFFFFFFFFu, 0.55f);
    int i;
    if (alpha >= 0.999f) r_set_blend(0);             /* the sky covers the screen: no blending */
    d_rect_grad(0, 0, W(), H() * 0.60f, sf_col_alpha(0x05060AFFu, alpha), sf_col_alpha(sky, alpha));
    d_rect_grad(0, H() * 0.60f, W(), H() * 0.40f, sf_col_alpha(sky, alpha), sf_col_alpha(hor, alpha));
    if (alpha >= 0.999f) r_set_blend(1);
    for (i = 0; i < 40; i++) {                       /* stars, only where the sky is deep */
        float x = hash01((uint32_t)i * 41u + 7u), y = 0.03f + 0.38f * hash01((uint32_t)i * 43u + 3u);
        float tw = 0.5f + 0.5f * sinf(t * (0.6f + 1.4f * hash01((uint32_t)i * 47u)) + (float)i * 2.9f);
        d_blob(W() * x, H() * y, H() * 0.0045f, sf_col_alpha(0xFFFFFFFFu, 0.45f * tw * (1.0f - y * 1.6f) * alpha));
    }
    d_blob(W() * 0.5f, H() * 0.70f, H() * 0.55f, sf_col_alpha(sf_col_mix(c, 0xFFFFFFFFu, 0.25f), 0.34f * alpha));   /* its glow */
    d_disc(W() * 0.5f, H() * (0.715f + 0.006f * sinf(t * 0.05f)), H() * 0.115f, sf_col_alpha(sun, 0.42f * alpha));
    hills(t, 0.725f, 0.085f, 0.0035f, 0.7f, sf_col_alpha(sf_col_mix(sky, hor, 0.55f), alpha));
    d_blob_ellipse(W() * 0.5f, H() * 0.76f, W() * 0.7f * d_screen()->pa, H() * 0.05f, sf_col_alpha(sf_col_mix(c, 0xFFFFFFFFu, 0.4f), 0.08f * alpha));
    hills(t, 0.800f, 0.090f, 0.0060f, 2.9f, sf_col_alpha(sf_col_mix(sky, 0x020306FFu, 0.45f), alpha));
    hills(t, 0.890f, 0.070f, 0.0095f, 5.3f, sf_col_alpha(0x020306FFu, alpha));
    vignette(alpha * 0.55f);
}

/* ---- Stage: the built-in scene with its glass objects floating (1.4.2: tools/make_stage_own.py) ---- */
static int g_stage_tex = -1, g_stage_shapes = -1, g_stage_hi = -1;
static int g_bg_tex = -1;          /* the user's picture (BG_CUSTOM), loaded by the host */
void ui_set_background_image(int tex) { g_bg_tex = tex; }
/* 0.8.5: small blurred copies of the Stage and of the picture, shown under
 * the settings and About cards so what's behind them isn't readable */
static int g_stage_blur = -1, g_bg_blur = -1, g_stage_blur_prev = -1;   /* prev: fading out (0.9.5) */
static int g_bgfade_from = -1;   /* 0.9.5: the background fading out (ui_draw), for the cards' frost */
static float g_bgfade_f = 1.0f;
void ui_set_background_blur(int tex) { g_bg_blur = tex; }

/* 1.6.3: the picture's brightness behind the top and bottom bars, and how
 * much the buttons are shadowed (0..1, eased) */
static float g_pic_luma_top, g_pic_luma_bot, g_lit_top, g_lit_bot;
static double g_lit_time = -1.0;
void ui_set_background_luma(float top, float bottom) { g_pic_luma_top = top; g_pic_luma_bot = bottom; }

static void backdrop_update(const App *a)
{
    int pic = a->settings.background == BG_CUSTOM && g_bg_tex >= 0;
    float tt = pic ? clamp01((g_pic_luma_top - 0.38f) / 0.30f) : 0.0f, tb = pic ? clamp01((g_pic_luma_bot - 0.38f) / 0.30f) : 0.0f;
    float dt = g_lit_time < 0.0 ? 1.0f : (float)(a->time - g_lit_time), k;
    g_lit_time = a->time;
    k = sf_minf(1.0f, dt * 3.0f);
    tt = tt * tt * (3.0f - 2.0f * tt); tb = tb * tb * (3.0f - 2.0f * tb);
    g_lit_top += (tt - g_lit_top) * k;
    g_lit_bot += (tb - g_lit_bot) * k;
}

/* text with a soft shadow under it, as strong as lit (0: none) */
static float text_sh(const Font *f, float x, float y, float em, uint32_t col, const char *s, int align, float lit)
{
    if (lit > 0.01f) {
        float o = 0.0022f * H(), al = (float)(col & 255u) / 255.0f;
        d_text(f, x + d_xu(o * 0.8f), y + o, em, sf_col_alpha(0x000000FFu, 0.32f * lit * al), s, align);
        d_text(f, x, y + o * 0.4f, em, sf_col_alpha(0x000000FFu, 0.16f * lit * al), s, align);
    }
    return d_text(f, x, y, em, col, s, align);
}

#define BLUR_W 80
#define BLUR_H 45
#define BLUR_MAX_W 4096
int ui_make_blur(const unsigned char *rgba, int w, int h, int tex)
{
    static unsigned int acc[BLUR_W * BLUR_H * 4], cnt[BLUR_W * BLUR_H];
    static unsigned char out[BLUR_W * BLUR_H * 4], tmp[BLUR_W * BLUR_H * 4];
    static unsigned short colbin[BLUR_MAX_W];
    int bx, x, y, c, pass;
    if (!rgba || w < BLUR_W || h < BLUR_H || w > BLUR_MAX_W) return -1;
    memset(acc, 0, sizeof(acc));
    memset(cnt, 0, sizeof(cnt));
    for (x = 0; x < w; x += 2) colbin[x] = (unsigned short)(x * BLUR_W / w);
    /* box average into 80 x 45, every other pixel of every other row (0.8.7:
     * a quarter of the reads and no division per pixel; on the PPU the old
     * loop took tens of ms, a hitch at every Stage colour change) */
    for (y = 0; y < h; y += 2) {
        unsigned int *row = acc + (size_t)(y * BLUR_H / h) * BLUR_W * 4u;
        unsigned int *rc = cnt + (size_t)(y * BLUR_H / h) * BLUR_W;
        const unsigned char *p = rgba + (size_t)y * w * 4u;
        for (x = 0; x < w; x += 2, p += 8) {
            unsigned int *q = row + (size_t)colbin[x] * 4u;
            q[0] += p[0]; q[1] += p[1]; q[2] += p[2];
            rc[colbin[x]]++;
        }
    }
    for (bx = 0; bx < BLUR_W * BLUR_H; bx++) {
        unsigned int n = cnt[bx] ? cnt[bx] : 1;
        for (c = 0; c < 3; c++) out[bx * 4 + c] = (unsigned char)(acc[bx * 4 + c] / n > 255 ? 255 : acc[bx * 4 + c] / n);
        out[bx * 4 + 3] = 255;
    }
    /* soft 3x3 passes (1.4.1: four, was two: smoother once stretched); bilinear upscaling does the rest */
    for (pass = 0; pass < 4; pass++) {
        memcpy(tmp, out, sizeof(out));
        for (y = 0; y < BLUR_H; y++)
            for (x = 0; x < BLUR_W; x++)
                for (c = 0; c < 3; c++) {
                    int sum = 0, k = 0, dy, dx;
                    for (dy = -1; dy <= 1; dy++)
                        for (dx = -1; dx <= 1; dx++) {
                            int yy = y + dy, xx = x + dx;
                            if (yy < 0 || yy >= BLUR_H || xx < 0 || xx >= BLUR_W) continue;
                            sum += tmp[((size_t)yy * BLUR_W + xx) * 4 + c]; k++;
                        }
                    out[((size_t)y * BLUR_W + x) * 4 + c] = (unsigned char)(sum / k);
                }
    }
    {   /* 0.8.7: the frosted card's look baked in (this copy is only used
         * for the cards): 30% dark tint, then the tabs' see-through white,
         * so a card is one layer on the RSX instead of three */
        static const int tint[3] = { 0x05, 0x06, 0x0A };
        int ai = (int)(TH_TAB_INACTIVE & 255u), keep = (255 - ai) * 179 / 255, add[3], i;
        for (c = 0; c < 3; c++) add[c] = tint[c] * 76 / 255 * (255 - ai) / 255 + ai;
        for (i = 0; i < BLUR_W * BLUR_H; i++)
            for (c = 0; c < 3; c++) {
                int v = out[i * 4 + c] * keep / 255 + add[c];
                out[i * 4 + c] = (unsigned char)(v > 255 ? 255 : v);
            }
    }
    return r_texture_update_rgba(tex, BLUR_W, BLUR_H, out);
}
void ui_set_stage(int bg_tex, int shapes_tex) { g_stage_tex = bg_tex; g_stage_shapes = shapes_tex; }
void ui_set_stage_highlight(int tex) { g_stage_hi = tex; }

static int g_stage_fx = -1;
void ui_set_stage_fx(int tex) { g_stage_fx = tex; }
static int g_stage_rib = -1;
void ui_set_stage_ribbons(int tex) { g_stage_rib = tex; }
static int g_stage_glow = -1;
void ui_set_stage_glow(int tex) { g_stage_glow = tex; }

/* one atlas element stretched over (x, y, w, h), tinted; flip = mirrored left-right */
static void stage_fx_flip(int el, float x, float y, float w, float h, int flip, uint32_t tint)
{
    const int *r = g_stage_fx_rect[el];
    float aw = (float)g_stage_fx_size[0], ah = (float)g_stage_fx_size[1];
    float u0 = ((float)r[0] + 0.5f) / aw, u1 = ((float)(r[0] + r[2]) - 0.5f) / aw;
    if (flip) { float tmp = u0; u0 = u1; u1 = tmp; }
    float v0 = ((float)r[1] + 0.5f) / ah, v1 = ((float)(r[1] + r[3]) - 0.5f) / ah;
    if ((tint & 255) == 0) return;
    r_quads_begin(g_stage_fx);
    r_qvtx(x, y, u0, v0, tint);
    r_qvtx(x + w, y, u1, v0, tint);
    r_qvtx(x + w, y + h, u1, v1, tint);
    r_qvtx(x, y + h, u0, v1, tint);
    r_quads_end();
}
static void stage_fx(int el, float x, float y, float w, float h, uint32_t tint) { stage_fx_flip(el, x, y, w, h, 0, tint); }

/* one cell of the STAGE_FX_DOTS grid, centered on (cx, cy) */
static void stage_dot(int cell, float cx, float cy, float sz, uint32_t tint)
{
    const int *r = g_stage_fx_rect[STAGE_FX_DOTS];
    float aw = (float)g_stage_fx_size[0], ah = (float)g_stage_fx_size[1];
    float cw = (float)r[2] / (float)STAGE_DOT_COLS, chh = (float)r[3] / (float)STAGE_DOT_ROWS;
    float x0 = (float)r[0] + (float)(cell % STAGE_DOT_COLS) * cw, y0 = (float)r[1] + (float)(cell / STAGE_DOT_COLS) * chh;
    float u0 = (x0 + 0.5f) / aw, u1 = (x0 + cw - 0.5f) / aw, v0 = (y0 + 0.5f) / ah, v1 = (y0 + chh - 0.5f) / ah;
    float h = sz * 0.5f, w = d_xu(sz) * 0.5f;
    if ((tint & 255) == 0) return;
    r_quads_begin(g_stage_fx);
    r_qvtx(cx - w, cy - h, u0, v0, tint);
    r_qvtx(cx + w, cy - h, u1, v0, tint);
    r_qvtx(cx + w, cy + h, u1, v1, tint);
    r_qvtx(cx - w, cy + h, u0, v1, tint);
    r_quads_end();
}

/* 0..1 from an integer (stable per particle and per life) */
static float stage_rand(unsigned n)
{
    n ^= n >> 16; n *= 0x7feb352du; n ^= n >> 15; n *= 0x846ca68bu; n ^= n >> 16;
    return (float)(n & 0xFFFFFFu) / 16777216.0f;
}

/* Particles, each on its own: born at a random spot, it fades in, drifts and
 * rises at a pace set by its depth (near = bigger, faster, brighter),
 * sways and twinkles, fades out and is born again somewhere else. */
#define STAGE_N_SPARK 80
#define STAGE_N_GLOW  30
static void stage_particles(float t, float alpha, float hy, uint32_t lite)
{
    int i, n = STAGE_N_SPARK + STAGE_N_GLOW;
    for (i = 0; i < n; i++) {
        int kind = i < STAGE_N_GLOW ? 1 : 0;              /* glow dots drawn first */
        unsigned seed = (unsigned)i * 7919u + 17u;
        float life = 7.0f + 7.0f * stage_rand(seed);
        float tt = t + life * stage_rand(seed + 1u) + 1000.0f;
        float cyc = floorf(tt / life), ph = tt / life - cyc;
        unsigned cs = seed ^ ((unsigned)cyc * 2654435761u);
        float z = stage_rand(cs + 3u), age = ph * life;
        float dir = stage_rand(cs + 6u) < 0.5f ? -1.0f : 1.0f;
        float x = W() * (-0.05f + 1.10f * stage_rand(cs + 4u)) + dir * W() * (0.003f + 0.010f * z) * age
                  + H() * 0.012f * z * sinf(t * (0.35f + 0.4f * stage_rand(cs + 7u)) + 6.28f * stage_rand(cs + 8u));
        float y = hy * (0.04f + 0.92f * stage_rand(cs + 5u)) - H() * (0.003f + 0.010f * z) * age;
        float env = sinf(3.14159f * ph), sz, al, tw;
        int cell;
        env = env * env * (3.0f - 2.0f * env);                       /* soft in and out */
        if (kind == 0) {                                             /* spark: tiny, sharp, twinkling */
            tw = 0.5f + 0.5f * sinf(t * (1.5f + 3.0f * stage_rand(cs + 9u)) + 6.28f * stage_rand(cs + 10u));
            sz = H() * (0.016f + 0.028f * z);
            al = (0.55f + 0.45f * z) * (0.35f + 0.65f * tw * tw);
            cell = STAGE_DOT_SPARK + (int)(stage_rand(cs + 11u) * STAGE_DOT_NSPARK);
        } else {                                                     /* glow dot: soft, breathing */
            tw = 0.75f + 0.25f * sinf(t * (0.6f + stage_rand(cs + 9u)) + 6.28f * stage_rand(cs + 10u));
            sz = H() * (0.024f + 0.036f * z);
            al = (0.40f + 0.45f * z) * tw;
            cell = STAGE_DOT_GLOW + (int)(stage_rand(cs + 11u) * STAGE_DOT_NGLOW);
        }
        if (cell >= STAGE_DOT_GLOW + STAGE_DOT_NGLOW) cell = STAGE_DOT_GLOW + STAGE_DOT_NGLOW - 1;
        stage_dot(cell, x, y, sz, sf_col_alpha(lite, alpha * al * env));
    }
}

typedef struct { unsigned char kind, angle; float x, y, size, alpha; } StageShape;
/* 1.5.0: angle 0 = the controller's symbols (kind 0 triangle, 1 circle, 2 cross,
 * 3 square), angle 1 = the glass objects (0 case, 1 ring, 2 gem, 3 cube) */
/* kind (1.4.2, tools/make_stage_own.py): 0 a game case, 1 a ring, 2 a gem, 3 a cube; angle: one of two views;
 * position as a fraction of the screen, size as a fraction of its height.
 * They float in the open sky beside the title, big ones at the outside. */
static const StageShape k_stage[] = {
    { 0, 0, 0.080f, 0.155f, 0.170f, 1.00f }, { 2, 0, 0.125f, 0.046f, 0.078f, 0.85f },   /* triangle, cross */
    { 2, 1, 0.205f, 0.262f, 0.068f, 0.70f }, { 0, 1, 0.032f, 0.325f, 0.070f, 0.60f },   /* gem, case */
    { 3, 0, 0.920f, 0.155f, 0.165f, 1.00f }, { 1, 0, 0.875f, 0.048f, 0.078f, 0.85f },   /* square, circle */
    { 3, 1, 0.795f, 0.262f, 0.068f, 0.70f }, { 1, 1, 0.968f, 0.325f, 0.066f, 0.60f },   /* cube, ring */
};

/* the UI color at full brightness (its largest channel at 255); White -> silver */
static uint32_t stage_tint(void)
{
    /* the colour it is going to (the composite is made once per colour; 0.8.5 crossfades them) */
    /* 0.8.9: the colour chosen, not the one on screen (accent_white() is "the UI is
     * White now": while the UI waited for the scene that kept the Stage making
     * a White scene, and the UI waited for ever: White -> Orange stuck) */
    uint32_t c = bg_col_of(BG_STAGE);           /* 1.6.1: Stage's own colour, whatever the UI colour */
    int r = (int)(c >> 24), g = (int)((c >> 16) & 255), b = (int)((c >> 8) & 255), m = r > g ? (r > b ? r : b) : (g > b ? g : b);
    if (m <= 0) return 0xFFFFFFFFu;
    return sf_rgba(r * 255 / m, g * 255 / m, b * 255 / m, 255);
}

/* ---- Stage, pre-composited (0.6.5) ------------------------------------
 * The base scene, its white-hot cores and its glow were three full-screen
 * blended layers, and each ribbon set three big ones; at 1080p that was
 * more than the RSX can fill in a frame. They are now combined on the CPU
 * into one opaque scene texture and one RGBA texture for both ribbon sets,
 * redone when the UI color changes (the tint is baked in). */
static const unsigned char *g_src_base, *g_src_rib, *g_src_glow;
static int g_src_bw, g_src_bh, g_src_rw, g_src_rh, g_src_gw, g_src_gh;
static int g_stage_baked;          /* 1: TEX_STAGE / TEX_STAGE_RIB hold the composites */
static float g_intro_shapes = 1.0f, g_intro_parts = 1.0f;   /* loading reveal: shapes / particles fading in */
static uint32_t g_baked_tint;
static unsigned char *g_bake_buf;
static size_t g_bake_cap;
static unsigned char *g_prep_glow;     /* bw x bh: 0.55 x glow over the scene */
static unsigned char *g_prep_rib;      /* rw x rh/2 x 4: A, wg, wb, wc (0..255) */
static int g_job_phase = -1, g_job_row, g_prepared;   /* the composite job (stage_job) */
/* 0.8.5: the previous colour's composites while the new ones fade in */
static int g_stage_prev_tex = -1, g_stage_prev_rib = -1, g_stage_xfade_off;
static uint32_t g_stage_prev_tint;   /* 0.8.8: the colour fading out (the shapes and lights follow the scene) */
static double g_stage_xfade_t0;
static void stage_make_blur(void);

void ui_set_stage_sources(const unsigned char *base, int bw, int bh, const unsigned char *rib, int rw, int rh,
                          const unsigned char *glow, int gw, int gh)
{
    g_src_base = base; g_src_bw = bw; g_src_bh = bh;
    g_src_rib = rib; g_src_rw = rw; g_src_rh = rh;
    g_src_glow = glow; g_src_gw = gw; g_src_gh = gh;
    g_stage_baked = 0;
    free(g_prep_glow); free(g_prep_rib);
    g_prep_glow = g_prep_rib = NULL;
    g_prepared = 0;
    g_job_phase = -1;
}

int ui_stage_baked(void) { return g_stage_baked; }
uint32_t ui_accent_now(void) { return accent(); }
static uint32_t g_stage_shown;
uint32_t ui_stage_shown_tint(void) { return g_stage_shown; }   /* tests */
uint32_t ui_stage_target_tint(void) { return stage_tint(); }

/* Upsample the glow map (bilinear, fixed point: no int<->float conversions,
 * which stall the PS3's PPU) from region gx0..gx0+gw_r, gy0..gy0+gh_r (in
 * 1/256 glow pixels) to w x h, scaled by k/256. */
static void glow_resample(unsigned char *out, int w, int h, int gx0, int gw_r, int gy0, int gh_r, int k, int y_from, int y_to)
{
    int x, y;
    for (y = y_from; y < y_to && y < h; y++) {
        int gy = gy0 + (int)(((long long)(2 * y + 1) * gh_r) / (2 * h)) - 128, y0, y1, fy;
        if (gy < 0) gy = 0;
        y0 = gy >> 8; fy = gy & 255;
        if (y0 >= g_src_gh - 1) { y0 = g_src_gh - 1; fy = 0; }
        y1 = y0 + 1 < g_src_gh ? y0 + 1 : y0;
        for (x = 0; x < w; x++) {
            int gx = gx0 + (int)(((long long)(2 * x + 1) * gw_r) / (2 * w)) - 128, x0, x1, fx, a, b, v;
            const unsigned char *r0, *r1;
            if (gx < 0) gx = 0;
            x0 = gx >> 8; fx = gx & 255;
            if (x0 >= g_src_gw - 1) { x0 = g_src_gw - 1; fx = 0; }
            x1 = x0 + 1 < g_src_gw ? x0 + 1 : x0;
            r0 = g_src_glow + y0 * g_src_gw; r1 = g_src_glow + y1 * g_src_gw;
            a = r0[x0] * (256 - fx) + r0[x1] * fx;
            b = r1[x0] * (256 - fx) + r1[x1] * fx;
            v = (a * (256 - fy) + b * fy) >> 16;          /* 0..255 */
            v = (v * k) >> 8;
            out[(size_t)y * w + x] = (unsigned char)(v > 255 ? 255 : v);   /* 1.1: k may go past 256 */
        }
    }
}

/* 0.7.5: the composite is made by a job in small steps (rows), so a UI
 * Color change (or the first Stage composite after starting on another
 * background) never stalls a frame: the old composite stays on screen
 * until the new one is complete, then both textures are replaced at once.
 *   phase 0  colour-independent: the glow over the scene (0.55)
 *   phase 1  colour-independent: per ribbon pixel, the weights of glow /
 *            body / core in one "over" layer
 *   phase 2  the scene in the job's tint
 *   phase 3  the ribbons in the job's tint, then both textures are updated */
/* 1.1: the light streaks glow: their halo is baked in stronger (0.55 before;
 * past 1.0 the faint edges of the glow map reach out further). Drawing it as
 * extra layers every frame cost the PS3 a third of its frame rate. */
#define STAGE_RIB_GLOW  560
#define STAGE_JOB_STEPS 8           /* a phase takes about this many frames (0.8.7: 12; the steps are cheaper now) */
static unsigned char *g_bake_rib, *g_gl_tmp;
static uint32_t g_job_tint;
static unsigned char g_job_lut[256][3];
static int g_job_lite[3];

static int stage_alloc(void)
{
    int rw = g_src_rw, rh = g_src_rh / 2, half = rw / 2;
    size_t need_b = (size_t)g_src_bw * g_src_bh * 4u;
    if (!g_prep_glow) g_prep_glow = (unsigned char *)malloc((size_t)g_src_bw * g_src_bh);
    if (!g_prep_rib) g_prep_rib = (unsigned char *)malloc((size_t)rw * rh * 4u);
    if (!g_gl_tmp) g_gl_tmp = (unsigned char *)malloc((size_t)half * rh * 2u);
    if (!g_bake_rib) g_bake_rib = (unsigned char *)malloc((size_t)rw * rh * 4u);
    if (g_bake_cap < need_b) {
        free(g_bake_buf);
        g_bake_buf = (unsigned char *)malloc(need_b);
        g_bake_cap = g_bake_buf ? need_b : 0;
    }
    return g_prep_glow && g_prep_rib && g_gl_tmp && g_bake_rib && g_bake_buf;
}

static void stage_job_tint(uint32_t tint)
{
    int tr = (int)(tint >> 24), tg = (int)((tint >> 16) & 255), tb = (int)((tint >> 8) & 255), i;
    g_job_tint = tint;
    g_job_lite[0] = tr + (255 - tr) * 89 / 255;       /* lite: 35% white */
    g_job_lite[1] = tg + (255 - tg) * 89 / 255;
    g_job_lite[2] = tb + (255 - tb) * 89 / 255;
    /* black -> base (tint x brightness) -> white-hot cores (0.35) */
    for (i = 0; i < 256; i++) {
        float v = (float)i / 255.0f, hx = (float)i - 150.0f, hi = 0.0f, a, c[3];
        int k;
        if (hx > 0.0f) { hi = hx * hx / (105.0f * 105.0f); if (hi > 1.0f) hi = 1.0f; }   /* = stage_highlight */
        a = 0.35f * hi;
        c[0] = (float)tr / 255.0f * v; c[1] = (float)tg / 255.0f * v; c[2] = (float)tb / 255.0f * v;
        for (k = 0; k < 3; k++) g_job_lut[i][k] = (unsigned char)((c[k] + (1.0f - c[k]) * a) * 255.0f + 0.5f);
    }
}

/* one step of the job (all of it when sync); returns 1 when the textures
 * hold `tint` */
/* 0.8.7: x / 255 without a division (exact for |x| <= 255 * 255; the PPU divides slowly) */
static int div255(int x) { return x >= 0 ? (x + 1 + (x >> 8)) >> 8 : -((-x + 1 + (-x >> 8)) >> 8); }
static unsigned int g_inv24[256];   /* ceil(2^24 / A), made once */

static int stage_job(uint32_t tint, int sync)
{
    int rw = g_src_rw, rh = g_src_rh / 2, half = rw / 2;
    int split = (int)((float)g_src_gh * STAGE_GLOW_SPLIT + 0.5f);   /* glow rows 0..split: the scene */
    if (!g_src_base || !g_src_rib || !g_src_glow) return 0;
    if (g_stage_baked && g_baked_tint == tint && g_job_phase < 0) return 1;
    if (g_job_phase < 0 || (g_job_phase >= 2 && g_job_tint != tint)) {     /* start, or restart in the new tint */
        if (!stage_alloc()) {        /* no memory: the layered drawing, from the brightness maps */
            if (r_texture_upload_alpha(TEX_STAGE, g_src_bw, g_src_bh, g_src_base) == 0) g_stage_tex = TEX_STAGE;
            g_stage_baked = 0;
            g_src_base = NULL;
            return 0;
        }
        g_job_phase = g_prepared ? 2 : 0;
        g_job_row = 0;
    }
    if (g_job_tint != tint || g_job_phase < 2) stage_job_tint(tint);
    if (!g_inv24[1]) { int A; for (A = 1; A < 256; A++) g_inv24[A] = ((1u << 24) + (unsigned)A - 1u) / (unsigned)A; }
    do {
        int rows, y1, y, x, i;
        switch (g_job_phase) {
        case 0:                  /* the glow over the scene */
            rows = sync ? g_src_bh : (g_src_bh + STAGE_JOB_STEPS - 1) / STAGE_JOB_STEPS;
            y1 = g_job_row + rows;
            glow_resample(g_prep_glow, g_src_bw, g_src_bh, 0, g_src_gw * 256, 0, split * 256, 141, g_job_row, y1);
            g_job_row = y1;
            if (g_job_row >= g_src_bh) { g_job_phase = 1; g_job_row = 0; }
            break;
        case 1:                  /* ribbon weights: left | right set (glow columns 0..gw/2 | gw/2..gw, rows split..gh) */
            rows = sync ? rh : (rh + STAGE_JOB_STEPS - 1) / STAGE_JOB_STEPS;
            y1 = g_job_row + rows;
            if (y1 > rh) y1 = rh;
            for (i = 0; i < 2; i++)
                glow_resample(g_gl_tmp + (size_t)i * half * rh, half, rh, i * (g_src_gw / 2) * 256, (g_src_gw / 2) * 256,
                              split * 256, (g_src_gh - split) * 256, STAGE_RIB_GLOW, g_job_row, y1);
            for (y = g_job_row; y < y1; y++) {
                const unsigned char *body = g_src_rib + (size_t)y * rw, *core = g_src_rib + (size_t)(y + rh) * rw;
                for (i = 0; i < 2; i++) {
                    const unsigned char *gl = g_gl_tmp + (size_t)i * half * rh + (size_t)y * half;
                    for (x = 0; x < half; x++) {
                        int c = i * half + x;
                        int ag = gl[x], ab = body[c], ac = (core[c] * 217) >> 8;   /* 0.85 */
                        int qb = 255 - ab, qc = 255 - ac, qg = 255 - ag;
                        int wg = ag * qb / 255 * qc / 255, wb = ab * qc / 255, wc = ac;
                        int A = 255 - qg * qb / 255 * qc / 255;
                        unsigned char *o = g_prep_rib + ((size_t)y * rw + c) * 4u;
                        o[0] = (unsigned char)A; o[1] = (unsigned char)wg; o[2] = (unsigned char)wb; o[3] = (unsigned char)wc;
                    }
                }
            }
            g_job_row = y1;
            if (g_job_row >= rh) { g_job_phase = 2; g_job_row = 0; g_prepared = 1; }
            break;
        case 2: {                /* the scene in the tint, glow on top (lite) */
            int lr = g_job_lite[0], lg = g_job_lite[1], lb = g_job_lite[2];
            rows = sync ? g_src_bh : (g_src_bh + STAGE_JOB_STEPS - 1) / STAGE_JOB_STEPS;
            y1 = g_job_row + rows;
            if (y1 > g_src_bh) y1 = g_src_bh;
            for (i = g_job_row * g_src_bw; i < y1 * g_src_bw; i++) {
                const unsigned char *c = g_job_lut[g_src_base[i]];
                int a = g_prep_glow[i];
                unsigned char *o = g_bake_buf + (size_t)i * 4u;
                o[0] = (unsigned char)(c[0] + div255((lr - c[0]) * a));
                o[1] = (unsigned char)(c[1] + div255((lg - c[1]) * a));
                o[2] = (unsigned char)(c[2] + div255((lb - c[2]) * a));
                o[3] = 255;
            }
            g_job_row = y1;
            if (g_job_row >= g_src_bh) { g_job_phase = 3; g_job_row = 0; }
            break;
        }
        case 3: {                /* ribbons: colour = (lite * wg + tint * wb + white * wc) / A */
            int lr = g_job_lite[0], lg = g_job_lite[1], lb = g_job_lite[2];
            int tr = (int)(g_job_tint >> 24), tg = (int)((g_job_tint >> 16) & 255), tb = (int)((g_job_tint >> 8) & 255);
            rows = sync ? rh : (rh + STAGE_JOB_STEPS - 1) / STAGE_JOB_STEPS;
            y1 = g_job_row + rows;
            if (y1 > rh) y1 = rh;
            for (i = g_job_row * rw; i < y1 * rw; i++) {
                const unsigned char *w = g_prep_rib + (size_t)i * 4u;
                unsigned char *o = g_bake_rib + (size_t)i * 4u;
                int A = w[0];
                if (A > 0) {
                    /* / A as a multiply: floor(n / A) = (n * ceil(2^24 / A)) >> 24, exact for n < 2^16 */
                    unsigned long long inv = g_inv24[A];
                    int r = (int)(((unsigned long long)(lr * w[1] + tr * w[2] + 255 * w[3]) * inv) >> 24),
                        g = (int)(((unsigned long long)(lg * w[1] + tg * w[2] + 255 * w[3]) * inv) >> 24),
                        b = (int)(((unsigned long long)(lb * w[1] + tb * w[2] + 255 * w[3]) * inv) >> 24);
                    o[0] = (unsigned char)(r > 255 ? 255 : r); o[1] = (unsigned char)(g > 255 ? 255 : g); o[2] = (unsigned char)(b > 255 ? 255 : b);
                } else {
                    o[0] = (unsigned char)lr; o[1] = (unsigned char)lg; o[2] = (unsigned char)lb;
                }
                o[3] = (unsigned char)A;
            }
            g_job_row = y1;
            if (g_job_row >= rh && !sync && g_stage_baked && !g_stage_xfade_off) {
                g_job_phase = 4;     /* 0.8.7: the uploads and the blur each on a frame of their own */
                g_job_row = 0;
                break;
            }
            if (g_job_row >= rh) {
                g_job_phase = -1;
                if (g_stage_baked && !g_stage_xfade_off) {
                    /* 0.8.5: a new colour: into the other pair, then the two crossfade */
                    int bs = g_stage_tex == TEX_STAGE ? TEX_STAGE_B : TEX_STAGE;
                    int br = g_stage_rib == TEX_STAGE_RIB ? TEX_STAGE_RIB_B : TEX_STAGE_RIB;
                    g_stage_prev_tex = g_stage_prev_rib = -1;          /* a crossfade still running ends now */
                    if (r_texture_update_rgba(bs, g_src_bw, g_src_bh, g_bake_buf) == 0 &&
                        r_texture_update_rgba(br, g_src_rw, rh, g_bake_rib) == 0) {
                        g_stage_prev_tex = g_stage_tex; g_stage_prev_rib = g_stage_rib; g_stage_prev_tint = g_baked_tint;
                        g_stage_tex = bs; g_stage_rib = br;
                        g_stage_xfade_t0 = g_ui_time;
                        g_baked_tint = g_job_tint;
                        stage_make_blur();
                        return g_baked_tint == tint;
                    }
                    g_stage_xfade_off = 1;                  /* no room for a second pair: change at once from now on */
                    log_printf("stage: no texture memory for colour crossfades, colours change at once");
                }
                if (r_texture_update_rgba(g_stage_tex >= 0 && g_stage_baked ? g_stage_tex : TEX_STAGE, g_src_bw, g_src_bh, g_bake_buf) == 0 &&
                    r_texture_update_rgba(g_stage_rib >= 0 && g_stage_baked ? g_stage_rib : TEX_STAGE_RIB, g_src_rw, rh, g_bake_rib) == 0) {
                    if (!g_stage_baked) { g_stage_tex = TEX_STAGE; g_stage_rib = TEX_STAGE_RIB; }
                    g_stage_baked = 1;
                    g_baked_tint = g_job_tint;
                    stage_make_blur();
                }
                return g_stage_baked && g_baked_tint == tint;
            }
            break;
        }
        case 4:                  /* the new scene into the other texture (not on screen) */
        case 5: {                /* the new ribbons, then the crossfade starts */
            /* 0.8.9: in slices over a few frames (one 1280x720 upload took a
             * whole 50 ms frame on the PPU) */
            int bs = g_stage_tex == TEX_STAGE ? TEX_STAGE_B : TEX_STAGE;
            int br = g_stage_rib == TEX_STAGE_RIB ? TEX_STAGE_RIB_B : TEX_STAGE_RIB;
            int th = g_job_phase == 4 ? g_src_bh : rh, steps = g_job_phase == 4 ? 4 : 2, rc;
            int y0 = g_job_row, y1n = sync ? th : sf_clampi(y0 + (th + steps - 1) / steps, 0, th);
            g_stage_prev_tex = g_stage_prev_rib = -1;          /* a crossfade still running ends now */
            rc = g_job_phase == 4 ? r_texture_update_rgba_rows(bs, g_src_bw, g_src_bh, y0, y1n, g_bake_buf)
                                  : r_texture_update_rgba_rows(br, g_src_rw, rh, y0, y1n, g_bake_rib);
            if (rc < 0) {
                g_stage_xfade_off = 1;                  /* no room for a second pair: change at once from now on */
                log_printf("stage: no texture memory for colour crossfades, colours change at once");
                g_job_phase = 3; g_job_row = rh;        /* finish the old way (both into the shown pair) */
                break;
            }
            g_job_row = rc == 1 ? th : y1n;
            if (g_job_row < th) break;
            g_job_row = 0;
            if (g_job_phase == 4) { g_job_phase = 5; break; }
            /* 0.9.5: the cards' blurred copy too, into its other texture, so it
             * crossfades with the scene (it switched a frame later, at once) */
            {
                int nb = g_stage_blur == TEX_STAGE_BLUR ? TEX_STAGE_BLUR_B : TEX_STAGE_BLUR;
                if (g_bake_buf && ui_make_blur(g_bake_buf, g_src_bw, g_src_bh, nb) == 0) { g_stage_blur_prev = g_stage_blur; g_stage_blur = nb; }
                else stage_make_blur();
            }
            g_stage_prev_tex = g_stage_tex; g_stage_prev_rib = g_stage_rib; g_stage_prev_tint = g_baked_tint;
            g_stage_tex = bs; g_stage_rib = br;
            g_stage_xfade_t0 = g_ui_time;
            g_baked_tint = g_job_tint;
            g_job_phase = -1;
            return g_baked_tint == tint;
        }
        case 6:                  /* (0.9.4 and before: the blurred copy on a frame of its own) */
            g_job_phase = -1;
            return g_baked_tint == tint;
        default:
            g_job_phase = -1;
            return 0;
        }
    } while (sync);
    return 0;
}

static void stage_make_blur(void)
{
    int t = g_stage_blur >= 0 ? g_stage_blur : TEX_STAGE_BLUR;
    if (g_bake_buf && ui_make_blur(g_bake_buf, g_src_bw, g_src_bh, t) == 0) { g_stage_blur = t; g_stage_blur_prev = -1; }
}

/* 0.9.5: how far a Stage colour crossfade is (1 = none running), eased */
static float stage_xf(void)
{
    float xf;
    if (g_stage_prev_tex < 0) return 1.0f;
    xf = (float)((g_ui_time - g_stage_xfade_t0) / COLOR_FADE_TIME);
    if (xf >= 1.0f || xf < 0.0f) return 1.0f;
    return xf * xf * (3.0f - 2.0f * xf);
}

/* everything at once (loading screen, or Stage shown with nothing made yet) */
static void stage_bake(uint32_t tint) { stage_job(tint, 1); }

static void bg_stage(float t, float alpha)
{
    uint32_t tint = stage_tint(), lite = sf_col_mix(tint, 0xFFFFFFFFu, 0.35f);
    float hy = H() * LY_HORIZON_Y, xf = 1.0f;
    int i;
    if (g_src_base && !g_stage_baked) stage_bake(tint);              /* nothing to show yet: now */
    else if (g_src_base && (g_baked_tint != tint || g_job_phase >= 0)) stage_job(tint, 0);  /* new colour: in steps, the old one meanwhile
                                                                    (0.8.8: and its last step, the cards' blur: it was skipped) */
    if (g_stage_prev_tex >= 0) {           /* 0.8.5: a colour change crossfades */
        xf = (float)((g_ui_time - g_stage_xfade_t0) / COLOR_FADE_TIME);
        if (xf >= 1.0f || xf < 0.0f) { g_stage_prev_tex = g_stage_prev_rib = -1; xf = 1.0f; }
        else xf = xf * xf * (3.0f - 2.0f * xf);
    }
    if (g_stage_baked) {
        /* 0.8.8: everything drawn over the scene takes the scene's colour as
         * shown (the old one while the new one is made, then the crossfade);
         * they used to jump to the new colour first */
        tint = sf_col_mix(g_stage_prev_tex >= 0 ? g_stage_prev_tint : g_baked_tint, g_baked_tint, xf);
        lite = sf_col_mix(tint, 0xFFFFFFFFu, 0.35f);
    }
    g_stage_shown = tint;
    if (g_stage_baked) {
        /* one opaque layer: no blending, so the RSX doesn't read the screen back */
        if (xf < 1.0f) {
            if (alpha >= 0.999f) r_set_blend(0);
            d_image(g_stage_prev_tex, 0, 0, W(), H(), sf_col_alpha(0xFFFFFFFFu, alpha));
            if (alpha >= 0.999f) r_set_blend(1);
            d_image(g_stage_tex, 0, 0, W(), H(), sf_col_alpha(0xFFFFFFFFu, alpha * xf));
        } else {
            if (alpha >= 0.999f) r_set_blend(0);
            d_image(g_stage_tex, 0, 0, W(), H(), sf_col_alpha(0xFFFFFFFFu, alpha));
            if (alpha >= 0.999f) r_set_blend(1);
        }
    } else {
    /* base scene: brightness tinted with the UI color, white-hot cores on top */
    d_rect(0, 0, W(), H(), sf_col_alpha(0x000000FFu, alpha));
    d_image(g_stage_tex, 0, 0, W(), H(), sf_col_alpha(tint, alpha));
    if (g_stage_hi >= 0) d_image(g_stage_hi, 0, 0, W(), H(), sf_col_alpha(0xFFFFFFFFu, 0.35f * alpha));
    }
    /* glow: soft halos around the lights, breathing slowly */
    if (g_stage_glow >= 0 && !g_stage_baked)
        d_image_rot(g_stage_glow, W() * 0.5f, H() * 0.5f, W() * PA(), H(), 0.0f, 0.0f, 1.0f, 0.0f, STAGE_GLOW_SPLIT,
                    sf_col_alpha(lite, alpha * (0.55f + 0.15f * sinf(t * 0.45f))));
    /* light ribbons: the left and right wave sets sway, tilt and breathe on
     * their own (slightly oversized so their outer edges never show) */
    if (g_stage_rib >= 0) {
        for (i = 0; i < 2; i++) {
            float ph = (float)i * 2.3f, sgn = i ? 1.0f : -1.0f;
            float sx = 1.07f + 0.02f * sinf(t * 0.08f + ph), sy = 1.06f + 0.03f * sinf(t * 0.06f + ph * 1.7f);
            /* d_image_rot takes widths in vertical units (it rotates a true
             * shape), so a width measured in screen x units is scaled by PA() */
            float w = W() * (1.0f - STAGE_RIB_SPLIT) * sx * PA(), h = hy * sy;
            float cx = W() * (0.5f + sgn * (0.5f - (1.0f - STAGE_RIB_SPLIT) * 0.5f)) + sgn * W() * 0.01f
                       + W() * 0.012f * sinf(t * 0.05f + ph);
            /* bob only upward, and kept clear of the horizon even when tilted */
            float cy = hy - h * 0.5f - H() * (0.022f + 0.012f * (1.0f + sinf(t * 0.09f + ph * 1.4f)));
            float ang = sgn * 0.015f * sinf(t * 0.07f + ph);
            float al = alpha * (0.80f + 0.20f * sinf(t * 0.21f + ph));
            float u0 = (float)i * 0.5f;
            if (g_stage_baked) {      /* glow, body and core in one texture */
                if (xf < 1.0f && g_stage_prev_rib >= 0)
                    d_image_rot(g_stage_prev_rib, cx, cy, w, h, ang, u0, u0 + 0.5f, 0.0f, 1.0f, sf_col_alpha(0xFFFFFFFFu, al * (1.0f - xf)));
                d_image_rot(g_stage_rib, cx, cy, w, h, ang, u0, u0 + 0.5f, 0.0f, 1.0f, sf_col_alpha(0xFFFFFFFFu, al * xf));
                continue;
            }
            if (g_stage_glow >= 0)    /* the ribbons' own glow moves with them */
                d_image_rot(g_stage_glow, cx, cy, w, h, ang, u0, u0 + 0.5f, STAGE_GLOW_SPLIT, 1.0f, sf_col_alpha(lite, al * 0.55f));
            d_image_rot(g_stage_rib, cx, cy, w, h, ang, u0, u0 + 0.5f, 0.0f, 0.5f, sf_col_alpha(tint, al));
            d_image_rot(g_stage_rib, cx, cy, w, h, ang, u0, u0 + 0.5f, 0.5f, 1.0f, sf_col_alpha(0xFFFFFFFFu, al * 0.85f));
        }
    }
    if (g_stage_fx >= 0) {
        /* horizon: a bright line breathing along it, glows pulsing at the floor
         * lights */
        {
            static const float lx[4] = { 0.10f, 0.28f, 0.72f, 0.90f };   /* 1.4.2: tools/make_stage_own.py LIGHTS_X */
            float lw = W() * 1.05f, lh = H() * 0.05f;
            stage_fx(STAGE_FX_LINE, W() * 0.5f - lw * 0.5f, hy - lh * 0.5f, lw, lh,
                     sf_col_alpha(lite, alpha * (0.45f + 0.15f * sinf(t * 0.3f))));
            for (i = 0; i < 4; i++) {
                float p = 0.75f + 0.25f * sinf(t * (0.5f + 0.13f * (float)i) + (float)i * 2.4f);
                float fw = W() * 0.22f * p, fh = H() * 0.07f * p;
                stage_fx(STAGE_FX_GLOW, W() * lx[i] - fw * 0.5f, hy - fh * 0.5f, fw, fh, sf_col_alpha(lite, alpha * 0.75f * p));
            }
        }
        stage_particles(t, alpha * g_intro_parts, hy, lite);
        /* fog hugging the floor: three seamless layers at different depths drifting
         * at their own slow pace (near = bigger, faster), each thickening and
         * thinning over time; a far, thin veil also lies across the horizon */
        {
            static const struct { float w, h, y, sp, a, ph; } fl[3] = {
                { 1.70f, 0.12f, -0.035f,  0.0040f, 0.42f, 0.0f },   /* veil on the horizon */
                { 1.35f, 0.20f,  0.045f, -0.0060f, 0.38f, 2.1f },   /* mid floor */
                { 1.10f, 0.30f,  0.170f,  0.0095f, 0.30f, 4.3f },   /* near floor */
            };
            uint32_t fc = sf_col_mix(tint, 0xFFFFFFFFu, 0.45f);
            for (i = 0; i < 3; i++) {
                float tw = W() * fl[i].w, th = H() * fl[i].h;
                float y = hy + H() * fl[i].y - th * 0.5f + H() * 0.006f * sinf(t * 0.05f + fl[i].ph);
                float off = fmodf(t * W() * fl[i].sp, tw), x;
                float al = alpha * fl[i].a * (0.80f + 0.20f * sinf(t * 0.07f + fl[i].ph));
                if (off > 0.0f) off -= tw;
                for (x = off; x < W(); x += tw) stage_fx(STAGE_FX_MIST, x, y, tw, th, sf_col_alpha(fc, al));
            }
        }
    }
    if (g_stage_shapes < 0) return;
    /* the shapes float, bob, tilt and breathe, each at its own pace */
    for (i = 0; i < (int)(sizeof(k_stage) / sizeof(k_stage[0])); i++) {
        const StageShape *s = &k_stage[i];
        float p = (float)i * 1.7f, k = 0.5f + s->size * 2.5f;                 /* big = near: moves more */
        float sz = s->size * H();
        float cx = W() * (s->x + 0.012f * k * sinf(t * 0.11f + p) + 0.005f * sinf(t * 0.29f + p * 2.1f));
        float cy = H() * (s->y + 0.018f * k * sinf(t * 0.15f + p * 1.3f) + 0.08f * (1.0f - g_intro_shapes));   /* drift in from below */
        float ang = 0.14f * sinf(t * 0.09f + p) + 0.04f * sinf(t * 0.23f + p * 0.7f);
        float sc = 1.0f + 0.05f * sinf(t * 0.19f + p * 1.9f);
        float al = s->alpha * (0.82f + 0.18f * sinf(t * 0.35f + p * 2.7f)) * alpha * g_intro_shapes;
        float u0 = (float)s->kind * 0.25f, u1 = u0 + 0.25f, v0 = (float)s->angle * 0.5f;
        /* cells are 256x224: keep that shape */
        float w = sz * sc * (256.0f / 224.0f), h = sz * sc;
        d_image_rot(g_stage_shapes, cx, cy, w, h, ang, u0, u1, v0, v0 + 0.25f, sf_col_alpha(tint, al));            /* glass */
        d_image_rot(g_stage_shapes, cx, cy, w, h, ang, u0, u1, v0 + 0.25f, v0 + 0.5f, sf_col_alpha(0xFFFFFFFFu, al * 0.9f));  /* edges */
    }
}

/* ---- 1.6.1: the theme pictures, animated ----------------------------------
 * Each theme picture (USRDIR/themes, tools/make_theme_bgs.py) is the still
 * part of its scene; what moves is drawn over it here, from the picture's
 * name: rising bubbles, breathing light rays, a scrolling neon grid,
 * turning rings, drifting clouds, swaying aurora, flowing glass waves, a
 * chrome shine. A few dozen small soft quads and thin strips each. */
enum { TA_NONE = 0, TA_CHROME, TA_GRID, TA_HOLO, TA_RINGS, TA_MEADOW, TA_BUBBLES, TA_AURORA, TA_WAVES };

static int theme_anim_kind(const char *pic)
{
    static const struct { const char *name; int kind; } k[] = {
        { "Y2K - Liquid Chrome.", TA_CHROME }, { "Y2K - Cyber Grid.", TA_GRID }, { "Y2K - Holo Bubbles.", TA_HOLO },
        { "Y2K - Tech Rings.", TA_RINGS }, { "Aero - Sky Meadow.", TA_MEADOW }, { "Aero - Bubbles.", TA_BUBBLES },
        { "Aero - Aurora.", TA_AURORA }, { "Aero - Glass Waves.", TA_WAVES },
    };
    size_t i;
    if (!pic) return TA_NONE;
    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++)
        if (strncmp(pic, k[i].name, strlen(k[i].name)) == 0) return k[i].kind;
    return TA_NONE;
}

/* a four-point star: two thin rays and a glow */
static void star4(float x, float y, float s, uint32_t c, float al)
{
    if (al <= 0.003f) return;
    d_blob_ellipse(x, y, s, s * 0.055f, sf_col_alpha(c, 0.80f * al));
    d_blob_ellipse(x, y, s * 0.055f, s, sf_col_alpha(c, 0.80f * al));
    d_blob(x, y, s * 0.30f, sf_col_alpha(c, 0.45f * al));
}

/* a twinkle: 0..1, now and then */
static float twinkle(float t, uint32_t i)
{
    float s = sinf(t * (0.55f + 0.9f * hash01(i * 3u + 1u)) + 6.2832f * hash01(i * 5u + 7u));
    return smooth01(s * 1.6f - 0.4f);
}

/* soft beams of light from above, breathing: n of them around x0 */
static void ta_rays(float t, float alpha, int n, float x0, float spread, float lean, uint32_t c, float k)
{
    int i;
    for (i = 0; i < n; i++) {
        float h = hash01((uint32_t)i * 7u + 5u);
        float cx = W() * (x0 + spread * ((float)i / (float)(n > 1 ? n - 1 : 1) - 0.5f) + 0.015f * sinf(t * 0.05f + (float)i * 1.3f));
        float wt = W() * (0.010f + 0.012f * h), wb = W() * (0.045f + 0.050f * h), sl = W() * lean * (0.8f + 0.4f * h);
        float al = k * alpha * (0.35f + 0.65f * smooth01(0.5f + 0.5f * sinf(t * (0.16f + 0.14f * h) + (float)i * 1.9f)));
        float yb = H() * (0.75f + 0.20f * h);
        uint32_t on = sf_col_alpha(c, al), off = sf_col_alpha(c, 0.0f);
        if (al <= 0.003f) continue;
        r_strip_begin();                 /* left half: clear edge to the bright middle */
        r_vtx(cx - wt, 0.0f, off); r_vtx(cx, 0.0f, on);
        r_vtx(cx + sl - wb, yb, off); r_vtx(cx + sl, yb, off);
        r_tris_end();
        r_strip_begin();                 /* right half */
        r_vtx(cx, 0.0f, on); r_vtx(cx + wt, 0.0f, off);
        r_vtx(cx + sl, yb, off); r_vtx(cx + sl + wb, yb, off);
        r_tris_end();
    }
}

/* Frutiger Aero bubble: clear glass, a bright rim on the lit side, a
 * highlight, a glint below */
static void aero_bubble(float cx, float cy, float r, float al)
{
    d_disc(cx, cy, r, sf_col_alpha(0xE8FFFFFFu, 0.07f * al));
    d_arc(cx, cy, r, r * 0.06f, 0.0f, 6.2832f, sf_col_alpha(0xE8FFFFFFu, 0.40f * al));
    d_arc(cx, cy, r * 0.97f, r * 0.10f, -2.8f, -0.9f, sf_col_alpha(0xFFFFFFFFu, 0.55f * al));
    d_blob_ellipse(cx - d_xu(r * 0.30f), cy - r * 0.44f, r * 0.36f, r * 0.16f, sf_col_alpha(0xFFFFFFFFu, 0.80f * al));
    d_blob_ellipse(cx + d_xu(r * 0.20f), cy + r * 0.55f, r * 0.30f, r * 0.09f, sf_col_alpha(0xBFF8FFFFu, 0.35f * al));
}

/* rising, wobbling, in three depths: n of them; holo: rainbow film rims */
static void ta_bubbles_rise(float t, float alpha, int n, float speed, int holo)
{
    int i;
    for (i = 0; i < n; i++) {
        float z = 0.25f + 0.75f * hash01((uint32_t)i * 13u + 3u);
        float r = H() * (holo ? 0.030f + 0.085f * z : 0.014f + 0.060f * z), sp = speed * (0.5f + 0.9f * z);
        float y = 1.18f - fmodf(hash01((uint32_t)i * 17u + 5u) * 1.4f + t * sp, 1.40f);
        float x = 0.03f + 0.94f * hash01((uint32_t)i * 19u + 7u) + 0.025f * sinf(t * (0.35f + 0.4f * z) + (float)i * 2.1f);
        float edge = smooth01(sf_minf(y + 0.15f, 1.15f - y) * 4.0f), al = alpha * (0.45f + 0.55f * z) * edge;
        float cx = W() * x, cy = H() * y;
        if (al <= 0.003f) continue;
        if (!holo) { aero_bubble(cx, cy, r, al); continue; }
        {   /* the soap film's colours turning round the rim */
            static const uint32_t film[3] = { 0xFFB2E6FFu, 0xA6F2FFFFu, 0xFFF0A6FFu };
            float a0 = t * (0.25f + 0.2f * z) + (float)i;
            int k;
            d_disc(cx, cy, r, sf_col_alpha(0xFFFFFFFFu, 0.06f * al));
            for (k = 0; k < 3; k++)
                d_arc(cx, cy, r, r * 0.075f, a0 + 2.0944f * (float)k, a0 + 2.0944f * (float)(k + 1), sf_col_alpha(film[k], 0.62f * al));
            d_blob_ellipse(cx - d_xu(r * 0.32f), cy - r * 0.40f, r * 0.34f, r * 0.15f, sf_col_alpha(0xFFFFFFFFu, 0.85f * al));
        }
    }
}

/* Liquid Chrome: the picture drifts a little (it is drawn slightly zoomed),
 * a shine sweeps across now and then, the highlights twinkle */
static void ta_chrome_picture(float t, float alpha)
{
    float zu = 0.952f, zv = 0.952f;
    float u0 = (1.0f - zu) * (0.5f + 0.5f * sinf(t * 0.043f)), v0 = (1.0f - zv) * (0.5f + 0.5f * sinf(t * 0.031f + 1.3f));
    d_tex_tilt(g_bg_tex, u0, u0 + zu, v0, v0 + zv, 0.0f, 0.0f, H(), W(), 0.0f, H(), sf_col_alpha(0xFFFFFFFFu, alpha));
}

static void ta_chrome(float t, float alpha)
{
    static const float k_sp[6][3] = { { 0.16f, 0.24f, 70 }, { 0.86f, 0.28f, 90 }, { 0.60f, 0.16f, 45 },
                                      { 0.92f, 0.74f, 55 }, { 0.08f, 0.82f, 40 }, { 0.44f, 0.82f, 35 } };
    float p = fmodf(t / 9.0f, 1.0f);
    int i;
    if (p < 0.45f) {                     /* the shine: a slanted band crossing in 4 s, then a rest */
        float u = p / 0.45f, cx = W() * (-0.25f + 1.5f * u), w = W() * 0.09f, sl = W() * 0.22f;
        float al = 0.13f * alpha * sinf(u * 3.14159f);
        uint32_t on = sf_col_alpha(0xEAF4FFFFu, al), off = sf_col_alpha(0xEAF4FFFFu, 0.0f);
        r_strip_begin();
        r_vtx(cx - w + sl, 0.0f, off); r_vtx(cx - w, H(), off);
        r_vtx(cx + sl, 0.0f, on); r_vtx(cx, H(), on);
        r_vtx(cx + w + sl, 0.0f, off); r_vtx(cx + w, H(), off);
        r_tris_end();
    }
    for (i = 0; i < 6; i++) {
        float tw = twinkle(t, (uint32_t)i + 40u);
        star4(W() * k_sp[i][0], H() * k_sp[i][1], H() * k_sp[i][2] / 1080.0f * (0.55f + 0.45f * tw) * 1.2f, 0xE6F2FFFFu, alpha * (0.25f + 0.75f * tw));
    }
}

/* Cyber Grid: the floor's lines run towards you; the orb's glint and the
 * stars twinkle */
static void ta_grid(float t, float alpha)
{
    float hz = H() * 0.60f, cx = W() * 0.5f, ph = fmodf(t * 0.45f, 1.0f);
    uint32_t c = 0x38C8FFFFu;
    int i;
    for (i = -12; i <= 12; i++) {        /* the lines along the floor: to the vanishing point */
        float xb = cx + (float)i * W() * 0.115f, xh = cx + (float)i * W() * 0.115f * 0.06f;
        float al = alpha * (0.55f - 0.025f * (float)(i < 0 ? -i : i));
        if (al <= 0.01f) continue;
        d_line(xh, hz, xb, H(), H() * 0.006f, sf_col_alpha(c, 0.14f * al));
        d_line(xh, hz, xb, H(), H() * 0.0018f, sf_col_alpha(0x9FE6FFFFu, 0.85f * al));
    }
    for (i = 0; i < 18; i++) {           /* the lines across: nearer and nearer */
        float z = ((float)i + 1.0f - ph) * 0.55f, y = hz + (H() - hz) * 0.9f / z;
        float al = alpha * expf(-z * 0.22f) * smooth01((y - hz) / (H() * 0.012f));
        if (y > H() + H() * 0.01f || al <= 0.01f) continue;
        d_line(0.0f, y, W(), y, H() * 0.007f / sf_maxf(z, 0.6f), sf_col_alpha(c, 0.16f * al));
        d_line(0.0f, y, W(), y, H() * 0.0022f / sf_maxf(z, 0.8f), sf_col_alpha(0x9FE6FFFFu, 0.85f * al));
    }
    d_blob_ellipse(cx, hz, W() * 0.42f * PA(), H() * 0.020f, sf_col_alpha(0x4FD2FFFFu, alpha * (0.22f + 0.10f * sinf(t * 0.9f))));
    star4(cx + H() * 210.0f / 1080.0f * 0.45f, H() * 0.42f - H() * 210.0f / 1080.0f * 0.55f,
          H() * 0.07f * (0.7f + 0.3f * twinkle(t, 3u)), 0xFFFFFFFFu, alpha * (0.5f + 0.5f * twinkle(t, 3u)));
    for (i = 0; i < 14; i++) {           /* stars */
        float x = hash01((uint32_t)i * 11u + 2u), y = 0.04f + 0.30f * hash01((uint32_t)i * 7u + 9u);
        d_blob(W() * x, H() * y, H() * 0.004f, sf_col_alpha(0xCFEFFFFFu, 0.8f * alpha * twinkle(t, (uint32_t)i + 60u)));
    }
}

/* Tech Rings: arcs turning at their own speeds, ticks, a pulse going out,
 * dots on their orbits */
static void ta_rings(float t, float alpha)
{
    float cx = W() * 0.62f, cy = H() * 0.48f, u = H() / 1080.0f;
    uint32_t c = 0x2C5F9EFFu, lite = 0xFFFFFFFFu;
    float p = fmodf(t / 4.0f, 1.0f), a;
    int i;
    d_arc(cx, cy, 120 * u, 4 * u, 0.0f, 6.2832f, sf_col_alpha(c, 0.75f * alpha));
    d_blob(cx, cy, 140 * u, sf_col_alpha(lite, (0.08f + 0.06f * sinf(t * 1.3f)) * alpha));
    for (i = 0; i < 3; i++) {
        a = t * 0.35f + 2.0944f * (float)i;
        d_arc(cx, cy, 180 * u, 2.5f * u, a, a + 1.2f, sf_col_alpha(c, 0.85f * alpha));
    }
    for (i = 0; i < 2; i++) {
        a = -t * 0.22f + 3.1416f * (float)i;
        d_arc(cx, cy, 240 * u, 8 * u, a, a + 1.9f, sf_col_alpha(c, 0.45f * alpha));
    }
    for (i = 0; i < 48; i++) {           /* the ticks, turning slowly */
        float ang = t * 0.06f + 6.2832f * (float)i / 48.0f, r0 = 256 * u, r1 = (i % 4 ? 268 : 276) * u;
        d_line(cx + d_xu(cosf(ang) * r0), cy + sinf(ang) * r0, cx + d_xu(cosf(ang) * r1), cy + sinf(ang) * r1, 2.2f * u,
               sf_col_alpha(c, 0.65f * alpha));
    }
    a = t * 0.12f;
    d_arc(cx, cy, 360 * u, 3 * u, a, a + 2.3f, sf_col_alpha(c, 0.60f * alpha));
    d_arc(cx, cy, 360 * u, 3 * u, a + 3.1f, a + 3.6f, sf_col_alpha(c, 0.60f * alpha));
    a = -t * 0.05f;
    d_arc(cx, cy, 520 * u, 10 * u, a, a + 2.6f, sf_col_alpha(c, 0.22f * alpha));
    d_arc(cx, cy, (130.0f + 470.0f * p) * u, 2 * u, 0.0f, 6.2832f, sf_col_alpha(lite, 0.55f * (1.0f - p) * alpha));   /* the pulse */
    for (i = 0; i < 3; i++) {            /* dots on their orbits */
        float rr = (i == 0 ? 300.0f : i == 1 ? 430.0f : 180.0f) * u, w = (i == 1 ? -0.18f : 0.30f) * (1.0f + 0.3f * (float)i);
        a = t * w + (float)i * 2.0f;
        d_disc(cx + d_xu(cosf(a) * rr), cy + sinf(a) * rr, 7 * u, sf_col_alpha(c, 0.85f * alpha));
        d_blob(cx + d_xu(cosf(a) * rr), cy + sinf(a) * rr, 22 * u, sf_col_alpha(lite, 0.45f * alpha));
    }
}

/* Sky Meadow: clouds drifting by, the sun's glint, seeds on the breeze */
static void ta_meadow(float t, float alpha)
{
    static const float k_puff[7][3] = { { 0.00f, 0.00f, 1.00f }, { -0.85f, 0.25f, 0.70f }, { 0.85f, 0.22f, 0.75f },
                                        { -0.40f, -0.30f, 0.80f }, { 0.45f, -0.25f, 0.72f }, { -1.45f, 0.40f, 0.50f }, { 1.40f, 0.38f, 0.55f } };
    int i, k;
    for (i = 0; i < 8; i++) {           /* spread along the sky, a little apart in height and speed */
        float s = H() * (0.045f + 0.035f * hash01((uint32_t)i * 5u + 1u)), sp = 0.0045f + 0.0025f * hash01((uint32_t)i * 7u + 2u);
        float x = -0.25f + fmodf(((float)i + 0.6f * hash01((uint32_t)i * 11u + 3u)) * (1.5f / 8.0f) + t * sp, 1.5f);
        float y = 0.05f + 0.20f * hash01((uint32_t)i * 13u + 4u);
        float al = alpha * (0.60f + 0.30f * hash01((uint32_t)i * 17u + 5u));
        d_blob_ellipse(W() * x, H() * y + s * 0.55f, s * 2.0f, s * 0.55f, sf_col_alpha(0xC9DDF2FFu, 0.45f * al));   /* the shaded underside */
        for (k = 0; k < 7; k++)
            d_blob(W() * x + d_xu(k_puff[k][0] * s), H() * y + k_puff[k][1] * s, s * k_puff[k][2] * 1.45f, sf_col_alpha(0xFFFFFFFFu, 0.85f * al));
        d_blob_ellipse(W() * x, H() * y + s * 0.30f, s * 1.9f, s * 0.50f, sf_col_alpha(0xFFFFFFFFu, 0.75f * al));
    }
    star4(W() * 0.78f, H() * 0.18f, H() * 0.13f * (0.85f + 0.15f * sinf(t * 0.7f)), 0xFFFFF2FFu, alpha * 0.65f);
    for (i = 0; i < 9; i++) {            /* seeds */
        float sp = 0.012f + 0.010f * hash01((uint32_t)i * 23u);
        float x = fmodf(hash01((uint32_t)i * 29u + 1u) + t * sp, 1.1f) - 0.05f;
        float y = 0.35f + 0.40f * hash01((uint32_t)i * 31u + 2u) + 0.03f * sinf(t * 0.8f + (float)i * 1.7f);
        d_blob(W() * x, H() * y, H() * 0.006f, sf_col_alpha(0xFFFFFFFFu, 0.7f * alpha));
    }
}

/* glossy glass waves flowing: a translucent band each, a bright crest */
static void ta_waves(float t, float alpha)
{
    enum { N = 48 };
    int k, i;
    for (k = 0; k < 4; k++) {
        static float xs[N + 1], ys[N + 1], yb[N + 1];
        float th = H() * (0.05f + 0.012f * (float)k), base = H() * (0.44f + 0.10f * (float)k);
        float a_fill = (0.24f + 0.04f * (float)k) * alpha;
        for (i = 0; i <= N; i++) {
            float u = (float)i / (float)N;
            xs[i] = W() * (u * 1.1f - 0.05f);
            ys[i] = base + H() * 0.06f * sinf(u * (3.2f + 0.7f * (float)k) + (float)k * 1.3f + t * (0.16f + 0.05f * (float)k))
                         + H() * 0.012f * sinf(u * 9.0f + (float)k - t * 0.40f) - th;
            yb[i] = ys[i] + 2.0f * th;
        }
        r_strip_begin();                 /* the band: lighter at its crest */
        for (i = 0; i <= N; i++) {
            r_vtx(xs[i], ys[i], sf_col_alpha(0xFFFFFFFFu, a_fill));
            r_vtx(xs[i], yb[i], sf_col_alpha(0xFFFFFFFFu, a_fill * 0.35f));
        }
        r_tris_end();
        edge_fade(xs, ys, N + 1, -AA_PX(2.0f), 0xFFFFFFFFu, NULL, 0.90f * alpha);   /* the crest, soft both ways */
        edge_fade(xs, ys, N + 1, +AA_PX(4.0f), 0xFFFFFFFFu, NULL, 0.90f * alpha);
        for (i = 0; i <= N; i++) yb[i] = ys[i] + th * 0.45f;
        edge_fade(xs, yb, N + 1, -th * 0.30f, 0xFFFFFFFFu, NULL, 0.22f * alpha);     /* a sheen inside */
    }
}

/* the aurora's curtains over the picture's sky, and stars */
static void ta_aurora(float t, float alpha)
{
    int i;
    for (i = 0; i < 18; i++) {
        float x = hash01((uint32_t)i * 11u + 4u), y = 0.03f + 0.55f * hash01((uint32_t)i * 13u + 9u);
        d_blob(W() * x, H() * y, H() * 0.0045f, sf_col_alpha(0xFFFFFFFFu, 0.7f * alpha * twinkle(t, (uint32_t)i + 80u)));
    }
    aurora_curtain(t, 0.40f, 0.20f, 0.0f, 0x36F0B0FFu, 0.55f * alpha);
    aurora_curtain(t, 0.50f, 0.17f, 2.1f, 0x1FB8FFFFu, 0.45f * alpha);
    aurora_curtain(t, 0.34f, 0.14f, 4.4f, 0x8CFF7AFFu, 0.30f * alpha);
}

static void theme_anim(int kind, float t, float alpha)
{
    switch (kind) {
    case TA_CHROME:  ta_chrome(t, alpha); break;
    case TA_GRID:    ta_grid(t, alpha); break;
    case TA_HOLO:
        ta_bubbles_rise(t, alpha, 9, 0.010f, 1);
        {
            static const float k_sp[6][2] = { { 0.12f, 0.18f }, { 0.86f, 0.22f }, { 0.70f, 0.80f }, { 0.22f, 0.75f }, { 0.50f, 0.10f }, { 0.93f, 0.60f } };
            int i;
            for (i = 0; i < 6; i++) {
                float tw = twinkle(t, (uint32_t)i + 20u);
                star4(W() * k_sp[i][0], H() * k_sp[i][1], H() * 0.065f * (0.5f + 0.5f * tw), 0xFFFFFFFFu, alpha * tw);
            }
        }
        break;
    case TA_RINGS:   ta_rings(t, alpha); break;
    case TA_MEADOW:  ta_meadow(t, alpha); break;
    case TA_BUBBLES:
        ta_rays(t, alpha, 6, 0.42f, 0.70f, 0.08f, 0xFFFFFFFFu, 0.13f);
        ta_bubbles_rise(t, alpha, 16, 0.016f, 0);
        break;
    case TA_AURORA:  ta_aurora(t, alpha); break;
    case TA_WAVES:   ta_waves(t, alpha); break;
    default: break;
    }
}

static void draw_background_as(const App *a, float alpha, int animated, int bg);
static void draw_background(const App *a, float alpha, int animated)
{
    draw_background_as(a, alpha, animated, a->mode == MODE_LOADING ? BG_ANIMATED : a->settings.background);
}

static void draw_background_as(const App *a, float alpha, int animated, int bg)
{
    float t = animated ? (float)a->time : 0.0f;
    g_bg_col = bg_col_of(bg);                   /* 1.6.1 */
    if (bg == BG_STAGE && (g_stage_tex >= 0 || g_src_base) && alpha >= 0.999f) { bg_stage(t, alpha); return; }   /* covers the screen */
    if (bg == BG_CUSTOM && g_bg_tex >= 0 && alpha >= 0.999f) {   /* 1.6.0: so does a picture: nothing under it */
        int kind = theme_anim_kind(a->bg_loaded);           /* 1.6.1: a theme picture moves */
        r_set_blend(0);
        if (kind == TA_CHROME) ta_chrome_picture(t, 1.0f);
        else d_image(g_bg_tex, 0, 0, W(), H(), 0xFFFFFFFFu);
        r_set_blend(1);
        theme_anim(kind, t, 1.0f);
        return;
    }
    d_rect_grad(0, 0, W(), H(), sf_col_alpha(TH_BG_TOP, alpha), sf_col_alpha(TH_BG_BOTTOM, alpha));
    if (bg == BG_STAGE && (g_stage_tex >= 0 || g_src_base)) { bg_stage(t, alpha); return; }
    if (bg == BG_CUSTOM) {
        if (g_bg_tex >= 0) {           /* the picture fills the screen (fitted to 16:9 when loaded) */
            int kind = theme_anim_kind(a->bg_loaded);
            if (alpha >= 0.999f) r_set_blend(0);
            if (kind == TA_CHROME) ta_chrome_picture(t, alpha);
            else d_image(g_bg_tex, 0, 0, W(), H(), sf_col_alpha(0xFFFFFFFFu, alpha));
            if (alpha >= 0.999f) r_set_blend(1);
            theme_anim(kind, t, alpha);
        } else {
            bg_drift(t, alpha);        /* not loaded: Drift */
        }
        return;
    }
    switch (bg) {
    case BG_AURORA:    bg_aurora(t, alpha); break;
    case BG_FIREFLIES: bg_fireflies(t, alpha); break;
    case BG_RIBBONS:   bg_ribbons(t, alpha); break;
    case BG_HALO:      bg_halo(t, alpha); break;
    case BG_TWILIGHT:  bg_twilight(t, alpha); break;
    default:           bg_drift(t, alpha); break;
    }
}

/* a background alone, full screen (tools/preview makes the Background
 * thumbnails from these: tools/make_thumbs.py) */
void ui_draw_background_only(App *a, int bg)
{
    ui_set_color(a->settings.ui_color);
    set_glow(a->time);
    layout_set_floor(bg == BG_STAGE);
    draw_background_as(a, 1.0f, 1, bg);
}

/* ------------------------------------------------------------------ */
/* Covers                                                              */

#define COVER_FADE_FRAMES 14.0f   /* ~0.23 s at 60 fps */

/* ---- Cases: with Custom Cases on and a case image loaded (ManaGunZ's or
 * your own), the cover sits in the image and the image is drawn over it.
 * Otherwise just the cover is shown. Either way a thin outline in the UI
 * color goes around it. ---- */

typedef struct { float x, y, w, h; } Rect;

static uint32_t shade(uint32_t c, float b, float al) { return sf_col_alpha(sf_col_dim(c, b), al); }

/* ---- 0.9.8: Case Lighting (1.2: the shine only) -----------------------
 * The selected case gets a shine: a soft band of light sweeps across its
 * plastic once when you stop on it, then a faint shine stays. Off / Soft /
 * Full, eased when it's changed. (0.9.8 to 1.1 also tinted every case with
 * the background's light colour; 1.2 takes that out.) The cases' colour
 * multipliers stay white; draw_cover still takes them. */
#define SHINE_TIME   0.85f      /* s: the sweep across the case */
static const uint32_t g_light_top = 0xFFFFFFFFu, g_light_bot = 0xFFFFFFFFu;
static float g_light_k;                 /* 0 Off .. 1 Full, eased */
static float g_shine_p = 10.0f;         /* the sweep: < 0 waiting, 0..1 crossing, > 1 done */
static double g_light_time = -1.0;

static uint32_t col_mul(uint32_t a, uint32_t b)
{
    int r = (int)((a >> 24) & 255) * (int)((b >> 24) & 255) / 255;
    int g = (int)((a >> 16) & 255) * (int)((b >> 16) & 255) / 255;
    int bl = (int)((a >> 8) & 255) * (int)((b >> 8) & 255) / 255;
    return sf_rgba(r, g, bl, (int)(a & 255));
}

static void case_light_update(const App *a)
{
    float target = a->settings.case_light ? 0.8f : 0.0f;   /* 1.2: On / Off (between the old Soft and Full) */
    float dt = g_light_time < 0.0 ? 1.0f : (float)(a->time - g_light_time);
    if (dt < 0.0f || dt > 0.5f) dt = 0.5f;
    g_light_time = a->time;
    if (a->mode == MODE_LOADING) g_light_k = target;
    else g_light_k += (target - g_light_k) * sf_minf(1.0f, dt * 6.0f);
    if (sf_absf(target - g_light_k) < 0.002f) g_light_k = target;
}

typedef struct { float x, y, s; } ShPt;

/* the part of a convex polygon where s >= lim (ge) or s <= lim */
static int sh_clip(const ShPt *in, int n, ShPt *out, float lim, int ge)
{
    int i, m = 0;
    for (i = 0; i < n; i++) {
        const ShPt *p = &in[i], *q = &in[(i + 1) % n];
        int pin = ge ? p->s >= lim : p->s <= lim, qin = ge ? q->s >= lim : q->s <= lim;
        if (pin) out[m++] = *p;
        if (pin != qin) {
            float t = (lim - p->s) / (q->s - p->s);
            out[m].x = p->x + (q->x - p->x) * t;
            out[m].y = p->y + (q->y - p->y) * t;
            out[m].s = lim;
            m++;
        }
    }
    return m;
}

/* white light rising from a_lo (at s = lo) to a_hi (at s = hi), inside the case */
static void shine_slab(const ShPt rect[4], float lo, float hi, float a_lo, float a_hi)
{
    ShPt b1[8], b2[12];
    int n, i;
    if (hi <= lo || (a_lo <= 0.002f && a_hi <= 0.002f)) return;
    n = sh_clip(rect, 4, b1, lo, 1);
    if (n < 3) return;
    n = sh_clip(b1, n, b2, hi, 0);
    if (n < 3) return;
    r_tris_begin();
    for (i = 1; i + 1 < n; i++) {
        const ShPt *v[3];
        int j;
        v[0] = &b2[0]; v[1] = &b2[i]; v[2] = &b2[i + 1];
        for (j = 0; j < 3; j++) {
            float al = a_lo + (a_hi - a_lo) * (v[j]->s - lo) / (hi - lo);
            r_vtx(v[j]->x, v[j]->y, sf_col_alpha(0xFFFFFFFFu, sf_clampf(al, 0.0f, 1.0f)));
        }
    }
    r_tris_end();
}

/* a band of light across the case, centred at s = c (s runs from the top
 * left, 0, to the bottom right, 1.55), hw wide each side */
static void shine_band(const ShPt rect[4], float c, float hw, float a)
{
    shine_slab(rect, c - hw, c, 0.0f, a);
    shine_slab(rect, c, c + hw, a, 0.0f);
}

static void case_shine(float x, float y, float w, float h, float wt)
{
    float ix = w * 0.025f, iy = h * 0.012f, a = g_light_k * wt;
    ShPt rect[4];
    int i;
    if (a <= 0.003f || w <= 0.0f || h <= 0.0f) return;
    rect[0].x = x + ix;     rect[0].y = y + iy;
    rect[1].x = x + w - ix; rect[1].y = y + iy;
    rect[2].x = x + w - ix; rect[2].y = y + h - iy;
    rect[3].x = x + ix;     rect[3].y = y + h - iy;
    for (i = 0; i < 4; i++) rect[i].s = (rect[i].x - x) / w + 0.55f * (rect[i].y - y) / h;
    shine_band(rect, 0.30f, 0.34f, 0.075f * a);                     /* the shine that stays */
    if (g_shine_p >= 0.0f && g_shine_p < 1.0f) {
        float p = g_shine_p * g_shine_p * (3.0f - 2.0f * g_shine_p);
        float fade = sf_minf(1.0f, sf_minf(g_shine_p, 1.0f - g_shine_p) * 6.0f);
        shine_band(rect, -0.35f + p * 2.25f, 0.20f, 0.30f * a * fade);
    }
}

static void case_window(int plat, float x, float y, float w, float h, Rect *r)
{
    CaseWindow cw;
    layout_case_window(plat, &cw);
    r->x = x + w * cw.x0;
    r->w = w * (cw.x1 - cw.x0);
    r->y = y + h * cw.y0;
    r->h = h * (cw.y1 - cw.y0);
}

/* ---- reflections: a mirror image of the bottom of each case on the floor,
 * fading out with distance. The mirror line is the case's bottom edge. ---- */
#define REFLECT_DEPTH 0.25f   /* how far it reaches, fraction of case height */
#define REFLECT_ALPHA 0.32f   /* strength right under the case */
#define DISPLAY_H     0.70f   /* display mode (Square): the big case's height, fraction of the screen */
#define DISPLAY_CY    0.505f  /* its vertical center: between the tabs and the controls bar */
#define DISPLAY_DIM   0.22f   /* the other cases' opacity */

/* mirror the part of rect (y..y+h) that lies within `depth` above axis A
 * to below it, as texture rows v(y)=0..1 */
static void reflect_tex(int tex, float x, float y, float w, float h, float A, float depth, uint32_t tint, float k)
{
    float top = A, bot = A + depth, o0, o1, v0, v1, a0, a1;
    /* mirrored point m (below A) shows original row 2A - m */
    float m0 = 2.0f * A - (y + h), m1 = 2.0f * A - y;     /* mirrored rect */
    if (m0 < top) m0 = top;
    if (m1 > bot) m1 = bot;
    if (m1 <= m0 || h <= 0.0f) return;
    o0 = 2.0f * A - m0; o1 = 2.0f * A - m1;             /* original rows (o0 > o1) */
    v0 = (o0 - y) / h; v1 = (o1 - y) / h;
    a0 = k * (1.0f - (m0 - A) / depth); a1 = k * (1.0f - (m1 - A) / depth);
    d_image_v(tex, x, m0, w, m1 - m0, v0, v1, sf_col_alpha(tint, a0), sf_col_alpha(tint, a1));
}

static void reflect_rect(float x, float y, float w, float h, float A, float depth, uint32_t col, float k)
{
    float m0 = 2.0f * A - (y + h), m1 = 2.0f * A - y;
    if (m0 < A) m0 = A;
    if (m1 > A + depth) m1 = A + depth;
    if (m1 <= m0) return;
    d_rect_grad(x, m0, w, m1 - m0, sf_col_alpha(col, k * (1.0f - (m0 - A) / depth)), sf_col_alpha(col, k * (1.0f - (m1 - A) / depth)));
}

/* no_cover: the game has no cover (title card); otherwise an empty dark
 * front is shown until the cover (tex, faded in by art) arrives */
/* 1.2: All Consoles: each case keeps its own console's shape and size (as on
 * its own tab), at their real sizes next to each other (layout_case_scale) */
static int sel_plat(const App *a, int tab)
{
    const Game *g;
    if (tab >= 0 && tab < PLAT_COUNT) return tab;
    g = app_selected_game(a, tab);
    return g ? app_game_plat(tab, g) : PLAT_PS2;
}
static int ref_plat(int tab) { return tab >= 0 && tab < PLAT_COUNT ? tab : PLAT_PS2; }   /* heights: the tallest */
/* 1.2: All Consoles stands its cases like games on a shelf: each takes its
 * own width, with the same gaps a console's own tab has (selected <-> first
 * neighbour: LY_GAP_SEL of the neighbour's width; between neighbours:
 * LY_GAP_NB of their average width), so a PS1 case next to PS2 ones leaves no
 * hole. shelf_x: where game i stands (from the screen's middle) while game c
 * is selected. */
static int shelf_plat(const GameList *gl, int i)
{
    return (i >= 0 && i < gl->count && gl->games[i].plat < PLAT_COUNT) ? gl->games[i].plat : PLAT_PS2;
}
static float shelf_w(const Screen *s, int plat, float d)
{
    CoverPos q;
    layout_cover(s, plat, d, &q);
    return q.w;
}
static float shelf_x(const Screen *s, const GameList *gl, int c, int i)
{
    int dir = i > c ? 1 : -1, j;
    float x, wprev;
    if (i == c) return 0.0f;
    wprev = shelf_w(s, shelf_plat(gl, c + dir), 1.0f);
    x = shelf_w(s, shelf_plat(gl, c), 0.0f) * 0.5f + wprev * LY_GAP_SEL + wprev * 0.5f;
    for (j = c + 2 * dir; dir > 0 ? j <= i : j >= i; j += dir) {
        float w = shelf_w(s, shelf_plat(gl, j), 2.0f);
        x += wprev * 0.5f + (wprev + w) * 0.5f * LY_GAP_NB + w * 0.5f;
        wprev = w;
    }
    return (float)dir * x;
}
static void tab_cover(const Screen *s, int tab, const GameList *gl, int idx, float scroll, CoverPos *p)
{
    int c0, c1;
    float f;
    if (tab >= 0 && tab < PLAT_COUNT) { layout_cover(s, tab, (float)idx - scroll, p); return; }
    layout_cover(s, shelf_plat(gl, idx), (float)idx - scroll, p);     /* its own size and floor line */
    c0 = (int)floorf(scroll);
    if (c0 < 0) c0 = 0;
    if (c0 > gl->count - 1) c0 = gl->count - 1;
    c1 = c0 + 1 < gl->count ? c0 + 1 : c0;
    f = sf_clampf(scroll - (float)c0, 0.0f, 1.0f);
    p->cx = s->W * 0.5f + sf_lerp(shelf_x(s, gl, c0, idx), shelf_x(s, gl, c1, idx), f);   /* slides between the two shelves */
}

static void draw_cover(const App *a, int plat, const Game *g, const CoverPos *p, float alpha, int tex, float art, int no_cover,
                       float outline)
{
    float b = p->bright;
    float x = p->cx - p->w * 0.5f, y = p->cy - p->h * 0.5f, w = p->w, h = p->h;
    int cased = layout_case_image_active(plat) && g_case_tex[plat] >= 0;
    Rect win;
    if (alpha <= 0.003f) return;
    if (tex < 0) art = 0.0f;
    case_window(plat, x, y, w, h, &win);
    /* reflection first (it lies under everything) */
    if (a->settings.reflections) {
        float A = y + h, depth = h * REFLECT_DEPTH, k = REFLECT_ALPHA * alpha * b;
        uint32_t white = 0xFFFFFFFFu;
        if (art < 1.0f) reflect_rect(win.x, win.y, win.w, win.h, A, depth, 0x1E1F24FFu, k * (1.0f - art));
        if (art > 0.0f) reflect_tex(tex, win.x, win.y, win.w, win.h, A, depth, white, k * art);
        if (cased) reflect_tex(g_case_tex[plat], x, y, w, h, A, depth, white, k);
    }
    /* contact shadow: grounds the case on the floor */
    if (layout_floor_k() > 0.0f) d_blob_ellipse(p->cx, y + h, w * 0.62f, h * 0.045f, sf_col_alpha(0x000000FFu, 0.70f * alpha * layout_floor_k()));
    if (art < 1.0f) {
        float pa = alpha * (1.0f - art);
        d_rect_grad(win.x, win.y, win.w, win.h, shade(col_mul(0x1E1F24FFu, g_light_top), b, pa),
                    shade(col_mul(0x1E1F24FFu, g_light_bot), b, pa));     /* empty front */
        if (no_cover) {
            const char *title = lib_title(a->lib, g);
            float hue = (float)(sf_hash(title) & 0xFFFF) / 65535.0f;
            uint32_t cc = sf_hsv(hue, 0.42f, 0.58f, 255);
            d_rect_grad(win.x, win.y, win.w, win.h, shade(col_mul(cc, g_light_top), b, pa), shade(col_mul(cc, g_light_bot), b, pa));
            d_rect(win.x, win.y, win.w, win.h * 0.085f, shade(TH_CASE_HEADER, b, pa * 0.85f));
            d_text_fit(&g_font_main, win.x + d_xu(win.h * 0.025f), win.y + win.h * 0.045f, win.h * 0.050f,
                       shade(0xFFFFFFD0u, b, pa), k_plat_case[plat], ALIGN_LEFT, win.w * 0.9f);
            d_text_box(&g_font_main, win.x + win.w * 0.5f, win.y + win.h * 0.40f, win.w * 0.84f, h * 0.068f, 4,
                       shade(0xFFFFFFF0u, b, pa), title);
        }
    }
    if (art > 0.0f) {
        /* 0.9.8: lit from the floor up (the window's share of the case's gradient) */
        float t0 = (win.y - y) / h, t1 = (win.y + win.h - y) / h;
        d_image_v(tex, win.x, win.y, win.w, win.h, 0.0f, 1.0f,
                  shade(sf_col_mix(g_light_top, g_light_bot, t0), b, alpha * art),
                  shade(sf_col_mix(g_light_top, g_light_bot, t1), b, alpha * art));
    }
    if (cased) d_image_v(g_case_tex[plat], x, y, w, h, 0.0f, 1.0f, shade(g_light_top, b, alpha),
                         shade(g_light_bot, b, alpha));   /* plastic + gloss over the art */
    if (outline > 0.0f && g_light_k > 0.0f) {
        if (cased) case_shine(x, y, w, h, outline * outline * alpha);
        else case_shine(win.x, win.y, win.w, win.h, outline * outline * alpha);
    }
}

/* ---- 1.5.0 / 1.5.2: Tilted and Carousel (Game Library > Flow Style) -------
 * Every case is a box: its front (the cover in its case), its spine on the
 * left, its opening edge on the right, its back. Each is turned about its
 * upright axis (yaw) and drawn in true perspective round one horizon, so all
 * the cases stand on the same flat floor; only the faces turned towards us
 * are drawn. The middle one stays flat and is drawn as ever.
 *   Tilted (1.5.2): a shelf either side, the cases side by side like real
 *   ones, each one's back against the next one's front (no overlapping fan),
 *   all their spines turned to you with the game's name down them.
 *   Carousel: the cases round a wheel turning on the floor. */
#define F3_SHELF_YAW   1.36f   /* Tilted: a shelved case's turn (78 degrees, mirrored on the left): its spine to you */
#define F3_SHELF_RISE  0.20f   /* the shelves run back into the room at this angle */
#define F3_SHELF_GAP   0.004f  /* between two shelved cases (of a case's height) */
#define F3_SHELF_MAX   16      /* cases drawn either side on the shelves at least */
#define F3_SHELF_CAP   60      /* 1.6.7: ... and at most: as many as it takes to reach the screen's edges (shelf_reach) */
#define F3_STEP        0.40f   /* Carousel: the angle between two PS2 cases on the wheel (the others: carousel_step) */
#define F3_WHEEL_GAP   0.055f  /* Carousel: the gap between two cases (of their height): PS2's at F3_STEP */
#define F3_FOCAL       2.4f    /* perspective: the eye's distance, in screen heights */
#define F3_EDGE        1.50f   /* Carousel: cases further round than this (almost side-on) aren't drawn; they fade before */
#define F3_HZ_TILTED   0.18f   /* the horizon above the cases' middle (of their height): the eye a little above them */
#define F3_HZ_CAROUSEL 0.30f
static int g_flow3d;           /* FLOW_STYLE_TILTED / _CAROUSEL while drawing, else 0 */
static float g_f3_hz;          /* the horizon (screen y) every case's floor recedes to */
static float g_f3_floor;       /* 1.5.4: the floor (screen y) every case stands on, a console's own size or not */
static int g_f3_lod;           /* a panel over the flow: no titles, side reflections or edge fades */
static int g_f3_far;           /* 1.6.7: Tilted, past F3_FULL_K cases a side: no reflection, gloss, bevels or edge fades (titles kept) */
static float g_f3_reflk = 1.0f; /* 1.6.7: Tilted: the reflections fade out along the shelf (1 near the middle) */
#define F3_FULL_K 6              /* 1.6.7: Tilted: cases either side drawn in full (8: 56 fps on the PS3; 25 full ones: 30 fps) */
static float g_f3_wx, g_f3_wz; /* the case just placed: where it stands (screen heights, sideways and back) */
static float g_f3_a;           /* ... and how far from the middle (|index - scroll|) */
/* 1.5.7: Carousel: where the cases stand on the wheel, from their size on
 * the screen (carousel_angle_at), set before flow3d_pos places a case */
static float g_f3_R = 1.05f;   /* the wheel's radius, in screen heights (larger for wide cases) */
static float g_f3_th;          /* the case's angle on the wheel */

/* thickness / height: a jewel case 10.4 of 125 mm, a DVD case 14 of 190, a Blu-ray case 12 of 171.5 */
static float case_depth(int plat) { return plat == PLAT_PS1 ? 0.0832f : plat == PLAT_PS2 ? 0.0737f : 0.0700f; }

/* where case d (= index - scroll) stands in the 3D styles; p arrives with its
 * own console's size (layout_cover), its yaw comes back.
 * 1.5.4: Tilted: run = how far along its shelf it stands from the first place
 * there (the thicknesses of the cases between: shelf_run), < 0 = as many of
 * its own as it is from the middle; hw_mid, hp_mid = the middle case's half
 * width and height (0: its own): every shelf clears the middle case alike (a
 * PS1 case's own, smaller clearance slid its shelf under the PS2 case before it). 1.5.3 placed every case as if the ones between were of its
 * own console: in All in One Flow a PS1 case (thinner) stood too near, a PS2
 * one (thicker) too far, the shelves zigzagged and the cases overlapped. */
static void flow3d_pos(const Screen *s, int plat, float d, CoverPos *p, float *yaw, float run, float hw_mid, float hp_mid)
{
    CoverPos c0;
    float a = sf_absf(d), sgn = d < 0.0f ? -1.0f : 1.0f, pa = s->pa, f = F3_FOCAL * H(), hp, hw, X, Z, sc;
    layout_cover(s, plat, 0.0f, &c0);              /* the selected case's size (flat row) */
    c0.cy = g_f3_floor - c0.h * 0.5f;              /* 1.5.4: on the one floor (All in One Flow: a PS1 case
                                                    * stood centred on the PS2 ones, not on the floor) */
    hp = c0.h; hw = c0.w * pa * 0.5f;
    if (g_flow3d == FLOW_STYLE_TILTED) {
        /* the first shelved case clears the middle one; the next ones stand
         * along the shelf, each moved on by just its thickness (and a hair)
         * across its own faces: touching, never through each other.
         * 1.5.5: both shelves turned the same way, every spine to you (the
         * left shelf's fronts towards the middle, the right shelf's away), as
         * on a real shelf; 1.5.4 showed the left shelf's opening edges, and
         * before it the left shelf was mirrored. A spine's inner edge stands
         * just clear of the middle case on either side. */
        float th = F3_SHELF_YAW, c = cosf(th), sn = sinf(th), D = case_depth(plat) * hp;
        float hwm = hw_mid > 0.0f ? hw_mid : hw, clr = 0.05f * (hp_mid > 0.0f ? hp_mid : hp);
        float X1 = sgn > 0.0f ? hwm + hw * c + D * sn + clr : hwm + clr - hw * c, Z1 = hw * sn + D * c;
        float L = (D + F3_SHELF_GAP * hp) / sinf(sgn > 0.0f ? th - F3_SHELF_RISE : th + F3_SHELF_RISE);
        float t = ease_in_out(sf_minf(a, 1.0f)), turn = th;
        if (run < 0.0f) run = (a - 1.0f) * L;
        if (a <= 1.0f) { X = t * X1; Z = t * Z1; *yaw = t * turn; }
        else {
            X = X1 + run * cosf(F3_SHELF_RISE);
            Z = Z1 + run * sinf(F3_SHELF_RISE);
            *yaw = turn;
        }
        X *= sgn;
        p->bright = a <= 1.0f ? sf_lerp(1.0f, 0.88f, t) : sf_maxf(0.50f, 0.88f - (a - 1.0f) * 0.02f);
    } else {
        float th = g_f3_th, R = g_f3_R * H();
        X = R * sinf(th); Z = R * (1.0f - cosf(th));
        *yaw = th;                                   /* each faces out from the wheel's middle */
        p->bright = sf_maxf(0.30f, 1.0f - 0.55f * sf_minf(1.0f, Z / R));
    }
    sc = f / (f + Z);
    p->cx = s->W * 0.5f + X * sc / pa;
    p->h = hp * sc; p->w = c0.w * sc;
    p->cy = g_f3_hz + (c0.cy - g_f3_hz) * sc;        /* 1.5.2: towards the one horizon (it rose like a hill) */
    g_f3_wx = X; g_f3_wz = Z; g_f3_a = a;
}

/* 1.5.4: Tilted: the sizes of the three consoles' cases this frame (the
 * shelves add up the thicknesses of the cases along them) */
static float g_sh_d[PLAT_COUNT], g_sh_hp[PLAT_COUNT], g_sh_hw[PLAT_COUNT];
static void shelf_sizes(const Screen *s)
{
    int pl;
    for (pl = 0; pl < PLAT_COUNT; pl++) {
        CoverPos q;
        layout_cover(s, pl, 0.0f, &q);
        g_sh_hp[pl] = q.h; g_sh_d[pl] = case_depth(pl) * q.h; g_sh_hw[pl] = q.w * s->pa * 0.5f;
    }
}

/* how far along its shelf case i stands from the shelf's first place while
 * case c is in the middle (|i - c| >= 1): each case is the thickness of the
 * one before it (nearer the middle) on from it, and a hair, along the shelf:
 * the spines then stand evenly, thick case or thin */
static float shelf_run(int tab, const GameList *gl, int c, int i)
{
    int dir = i > c ? 1 : -1, j;
    /* 1.5.5: the left shelf's cases turned like the right's: they meet the shelf at another angle */
    float run = 0.0f, k = 1.0f / sinf(dir > 0 ? F3_SHELF_YAW - F3_SHELF_RISE : F3_SHELF_YAW + F3_SHELF_RISE);
    for (j = c + dir; j != i; j += dir) {
        int pa = app_game_plat(tab, &gl->games[j]), pb = app_game_plat(tab, &gl->games[j + dir]);
        run += (g_sh_d[pa] + F3_SHELF_GAP * sf_minf(g_sh_hp[pa], g_sh_hp[pb])) * k;
    }
    return run;
}

/* 1.6.7: shelf_run for every case along both shelves, from c0 and from c1,
 * in one pass a frame. shelf_run on its own adds up the cases before each
 * one again every time: with the shelves now running to the screen's
 * edges that was O(n^2) a frame, milliseconds on the PS3 in All in One Flow.
 * g_runs[from c0 / c1][left / right][distance] = shelf_run(tab, gl, c, c +- distance). */
#define SHELF_RUN_N (F3_SHELF_CAP + 4)
static float g_runs[2][2][SHELF_RUN_N];

static void shelf_runs_prepare(int tab, const GameList *gl, int c0, int c1)
{
    int w, side, m;
    for (w = 0; w < 2; w++) {
        int c = w ? c1 : c0;
        for (side = 0; side < 2; side++) {
            int dir = side ? 1 : -1;
            float k = 1.0f / sinf(dir > 0 ? F3_SHELF_YAW - F3_SHELF_RISE : F3_SHELF_YAW + F3_SHELF_RISE), run = 0.0f;
            g_runs[w][side][0] = 0.0f;
            g_runs[w][side][1] = 0.0f;
            for (m = 2; m < SHELF_RUN_N; m++) {
                int j = c + dir * (m - 1);
                if (j >= 0 && j < gl->count && j + dir >= 0 && j + dir < gl->count) {
                    int pa = app_game_plat(tab, &gl->games[j]), pb = app_game_plat(tab, &gl->games[j + dir]);
                    run += (g_sh_d[pa] + F3_SHELF_GAP * sf_minf(g_sh_hp[pa], g_sh_hp[pb])) * k;
                }
                g_runs[w][side][m] = run;
            }
        }
    }
}

/* shelf_run from the prepared sums (which: 0 for c0, 1 for c1) */
static float shelf_run_at(int tab, const GameList *gl, int which, int c, int i)
{
    int m = i > c ? i - c : c - i;
    if (m < SHELF_RUN_N) return g_runs[which][i > c ? 1 : 0][m];
    return shelf_run(tab, gl, c, i);
}

/* 1.6.7: Tilted: how many cases either side it takes to reach the screen's
 * edges, as draw_flow_row places them (16 a side stopped short of the
 * edges: the shelf ended in mid-air; a shelf runs from wall to wall). */
static int shelf_reach(const Screen *s, int tab, const GameList *gl, float scroll, int center, float xoff)
{
    int c0 = sf_clampi((int)floorf(scroll), 0, gl->count - 1), c1 = sf_clampi(c0 + 1, 0, gl->count - 1), k, side, need = F3_SHELF_MAX;
    float f = sf_clampf(scroll - (float)c0, 0.0f, 1.0f);
    int p0 = app_game_plat(tab, &gl->games[c0]), p1 = app_game_plat(tab, &gl->games[c1]);
    float hw_mid = sf_lerp(g_sh_hw[p0], g_sh_hw[p1], f), hp_mid = sf_lerp(g_sh_hp[p0], g_sh_hp[p1], f);
    if (gl->count <= 0) return need;
    for (side = 0; side < 2; side++) {
        for (k = 1; k <= F3_SHELF_CAP; k++) {
            int idx = side == 0 ? center - k : center + k;
            CoverPos p;
            float yaw = 0.0f, run = -1.0f;
            if (idx < 0 || idx >= gl->count) break;
            if (sf_absf((float)idx - scroll) > 1.0f && idx != c0 && idx != c1)
                run = sf_lerp(shelf_run_at(tab, gl, 0, c0, idx), shelf_run_at(tab, gl, 1, c1, idx), f);
            tab_cover(s, tab, gl, idx, scroll, &p);
            flow3d_pos(s, app_game_plat(tab, &gl->games[idx]), (float)idx - scroll, &p, &yaw, run, hw_mid, hp_mid);
            p.cx += xoff;
            if (k > need) need = k;
            if (side == 0 ? p.cx + p.w < 0.0f : p.cx - p.w > W()) break;   /* past the edge: the last one needed */
        }
    }
    return need;
}

/* 1.5.7: Carousel: a case on a wheel of radius R at angle th (to the right):
 * how far its edges reach on the screen, left and right of the middle (its
 * front, and its side going back: all four upright edges), as flow3d_pos and
 * persp_pt draw it: its middle where the wheel puts it, its corners in
 * perspective round its middle */
static void wheel_extent(float th, float hw, float D, float R, float *xmin, float *xmax)
{
    float f = F3_FOCAL * H(), c = cosf(th), sn = sinf(th), Xc = R * sn, Zc = R * (1.0f - c), mid = Xc * f / (f + Zc);
    int i;
    *xmin = 1e9f; *xmax = -1e9f;
    for (i = 0; i < 4; i++) {
        float x = (i & 1) ? hw : -hw, z = (i & 2) ? D : 0.0f, sx;
        sx = mid + (x * c - z * sn) * f / (f + Zc + x * sn + z * c);
        if (sx < *xmin) *xmin = sx;
        if (sx > *xmax) *xmax = sx;
    }
}

/* each console's case this frame: half its width, its thickness, its height */
static float g_wh_hw[PLAT_COUNT], g_wh_d[PLAT_COUNT], g_wh_hp[PLAT_COUNT];

/* the place on the wheel (radius R) of a case of console pl, next out from a
 * case of console prev standing at prev_th: the smallest angle leaving a small
 * gap on the screen between its nearest edge (with its side) and the other's
 * farthest. 1.5.3 spaced the cases by an even angle, wide enough for them not
 * to touch on the wheel itself; seen in perspective the farther ones turned
 * and slid behind their neighbours (the second case each side overlapped the
 * first). Past where the wheel turns back on the screen nothing fits: -1. */
static float wheel_next(float prev_th, int prev, int pl, float R)
{
    const float gap = 0.046f, f = F3_FOCAL * H(), lim = 1.45f;
    float lo, hi, t, prev_r, mn, mx;
    int it;
    wheel_extent(prev_th, g_wh_hw[prev], g_wh_d[prev], R, &mn, &prev_r);
    for (t = prev_th + 0.02f; t < lim; t += 0.02f) {
        wheel_extent(t, g_wh_hw[pl], g_wh_d[pl], R, &mn, &mx);
        if (mn - prev_r >= gap * g_wh_hp[pl] * f / (f + R * (1.0f - cosf(t)))) break;
    }
    if (t >= lim) return -1.0f;
    lo = t - 0.02f; hi = t;
    for (it = 0; it < 14; it++) {
        float m = 0.5f * (lo + hi);
        wheel_extent(m, g_wh_hw[pl], g_wh_d[pl], R, &mn, &mx);
        if (mn - prev_r >= gap * g_wh_hp[pl] * f / (f + R * (1.0f - cosf(m)))) hi = m; else lo = m;
    }
    return hi;
}

/* the cases' places round game c in the middle: their angles out to the
 * right ([0]) and to the left ([1]), each from its own console's case and its
 * neighbour's (All in One Flow mixes them), as far as they fit */
#define F3_ANG_N 4
typedef struct { int tab, c, count; float R, H; float th[2][F3_ANG_N]; int n[2]; } WheelLay;
static WheelLay g_wl[6];
static int g_wl_next;
static const WheelLay *wheel_lay(int tab, const GameList *gl, int c)
{
    WheelLay *w;
    int i, side, k;
    for (i = 0; i < 6; i++)
        if (g_wl[i].tab == tab && g_wl[i].c == c && g_wl[i].count == gl->count && g_wl[i].R == g_f3_R && g_wl[i].H == g_wh_hp[0])
            return &g_wl[i];
    w = &g_wl[g_wl_next]; g_wl_next = (g_wl_next + 1) % 6;
    w->tab = tab; w->c = c; w->count = gl->count; w->R = g_f3_R; w->H = g_wh_hp[0];
    for (side = 0; side < 2; side++) {
        int dir = side == 0 ? 1 : -1;
        w->th[side][0] = 0.0f; w->n[side] = 1;
        for (k = 1; k < F3_ANG_N; k++) {
            int ia = c + dir * (k - 1), ib = c + dir * k;
            float th;
            if (ib < 0 || ib >= gl->count) break;
            th = wheel_next(w->th[side][k - 1], app_game_plat(tab, &gl->games[ia]), app_game_plat(tab, &gl->games[ib]), g_f3_R * H());
            if (th < 0.0f) break;
            w->th[side][k] = th; w->n[side] = k + 1;
        }
    }
    return w;
}

/* this frame's sizes, and the wheel: large enough that two cases each side
 * fit for every console in the tab (on the usual wheel the PS1 jewel case's
 * second neighbour couldn't stand clear of the first before the wheel turns
 * back on the screen: its wheel is a little larger). The radius is worked out
 * again only when a size changes. */
static void carousel_setup(const Screen *s, int tab, const GameList *gl)
{
    static float key[5] = { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };
    int pl, has[PLAT_COUNT] = { 0, 0, 0 }, mask = 0, i;
    for (pl = 0; pl < PLAT_COUNT; pl++) {
        CoverPos c0;
        layout_cover(s, pl, 0.0f, &c0);
        g_wh_hw[pl] = c0.w * s->pa * 0.5f; g_wh_d[pl] = case_depth(pl) * c0.h; g_wh_hp[pl] = c0.h;
    }
    if (tab < PLAT_COUNT) has[tab] = 1;
    else for (i = 0; i < gl->count && mask != 7; i++) { int g = app_game_plat(tab, &gl->games[i]); has[g] = 1; mask |= 1 << g; }
    for (pl = 0, mask = 0; pl < PLAT_COUNT; pl++) mask |= has[pl] << pl;
    if (key[0] == s->H && key[1] == s->pa && key[2] == layout_floor_k() && key[3] == (float)mask && key[4] == g_wh_hp[0]) return;
    key[0] = s->H; key[1] = s->pa; key[2] = layout_floor_k(); key[3] = (float)mask; key[4] = g_wh_hp[0];
    g_f3_R = 1.05f;
    for (pl = 0; pl < PLAT_COUNT; pl++) {
        float k, t1;
        if (!has[pl]) continue;
        for (k = 1.0f; k < 1.501f; k += 0.05f) {
            t1 = wheel_next(0.0f, pl, pl, 1.05f * k * H());
            if (t1 > 0.0f && wheel_next(t1, pl, pl, 1.05f * k * H()) > 0.0f) break;
        }
        if (k > 1.501f) k = 1.0f;
        if (1.05f * k > g_f3_R) g_f3_R = 1.05f * k;
    }
}

/* a case's place in a layout: its angle (to the right +), and *fade 0 past
 * the last place that fits */
static float lay_angle(const WheelLay *w, int off, float *fade)
{
    int side = off < 0, k = off < 0 ? -off : off, n = w->n[side], last = n - 1;
    float th, sg = off < 0 ? -1.0f : 1.0f;
    *fade = 1.0f;
    if (k <= last) return sg * w->th[side][k];
    th = w->th[side][last] + (float)(k - last) * (last > 0 ? w->th[side][last] - w->th[side][last - 1] : 0.45f);
    *fade = 0.0f;
    return sg * th;
}

/* the angle of game idx on the wheel while the row stands at scroll: between
 * the layouts round the two games either side of it (like Tilted's shelves);
 * a case past the last place fits in only while the row moves */
static float carousel_angle_at(int tab, const GameList *gl, int idx, float scroll, float *fade)
{
    int c0 = sf_clampi((int)floorf(scroll), 0, gl->count - 1), c1 = sf_clampi(c0 + 1, 0, gl->count - 1);
    float f = sf_clampf(scroll - (float)c0, 0.0f, 1.0f), f0, f1, a0, a1;
    a0 = lay_angle(wheel_lay(tab, gl, c0), idx - c0, &f0);
    a1 = lay_angle(wheel_lay(tab, gl, c1), idx - c1, &f1);
    if (fade) *fade = sf_lerp(f0, f1, f);
    return sf_lerp(a0, a1, f);
}

/* a quad of a case at p turned by yaw, in perspective: its screen edges and
 * their scales, left to right as given */
typedef struct { float xl, yl0, yl1, sl, xr, yr0, yr1, sr; } Persp;

/* a point (x across from the case's middle, z back from its front; scaled
 * units) on the screen: its x and its scale */
static void persp_pt(const CoverPos *p, float c, float sn, float x, float z, float *sx, float *ss)
{
    float f = F3_FOCAL * H();
    *ss = f / (f + x * sn + z * c);
    *sx = p->cx + (x * c - z * sn) * *ss / PA();
}

/* fy0..fy1 down the case at a point of scale s (the horizon shared) */
static void persp_ys(const CoverPos *p, float s, float fy0, float fy1, float *y0, float *y1)
{
    float yc = p->cy - g_f3_hz;
    *y0 = g_f3_hz + (yc - p->h * 0.5f + fy0 * p->h) * s;
    *y1 = g_f3_hz + (yc - p->h * 0.5f + fy1 * p->h) * s;
}

/* a sub-rectangle of the front (fractions fx0..fx1 across, fy0..fy1 down) */
static void persp_sub(const CoverPos *p, float yaw, float fx0, float fx1, float fy0, float fy1, Persp *o)
{
    float hw = p->w * PA() * 0.5f, c = cosf(yaw), sn = sinf(yaw);
    persp_pt(p, c, sn, -hw + fx0 * 2.0f * hw, 0.0f, &o->xl, &o->sl);
    persp_pt(p, c, sn, -hw + fx1 * 2.0f * hw, 0.0f, &o->xr, &o->sr);
    persp_ys(p, o->sl, fy0, fy1, &o->yl0, &o->yl1);
    persp_ys(p, o->sr, fy0, fy1, &o->yr0, &o->yr1);
}

/* the back (depth behind the front), left to right on the screen */
static void persp_back(const CoverPos *p, float yaw, float depth, Persp *o)
{
    float hw = p->w * PA() * 0.5f, c = cosf(yaw), sn = sinf(yaw), xa, sa, xb, sb;
    persp_pt(p, c, sn, -hw, depth, &xa, &sa);
    persp_pt(p, c, sn, hw, depth, &xb, &sb);
    if (xa > xb) { float t = xa; xa = xb; xb = t; t = sa; sa = sb; sb = t; }
    o->xl = xa; o->sl = sa; o->xr = xb; o->sr = sb;
    persp_ys(p, sa, 0.0f, 1.0f, &o->yl0, &o->yl1);
    persp_ys(p, sb, 0.0f, 1.0f, &o->yr0, &o->yr1);
}

/* the left side (the spine, right = 0) or the right side (the opening edge),
 * from the front edge (depth 0) to the back edge; *back_left = 1 when the
 * back edge is the left one on the screen */
static void persp_side(const CoverPos *p, float yaw, float depth, int right, Persp *o, int *back_left)
{
    float hw = p->w * PA() * 0.5f, c = cosf(yaw), sn = sinf(yaw), xs = right ? hw : -hw, xf, sf, xb, sb;
    persp_pt(p, c, sn, xs, 0.0f, &xf, &sf);
    persp_pt(p, c, sn, xs, depth, &xb, &sb);
    *back_left = xb < xf;
    if (*back_left) { o->xl = xb; o->sl = sb; o->xr = xf; o->sr = sf; }
    else            { o->xl = xf; o->sl = sf; o->xr = xb; o->sr = sb; }
    persp_ys(p, o->sl, 0.0f, 1.0f, &o->yl0, &o->yl1);
    persp_ys(p, o->sr, 0.0f, 1.0f, &o->yr0, &o->yr1);
}

static void persp_fill(const Persp *q, uint32_t top, uint32_t bot)
{
    d_tex_persp(TEX_DISC, 0.5f, 0.5f, 0.5f, 0.5f, q->xl, q->yl0, q->yl1, q->sl, q->xr, q->yr0, q->yr1, q->sr, top, bot);
}

static void persp_tex(int tex, float u0, float u1, float v0, float v1, const Persp *q, uint32_t top, uint32_t bot)
{
    d_tex_persp(tex, u0, u1, v0, v1, q->xl, q->yl0, q->yl1, q->sl, q->xr, q->yr0, q->yr1, q->sr, top, bot);
}

/* ---- the cases' sides: models of the real cases (1.5.1; 1.5.3) -----------
 * The side turned to us is always the spine (the cases on the left are their
 * mirror images, like the right shelf seen in a mirror), the game's name
 * reading down it, the tops of the letters to the right.
 *   PS1  the jewel case's black hinge, its knuckles at the ends
 *   PS2  the black DVD case, "PlayStation 2" in its header
 *   PS3  the clear blue Blu-ray case: see-through at the top and the bottom,
 *        inside it the paper, the black "PS3" band over the game's own colour
 *        (its cover's left edge, remembered once the cover has been seen)
 * All with rounded corners and glossy rims (spines.c). Without Game Cases
 * the cover's own colour goes round its side. */

/* the colour printed on a PS3 (or case-less) spine's paper */
static uint32_t spine_paper(const App *a, const Game *g, int no_cover)
{
    if (g->spine) return sf_col_mix(g->spine | 0xFFu, 0x101014FFu, 0.18f);   /* under plastic: a touch darker */
    if (no_cover) return sf_hsv((float)(sf_hash(lib_title(a->lib, g)) & 0xFFFF) / 65535.0f, 0.42f, 0.58f, 255);
    return 0x2A303CFFu;                                  /* not seen yet: dark blue-grey paper */
}

static int side_spine(int plat, int cased)
{
    if (!cased) return SPINE_SHADE;
    return plat == PLAT_PS1 ? SPINE_PS1 : plat == PLAT_PS2 ? SPINE_PS2 : SPINE_PS3;
}

/* ---- 1.5.4: the case model -------------------------------------------------
 * A case is its outline seen from the front, a rounded rectangle (the real
 * cases' corners: a Blu-ray case's 4.5 mm, a DVD case's and a jewel case's
 * nearly square), swept back through its thickness: the front (the cover in
 * the case), the back, the spine (left), the opening edge (right), and round
 * each corner a curved piece joining a side to the top or the bottom, so a
 * side ends where the front's corner does (1.5.3's sides ran the case's full
 * height, past the front's rounded corners: on a PS3 case the spine stood
 * taller than the corners). The same model for every game of a console, seen
 * as it is: a case to the right shows its spine, one to the left its opening
 * edge. A case is convex: only the pieces turned to the eye are drawn and
 * none hides another. */
#define CM_SEG 6          /* pieces round a corner (1.5.6: 6, the side's ends rounded too) */

/* the corners' radius, of the case's height (the case pictures' corners) */
static float case_round(int plat, int cased)
{
    if (!cased) return 0.0f;                       /* Game Cases off: the cover's own square corners */
    return plat == PLAT_PS3 ? 5.0f / 171.5f : plat == PLAT_PS2 ? 3.0f / 190.0f : 1.0f / 125.0f;   /* 1.5.5: PS3 measured 5 mm */
}

/* the opening edge's look */
static int side_edge(int plat, int cased)
{
    if (!cased) return SPINE_SHADE;
    return plat == PLAT_PS3 ? SPINE_EDGE_PS3 : plat == PLAT_PS1 ? SPINE_EDGE_PS1 : SPINE_EDGE;
}

/* a point of the case on the screen: x across from its middle (scaled
 * units), fy down its height (0..1), z back from its front */
static void case_pt(const CoverPos *p, float c, float sn, float x, float fy, float z, float *sx, float *sy)
{
    float s, y1;
    persp_pt(p, c, sn, x, z, sx, &s);
    persp_ys(p, s, fy, fy, sy, &y1);
}

static float quad_area(const float *x, const float *y)
{
    return (x[0] * y[1] - x[1] * y[0]) + (x[1] * y[2] - x[2] * y[1]) + (x[2] * y[3] - x[3] * y[2]) + (x[3] * y[0] - x[0] * y[3]);
}

/* 1.5.4: a side's rounded edges, where it meets the front and the back (the
 * plastic of a real case is rounded there), of the case's thickness */
#define CM_BEV 2          /* pieces round each of them (a narrow side: 1) */
static float case_bevel(int plat, int cased)
{
    if (!cased) return 0.0f;
    return plat == PLAT_PS3 ? 2.0f / 12.0f : plat == PLAT_PS2 ? 2.5f / 14.0f : 0.8f / 10.4f;
}

/* 1.5.8: the ends of a side: the case's rounded corners at the top and the
 * bottom, as a real case's are: rounded from the side over to the top (rr, the
 * front's corner) and, near the front and the back, rounded into them too (rb,
 * the edges' rounding: case_bevel), so the corner is round every way and meets
 * the front's rounded corner and the side's rounded edges with no gap (1.5.6
 * pulled the pieces back from the front and the back instead: a sliver of the
 * corner was missing, most on the outer cases of the Carousel). A grid: round
 * the side's profile (front edge, flat, back edge: nb pieces each edge) by
 * CM_SEG pieces round the corner. Into the open batch; ref = the flat side's
 * own winding on the screen (it is turned to us): a piece wound the same way
 * is too. u along the profile (S, front at uf), v = the height.
 * mirror > 0: the bottom end mirrored in the floor, as its reflection (alpha
 * by its distance from the floor, mirror = its strength there) */
static void side_ends(const CoverPos *p, float c, float sn, float depth, int right, float rr, float rb, int nb,
                      float uf, float ub, float lit, float alpha, float ref, float mirror)
{
    enum { KM = 2 * CM_BEV + 2 };
    float hw = p->w * PA() * 0.5f, rx = rr * p->h, sg = right ? 1.0f : -1.0f, cxl = hw - rx;
    float X[KM][CM_SEG + 1], Y[KM][CM_SEG + 1], YM[KM][CM_SEG + 1], FY[KM][CM_SEG + 1], U[KM], SNA[CM_SEG + 1], total;
    int end, i, k, K = 2 * nb + 2;
    if (rr <= 0.0f || rx <= 0.0f) return;
    if (rb > rx) rb = rx;
    total = 3.1415927f * rb + (depth - 2.0f * rb);
    for (k = 0; k < K; k++) {
        float S = k <= nb ? 1.5707964f * rb * (float)k / (float)nb
                          : 1.5707964f * rb + (depth - 2.0f * rb) + 1.5707964f * rb * (float)(k - nb - 1) / (float)nb;
        U[k] = uf + (ub - uf) * (total > 0.0f ? S / total : (k <= nb ? 0.0f : 1.0f));
    }
    for (end = (mirror > 0.0f ? 1 : 0); end < 2; end++) {
        int flip = (end == 0) != (right != 0);           /* the outline's way round (see the strips' ref) */
        for (k = 0; k < K; k++) {
            float ph = k <= nb ? 1.5707964f * (1.0f - (float)k / (float)nb) : 1.5707964f * (float)(k - nb - 1) / (float)nb;
            float off = rx - rb + rb * cosf(ph), z = k <= nb ? rb - rb * sinf(ph) : depth - rb + rb * sinf(ph);
            for (i = 0; i <= CM_SEG; i++) {
                float an = (float)i / (float)CM_SEG * 1.5707964f, x = sg * (cxl + off * cosf(an)), sx, sc, y1;
                float fy = end ? (1.0f - rr) + off * sinf(an) / p->h : rr - off * sinf(an) / p->h;
                SNA[i] = sinf(an);
                persp_pt(p, c, sn, x, z, &sx, &sc);
                X[k][i] = sx; FY[k][i] = fy;
                persp_ys(p, sc, fy, fy, &Y[k][i], &y1);
                if (mirror > 0.0f) persp_ys(p, sc, 2.0f - fy, 2.0f - fy, &YM[k][i], &y1);
            }
        }
        for (k = 0; k < K - 1; k++)
            for (i = 0; i < CM_SEG; i++) {
                int ia = flip ? i + 1 : i, ib = flip ? i : i + 1, q;
                int kk[4], ii[4];
                float QX[4], QY[4], l, sm = (SNA[i] + SNA[i + 1]) * 0.5f;
                kk[0] = k; ii[0] = ia; kk[1] = k; ii[1] = ib; kk[2] = k + 1; ii[2] = ib; kk[3] = k + 1; ii[3] = ia;
                for (q = 0; q < 4; q++) { QX[q] = X[kk[q]][ii[q]]; QY[q] = Y[kk[q]][ii[q]]; }
                if (quad_area(QX, QY) * ref <= 0.0f) continue;   /* turned away (or no size) */
                l = sf_minf(lit * (end ? 1.0f - 0.12f * sm : 1.0f + 0.10f * sm), 1.1f);   /* the light from above (1.6.2: gentler) */
                for (q = 0; q < 4; q++) {
                    float v = sf_clampf(FY[kk[q]][ii[q]], 0.0f, 1.0f), al = alpha;
                    if (mirror > 0.0f) al = mirror * clamp01(1.0f - (1.0f - FY[kk[q]][ii[q]]) / REFLECT_DEPTH);
                    r_qvtx(QX[q], mirror > 0.0f ? YM[kk[q]][ii[q]] : QY[q], U[kk[q]], v, shade(0xFFFFFFFFu, l, al));
                }
            }
    }
}

/* 1.5.6: the front of a case in perspective with its rounded corners (rr of
 * its height), filled top to bottom: nine pieces of the soft disc texture,
 * its quarters in the corners (one batch) */
static void persp_rrect_fill(const CoverPos *p, float yaw, float rr, uint32_t top, uint32_t bot)
{
    float c = cosf(yaw), sn = sinf(yaw), hw = p->w * PA() * 0.5f, fx = hw > 0.0f ? rr * p->h / (2.0f * hw) : 0.0f;
    float fxs[4], fys[4], uv[4] = { 0.0f, 0.5f, 0.5f, 1.0f }, X[4][4], Y[4][4];
    uint32_t col[4];
    int i, j;
    if (rr <= 0.0f || fx >= 0.5f) {
        Persp all;
        persp_sub(p, yaw, 0.0f, 1.0f, 0.0f, 1.0f, &all);
        persp_fill(&all, top, bot);
        return;
    }
    fxs[0] = 0.0f; fxs[1] = fx; fxs[2] = 1.0f - fx; fxs[3] = 1.0f;
    fys[0] = 0.0f; fys[1] = rr; fys[2] = 1.0f - rr; fys[3] = 1.0f;
    for (j = 0; j < 4; j++) col[j] = sf_col_mix(top, bot, fys[j]);
    for (i = 0; i < 4; i++) {
        float sx, sc, y1;
        persp_pt(p, c, sn, -hw + fxs[i] * 2.0f * hw, 0.0f, &sx, &sc);
        for (j = 0; j < 4; j++) { X[i][j] = sx; persp_ys(p, sc, fys[j], fys[j], &Y[i][j], &y1); }
    }
    r_quads_begin(TEX_DISC);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            r_qvtx(X[i][j], Y[i][j], uv[i], uv[j], col[j]);
            r_qvtx(X[i + 1][j], Y[i + 1][j], uv[i + 1], uv[j], col[j]);
            r_qvtx(X[i + 1][j + 1], Y[i + 1][j + 1], uv[i + 1], uv[j + 1], col[j + 1]);
            r_qvtx(X[i][j + 1], Y[i][j + 1], uv[i], uv[j + 1], col[j + 1]);
        }
    r_quads_end();
}

/* the side's profile seen from above, front edge (k = 0) to back edge
 * (k = 2 * nb + 1): round the front's edge, the flat side, round the back's
 * edge; where each point is (x across from the middle, z back from the
 * front) and the way the plastic faces there (outward normal) */
static void side_profile(float hw, float D, float rb, int nb, int right, int k, float *x, float *z, float *nx, float *nz)
{
    float ph, sx = right ? 1.0f : -1.0f;
    if (k <= nb) {
        ph = 1.5707964f * (1.0f - (float)k / (float)nb);
        *x = sx * (hw - rb + rb * cosf(ph)); *z = rb - rb * sinf(ph);
        *nx = sx * cosf(ph); *nz = -sinf(ph);
    } else {
        ph = 1.5707964f * (float)(k - nb - 1) / (float)nb;
        *x = sx * (hw - rb + rb * cosf(ph)); *z = D - rb + rb * sinf(ph);
        *nx = sx * cosf(ph); *nz = sinf(ph);
    }
}

/* the light on the cases: one light at the upper left, in front; the half
 * way between it and the eye (Blinn), for the case just placed */
#define CL_X (-0.55f)
#define CL_Z (-0.835f)
typedef struct { float hx, hz; } CaseLight;
static void case_light_setup(CaseLight *L)
{
    float f = F3_FOCAL * H(), vx = -g_f3_wx, vz = -(f + g_f3_wz), vn = sqrtf(vx * vx + vz * vz), hn;
    if (vn > 0.0f) { vx /= vn; vz /= vn; }
    L->hx = CL_X + vx; L->hz = CL_Z + vz;
    hn = sqrtf(L->hx * L->hx + L->hz * L->hz);
    if (hn > 0.0f) { L->hx /= hn; L->hz /= hn; }
}
/* diff: how much light a face turned to (nx, nz) (seen from above) gets;
 * spec: its gloss towards the eye (cos^36, by squaring: cheap on the PPU) */
static void case_light_at(const CaseLight *L, float nx, float nz, float *diff, float *spec)
{
    float d = nx * CL_X + nz * CL_Z, h = nx * L->hx + nz * L->hz, h4, h32;
    *diff = d > 0.0f ? d : 0.0f;
    if (h <= 0.0f) { *spec = 0.0f; return; }
    h4 = h * h; h4 *= h4;
    h32 = h4 * h4; h32 *= h32; h32 *= h32;
    *spec = h32 * h4;
}

/* how glossy a case's plastic is */
static float case_gloss(int plat, int cased) { return !cased ? 0.20f : plat == PLAT_PS2 ? 0.38f : 0.55f; }

/* a strip of a side (upright edges) into the open batch */
static void strip_q(float xl, float yl0, float yl1, float sl, float xr, float yr0, float yr1, float sr, float ul, float ur,
                    float v0, float v1, uint32_t top, uint32_t bot)
{
    float wl = sl > 0.0f ? 1.0f / sl : 1.0f, wr = sr > 0.0f ? 1.0f / sr : 1.0f;   /* 1.5.7: true perspective */
    r_qvtx_w(xl, yl0, ul, v0, top, wl); r_qvtx_w(xr, yr0, ur, v0, top, wr);
    r_qvtx_w(xr, yr1, ur, v1, bot, wr); r_qvtx_w(xl, yl1, ul, v1, bot, wl);
}

/* a side of the case model: right = 0 the spine, 1 the opening edge.
 * spine_tex >= 0: the game's own printed spine (PS3, from its cover scan).
 * Drawn as its profile: strips round its rounded edges and its flat part,
 * each lit for the way it faces (a gloss moves over them as it turns), the
 * curved pieces at its ends. A small side (or one under a panel): one strip.
 * Each layer of it is one batch (the paper, the plastic with its ends and
 * outline, the gloss): the PS3 pays for every texture change. */
static void draw_case_side(const App *a, int plat, const Game *g, const CoverPos *p, float yaw, float depth, int right,
                           float alpha, int no_cover, int cased, float refl, int spine_tex, int cover_tex, float lc)
{
    enum { NPM = 2 * CM_BEV + 2 };
    int sp = right ? side_edge(plat, cased) : side_spine(plat, cased), bl = 0, k, n = 0, ref, nb = CM_BEV, np, il = -1, ir = -1;
    int art = !right && spine_tex >= 0 && sp == SPINE_PS3;
    int paper = (sp == SPINE_PS3 && !art) || sp == SPINE_SHADE;
    float c = cosf(yaw), sn = sinf(yaw), hw = p->w * PA() * 0.5f, rr = case_round(plat, cased), rb = case_bevel(plat, cased) * depth;
    float PX[NPM], PZ[NPM], NX[NPM], NZ[NPM], S[NPM], SX[NPM], SS[NPM], s0, s1, total, gloss = case_gloss(plat, cased);
    float QXL[NPM], QSL[NPM], QXR[NPM], QSR[NPM], QUA[NPM], QUB[NPM], QL[NPM], QSP[NPM];
    float pmt, pmb, l_flat, wpx, ex = 1.0f / sf_maxf(d_screen()->px, 0.01f) / PA();
    uint32_t pc = paper ? spine_paper(a, g, no_cover) : 0u;
    /* 1.5.8: a PS3 game with no printed spine of its own: its cover's left
     * edge goes on round the spine, as on a real case where the art wraps
     * round (not mirrored: the cover's edge against the front) */
    int strip = paper && sp == SPINE_PS3 && cover_tex >= 0;
    CaseLight lt;
    Persp sd;
    if (art) sp = SPINE_PS3_CASE;                        /* the clear case over the printed spine */
    persp_side(p, yaw, depth, right, &sd, &bl);
    wpx = (sd.xr - sd.xl) * d_screen()->px * PA();
    if (rr * p->h * d_screen()->px < 2.0f) rr = 0.0f;   /* corners under two pixels: square */
    if (g_f3_lod || g_f3_far || wpx < 6.0f) rb = 0.0f;   /* small, far along the shelf or under a panel: flat */
    else if (wpx < 40.0f) nb = 1;                        /* narrow: one piece round each edge */
    np = 2 * nb + 2;
    pmt = (sp == SPINE_PS3 || art) ? SPINE_PS3_TOP : rr;   /* 1.5.5: the insert level with the front's */
    pmb = (sp == SPINE_PS3 || art) ? SPINE_PS3_BOT : rr;
    spines_u(sp, &s0, &s1);
    case_light_setup(&lt);
    /* the profile, front edge to back edge, and how far round it each point is (0..1) */
    total = 3.1415927f * rb + (depth - 2.0f * rb);
    for (k = 0; k < np; k++) {
        side_profile(hw, depth, rb, nb, right, k, &PX[k], &PZ[k], &NX[k], &NZ[k]);
        persp_pt(p, c, sn, PX[k], PZ[k], &SX[k], &SS[k]);
        if (k <= nb) S[k] = 1.5707964f * rb * (float)k / (float)nb;
        else S[k] = 1.5707964f * rb + (depth - 2.0f * rb) + 1.5707964f * rb * (float)(k - nb - 1) / (float)nb;
        S[k] = total > 0.0f ? S[k] / total : 0.0f;
    }
    ref = SX[nb + 1] > SX[nb] ? 1 : -1;                  /* the flat part's way round: it is turned to us */
    /* 1.6.2: the sides take the front's shade (lc): each lit for the way it
     * faces, they came out up to a third brighter than the front's art, most
     * of all over a bright background. The gloss still shows their shape. */
    l_flat = lc;
    (void)bl;
    /* the strips turned to us, each lit for the way it faces */
    for (k = 0; k < np - 1; k++) {
        float dx = SX[k + 1] - SX[k], nx = NX[k] + NX[k + 1], nz = NZ[k] + NZ[k + 1], nn, diff, spec;
        int ia = dx > 0.0f ? k : k + 1, ib = dx > 0.0f ? k + 1 : k;   /* its left and right ends on the screen */
        if ((dx > 0.0f ? 1 : -1) != ref || sf_absf(dx) * d_screen()->px * PA() < 0.05f) continue;   /* turned away or edge-on */
        nn = sqrtf(nx * nx + nz * nz);
        if (nn > 0.0f) { nx /= nn; nz /= nn; }
        case_light_at(&lt, nx * c - nz * sn, nx * sn + nz * c, &diff, &spec);
        QXL[n] = SX[ia]; QSL[n] = SS[ia]; QXR[n] = SX[ib]; QSR[n] = SS[ib];
        QUA[n] = 1.0f - S[ia]; QUB[n] = 1.0f - S[ib];   /* across it: 1 at the front, 0 at the back */
        QL[n] = lc;
        (void)diff;
        QSP[n] = (g_f3_lod || g_f3_far) ? 0.0f : spec * gloss * alpha;
        if (il < 0 || QXL[n] < QXL[il]) il = n;
        if (ir < 0 || QXR[n] > QXR[ir]) ir = n;
        n++;
    }
    if (n == 0) return;
    if (refl > 0.0f && !g_f3_lod) {
        /* 1.5.8: its reflection in the floor: the strips mirrored (the
         * paper's, then the plastic's) and the rounded bottom end mirrored
         * too, so it curves like the case (1.5.4 to 1.5.7: one square strip) */
        float vb = 1.0f - REFLECT_DEPTH, ar = refl * (1.0f - rr / REFLECT_DEPTH);
        if (paper || art) {
            float pa0 = refl * (1.0f - pmb / REFLECT_DEPTH), pv1 = (vb - pmt) / sf_maxf(0.05f, 1.0f - pmb - pmt);
            r_quads_begin(art ? spine_tex : strip ? cover_tex : TEX_DISC);
            for (k = 0; k < n; k++) {
                float yl0, yl1, yr0, yr1, l = QL[k];
                persp_ys(p, QSL[k], 1.0f + pmb, 1.0f + REFLECT_DEPTH, &yl0, &yl1);
                persp_ys(p, QSR[k], 1.0f + pmb, 1.0f + REFLECT_DEPTH, &yr0, &yr1);
                if (art) strip_q(QXL[k], yl0, yl1, QSL[k], QXR[k], yr0, yr1, QSR[k], QUA[k], QUB[k], 1.0f, pv1,
                                 shade(0xFFFFFFFFu, l, pa0), shade(0xFFFFFFFFu, l, 0.0f));
                else if (strip) strip_q(QXL[k], yl0, yl1, QSL[k], QXR[k], yr0, yr1, QSR[k], 0.10f * (1.0f - QUA[k]), 0.10f * (1.0f - QUB[k]),
                                        1.0f, pv1, shade(0xFFFFFFFFu, l, pa0), shade(0xFFFFFFFFu, l, 0.0f));
                else strip_q(QXL[k], yl0, yl1, QSL[k], QXR[k], yr0, yr1, QSR[k], 0.5f, 0.5f, 0.5f, 0.5f, shade(pc, l, pa0), shade(pc, l, 0.0f));
            }
            r_quads_end();
        }
        r_quads_begin(TEX_SPINES);
        for (k = 0; k < n; k++) {
            float yl0, yl1, yr0, yr1, l = QL[k];
            persp_ys(p, QSL[k], 1.0f + rr, 1.0f + REFLECT_DEPTH, &yl0, &yl1);
            persp_ys(p, QSR[k], 1.0f + rr, 1.0f + REFLECT_DEPTH, &yr0, &yr1);
            strip_q(QXL[k], yl0, yl1, QSL[k], QXR[k], yr0, yr1, QSR[k], s0 + (s1 - s0) * QUA[k], s0 + (s1 - s0) * QUB[k], 1.0f - rr, vb,
                    shade(0xFFFFFFFFu, l, ar), shade(0xFFFFFFFFu, l, 0.0f));
        }
        if (rr > 0.0f) {
            float X[4], Y[4], xs = right ? hw : -hw, ft = right ? 1.0f - rr : rr, fb = right ? rr : 1.0f - rr;
            case_pt(p, c, sn, xs, ft, 0.0f, &X[0], &Y[0]);
            case_pt(p, c, sn, xs, fb, 0.0f, &X[1], &Y[1]);
            case_pt(p, c, sn, xs, fb, depth, &X[2], &Y[2]);
            case_pt(p, c, sn, xs, ft, depth, &X[3], &Y[3]);
            side_ends(p, c, sn, depth, right, rr, rb, nb, s1, s0, l_flat, alpha, quad_area(X, Y), refl);
        }
        r_quads_end();
    }
    if (paper || art) {                                  /* the paper (PS3: inside the clear plastic) */
        r_quads_begin(art ? spine_tex : strip ? cover_tex : TEX_DISC);
        for (k = 0; k < n; k++) {
            float yl0, yl1, yr0, yr1, l = QL[k];
            persp_ys(p, QSL[k], pmt, 1.0f - pmb, &yl0, &yl1);
            persp_ys(p, QSR[k], pmt, 1.0f - pmb, &yr0, &yr1);
            if (art) strip_q(QXL[k], yl0, yl1, QSL[k], QXR[k], yr0, yr1, QSR[k], QUA[k], QUB[k], 0.0f, 1.0f,
                             shade(0xFFFFFFFFu, l, alpha), shade(0xFFFFFFFFu, l, alpha));
            else if (strip) strip_q(QXL[k], yl0, yl1, QSL[k], QXR[k], yr0, yr1, QSR[k], 0.10f * (1.0f - QUA[k]), 0.10f * (1.0f - QUB[k]),
                                    0.0f, 1.0f, shade(0xFFFFFFFFu, l, alpha), shade(0xFFFFFFFFu, l, alpha));
            else strip_q(QXL[k], yl0, yl1, QSL[k], QXR[k], yr0, yr1, QSR[k], 0.5f, 0.5f, 0.5f, 0.5f, shade(pc, l, alpha), shade(pc, l, alpha));
        }
        r_quads_end();
    }
    /* the plastic (the side's texture: its front at s1, its back at s0), its
     * rounded ends, a one-pixel fade outside its upright outline */
    r_quads_begin(TEX_SPINES);
    for (k = 0; k < n; k++) {
        float yl0, yl1, yr0, yr1, l = QL[k];
        persp_ys(p, QSL[k], rr, 1.0f - rr, &yl0, &yl1);
        persp_ys(p, QSR[k], rr, 1.0f - rr, &yr0, &yr1);
        strip_q(QXL[k], yl0, yl1, QSL[k], QXR[k], yr0, yr1, QSR[k], s0 + (s1 - s0) * QUA[k], s0 + (s1 - s0) * QUB[k], rr, 1.0f - rr,
                shade(0xFFFFFFFFu, l, alpha), shade(0xFFFFFFFFu, l, alpha));
        if (!g_f3_lod && !g_f3_far && (k == il || k == ir)) {
            int left = k == il;
            float x = left ? QXL[k] : QXR[k], y0 = left ? yl0 : yr0, y1 = left ? yl1 : yr1;
            float u = s0 + (s1 - s0) * (left ? QUA[k] : QUB[k]), d = left ? -ex : ex;
            uint32_t t = shade(0xFFFFFFFFu, l, alpha), bt = shade(0xFFFFFFFFu, l, alpha);
            r_qvtx(x, y0, u, rr, t); r_qvtx(x + d, y0, u, rr, t & 0xFFFFFF00u);
            r_qvtx(x + d, y1, u, 1.0f - rr, bt & 0xFFFFFF00u); r_qvtx(x, y1, u, 1.0f - rr, bt);
            if (il == ir && left) {                      /* one strip: both its edges */
                x = QXR[k]; y0 = yr0; y1 = yr1; u = s0 + (s1 - s0) * QUB[k];
                r_qvtx(x, y0, u, rr, t); r_qvtx(x + ex, y0, u, rr, t & 0xFFFFFF00u);
                r_qvtx(x + ex, y1, u, 1.0f - rr, bt & 0xFFFFFF00u); r_qvtx(x, y1, u, 1.0f - rr, bt);
            }
        }
    }
    if (rr > 0.0f && !g_f3_lod) {
        /* the curved pieces at its ends; their winding against the flat side's
         * (the way round the outline the caps use: down the spine, up the opening edge) */
        float X[4], Y[4], xs = right ? hw : -hw, ft = right ? 1.0f - rr : rr, fb = right ? rr : 1.0f - rr;
        case_pt(p, c, sn, xs, ft, 0.0f, &X[0], &Y[0]);
        case_pt(p, c, sn, xs, fb, 0.0f, &X[1], &Y[1]);
        case_pt(p, c, sn, xs, fb, depth, &X[2], &Y[2]);
        case_pt(p, c, sn, xs, ft, depth, &X[3], &Y[3]);
        side_ends(p, c, sn, depth, right, rr, rb, nb, s1, s0, l_flat, alpha, quad_area(X, Y), 0.0f);
    }
    r_quads_end();
    {   /* the gloss on the plastic */
        int open = 0;
        /* 1.6.3: on a PS3 spine, not over the clear cap and foot: there the
         * sheen made them lighter than the front's clear strip (most of all
         * over a bright background); the rounded ends had none already */
        float g0 = (sp == SPINE_PS3 || sp == SPINE_PS3_CASE) ? sf_maxf(rr, pmt) : rr;
        float g1 = (sp == SPINE_PS3 || sp == SPINE_PS3_CASE) ? 1.0f - sf_maxf(rr, pmb) : 1.0f - rr;
        for (k = 0; k < n; k++) {
            float yl0, yl1, yr0, yr1;
            if (QSP[k] <= 0.012f) continue;
            if (!open) { r_quads_begin(TEX_DISC); open = 1; }
            persp_ys(p, QSL[k], g0, g1, &yl0, &yl1);
            persp_ys(p, QSR[k], g0, g1, &yr0, &yr1);
            strip_q(QXL[k], yl0, yl1, QSL[k], QXR[k], yr0, yr1, QSR[k], 0.5f, 0.5f, 0.5f, 0.5f,
                    sf_col_alpha(0xFFFFFFFFu, QSP[k]), sf_col_alpha(0xFFFFFFFFu, QSP[k] * 0.55f));
        }
        if (open) r_quads_end();
    }
}

/* the game's name down its spine, under the console's mark */
static void draw_spine_title(const App *a, int plat, const Game *g, const Persp *sd, int cased, int no_cover, float bs, float alpha)
{
    float q[8], t0, t1, wpx = (sd->xr - sd->xl) * d_screen()->px * PA();
    int sp = side_spine(plat, cased);
    if (wpx < 13.0f || alpha <= 0.02f) return;           /* readable only */
    if (sp == SPINE_SHADE) { t0 = 0.06f; t1 = 0.94f; }
    else if (sp == SPINE_PS3) { t0 = SPINE_PS3_TOP + SPINE_PS3_BAND + 0.024f; t1 = 1.0f - SPINE_PS3_BOT - 0.02f; }
    else if (sp == SPINE_PS2) { t0 = SPINE_PS2_HEAD + 0.025f; t1 = 0.955f; }
    else { t0 = 0.25f; t1 = 0.93f; }
    q[0] = sd->xl; q[1] = sd->yl0; q[2] = sd->xr; q[3] = sd->yr0; q[4] = sd->xr; q[5] = sd->yr1; q[6] = sd->xl; q[7] = sd->yl1;
    if (sp == SPINE_PS3 || sp == SPINE_SHADE) {           /* on a light paper, a dark edge round the letters */
        uint32_t pc = spine_paper(a, g, no_cover);
        float luma = (0.30f * (float)(pc >> 24) + 0.59f * (float)((pc >> 16) & 255u) + 0.11f * (float)((pc >> 8) & 255u)) / 255.0f;
        if (luma > 0.50f || sp == SPINE_PS3) {   /* 1.5.8: on the cover's edge (any colour) always */
            float o = 1.0f / sf_maxf(d_screen()->px, 0.01f), q2[8];
            int i;
            for (i = 0; i < 8; i++) q2[i] = q[i] + (i & 1 ? o : o / PA());
            d_text_down(&g_font_main, q2, case_depth(plat), 0.46f, t0, t1, sf_col_alpha(0x000000FFu, 0.75f * alpha), lib_title(a->lib, g));
        }
    }
    d_text_down(&g_font_main, q, case_depth(plat), 0.46f, t0, t1, shade(0xF2F3F6FFu, sf_minf(1.0f, 0.35f + bs), alpha), lib_title(a->lib, g));
}

static void draw_cover_3d(const App *a, int plat, const Game *g, const CoverPos *p, float yaw, float alpha, int tex, float art,
                          int no_cover, int spine_tex)
{
    int cased = layout_case_image_active(plat) && g_case_tex[plat] >= 0;
    float c = cosf(yaw), sn = sinf(yaw), f = F3_FOCAL * H(), depth = case_depth(plat) * p->h;
    /* which faces are turned towards the eye (from the case's middle) */
    float vf = -sn * g_f3_wx + c * (f + g_f3_wz), vl = c * g_f3_wx + sn * (f + g_f3_wz);
    int front = vf > 0.0f, rface = vl < 0.0f, side = sf_absf(vl) > 0.035f * f, bl = 1;
    /* 1.5.3: on the shelves only the spines show: a front (or back) fades as
     * its case reaches its place (the neighbour stands against it; drawn, it
     * looked as if other cases stood behind it) */
    float ff = g_flow3d == FLOW_STYLE_TILTED ? clamp01((0.95f - g_f3_a) / 0.35f) : 1.0f;
    float b = p->bright;                    /* 1.6.2: one shade for all its faces: the front, the spine, the opening edge alike */
    float bs = p->bright * (rface ? 0.34f + 0.42f * sf_absf(sn) : 0.40f + 0.45f * sf_absf(sn));   /* the light comes from the upper left */
    float k = a->settings.reflections ? REFLECT_ALPHA * alpha * p->bright * g_f3_reflk : 0.0f;
    CaseWindow cw;
    Persp all, win, sd, bk;
    if (alpha <= 0.003f) return;
    if (tex < 0) art = 0.0f;
    layout_case_window(plat, &cw);
    memset(&sd, 0, sizeof(sd));
    memset(&bk, 0, sizeof(bk));
    if (front) {
        persp_sub(p, yaw, 0.0f, 1.0f, 0.0f, 1.0f, &all);
        persp_sub(p, yaw, cw.x0, cw.x1, cw.y0, cw.y1, &win);
    } else {
        persp_back(p, yaw, depth, &bk);
        all = bk;
    }
    if (side) persp_side(p, yaw, depth, rface, &sd, &bl);
    (void)bl;
    if (k > 0.0f && front && ff > 0.01f && !g_f3_far) {   /* the front's mirror image under its bottom edge */
        int rt = cased ? g_case_tex[plat] : (art > 0.0f ? tex : -1);
        float dl = p->h * REFLECT_DEPTH * all.sl, dr = p->h * REFLECT_DEPTH * all.sr;
        d_set_persp_aa(0);                         /* 1.5.2: they fade out: no edge fades (cheaper) */
        if (rt >= 0)
            d_tex_persp(rt, 0.0f, 1.0f, 1.0f, 1.0f - REFLECT_DEPTH, all.xl, all.yl1, all.yl1 + dl, all.sl, all.xr, all.yr1, all.yr1 + dr,
                        all.sr, sf_col_alpha(0xFFFFFFFFu, k * ff), sf_col_alpha(0xFFFFFFFFu, 0.0f));
        d_set_persp_aa(!g_f3_lod && !g_f3_far);
    }
    if (side) {
        /* 1.5.3: the spines' reflections too (they stood out without), as
         * strong as the covers': the side's own shading already darkens its
         * colour, so its strength isn't scaled by that light a second time.
         * 1.5.4: the case model's side: the spine on the left, the opening
         * edge on the right, as the case is turned (no more mirrored cases) */
        draw_case_side(a, plat, g, p, yaw, depth, rface, alpha, no_cover, cased, (g_f3_lod || g_f3_far) ? 0.0f : k, spine_tex,
                       art > 0.5f ? tex : -1, b);
        if (!g_f3_lod && !rface && !(spine_tex >= 0 && cased && plat == PLAT_PS3))   /* a printed spine has its own name */
            draw_spine_title(a, plat, g, &sd, cased, no_cover, bs, alpha);
    }
    if (ff <= 0.01f) return;
    alpha *= ff;
    if (!front) {                                  /* its back: the case's own plastic */
        if (!g_f3_lod) {
            float s0, s1;
            persp_fill(&bk, shade(0x16171CFFu, b * 1.05f, alpha), shade(0x16171CFFu, b * 0.85f, alpha));
            if (cased && plat == PLAT_PS3) {       /* clear plastic over it (1.5.5: colourless, a little frosted) */
                persp_fill(&bk, shade(0xD6DCE4FFu, b, alpha * 0.42f), shade(0xD6DCE4FFu, b * 0.85f, alpha * 0.38f));
            } else if (cased && plat == PLAT_PS1) {  /* clear round the tray */
                spines_u(SPINE_EDGE_PS1, &s0, &s1);
                persp_tex(TEX_SPINES, s0, s1, 0.0f, 1.0f, &bk, shade(0xFFFFFFFFu, b, alpha * 0.8f), shade(0xFFFFFFFFu, b * 0.85f, alpha * 0.8f));
            }
        }
        return;
    }
    if (all.xr - all.xl < 1.0f) return;
    if (art < 1.0f) {
        float pa2 = alpha * (1.0f - art);
        if (no_cover) {
            float hue = (float)(sf_hash(lib_title(a->lib, g)) & 0xFFFF) / 65535.0f;
            uint32_t cc = sf_hsv(hue, 0.42f, 0.58f, 255);
            persp_fill(&win, shade(cc, b, pa2), shade(cc, b * 0.85f, pa2));
        } else {
            persp_fill(&win, shade(0x1E1F24FFu, b, pa2), shade(0x1E1F24FFu, b, pa2));
        }
    }
    if (art > 0.0f)
        persp_tex(tex, 0.0f, 1.0f, 0.0f, 1.0f, &win, shade(0xFFFFFFFFu, b, alpha * art), shade(0xFFFFFFFFu, b, alpha * art));
    if (cased)
        persp_tex(g_case_tex[plat], 0.0f, 1.0f, 0.0f, 1.0f, &all, shade(0xFFFFFFFFu, b, alpha), shade(0xFFFFFFFFu, b, alpha));
    if (cased && !g_f3_lod) {                       /* 1.5.4: the light's gloss on the clear sleeve as it turns */
        float diff, spec;
        CaseLight cl;
        case_light_setup(&cl);
        case_light_at(&cl, sn, -c, &diff, &spec);
        spec *= case_gloss(plat, cased) * 0.75f;
        /* 1.5.6: in the case's rounded outline (a plain quad lit the plastic's
         * corners square, most of all on the case to the left in Carousel) */
        if (spec > 0.01f) persp_rrect_fill(p, yaw, case_round(plat, cased), sf_col_alpha(0xFFFFFFFFu, spec * alpha),
                                           sf_col_alpha(0xFFFFFFFFu, spec * alpha * 0.45f));
    }
}

/* Draw one tab's cover row. xoff = horizontal slide (logical), alpha = fade. */
static float g_scroll_bias;   /* 0.8.7: motion blur, the row drawn a little behind / ahead (games) */
static float g_ui_k = 1.0f;   /* 0.8.7: how much of the cover flow's UI shows (Hide Cover Flow UI) */

static void draw_flow_row(App *a, int tab, float xoff, float alpha)
{
    const GameList *gl = &a->lib->tab[tab];
    float scroll = a->view[tab].scroll.x + g_scroll_bias;
    int center = (int)floorf(scroll + 0.5f), k;
    const Screen *s = d_screen();
    /* display mode (Square): the selected case grows to DISPLAY_H of the
     * screen, centered; the others slide aside and dim */
    /* 0.8.0: Game Settings / Choose Disc show the big case on the left */
    float pg = (tab == a->tab && (a->panel == PANEL_GAME || a->panel == PANEL_DISC)) ? ease_in_out(a->panel_anim) : 0.0f;
    float de = tab == a->tab ? sf_maxf(ease_in_out(a->display_t), pg) : 0.0f;
    float fl = tab == a->tab ? a->view[tab].flat : 0.0f, pitch;
    CoverPos big;
    g_flow3d = a->settings.flow_style >= FLOW_STYLE_TILTED ? a->settings.flow_style : 0;   /* 1.5.0 */
    if (g_flow3d) {
        CoverPos c0;
        fl = 0.0f;
        layout_cover(s, tab < PLAT_COUNT ? tab : PLAT_PS3, 0.0f, &c0);   /* 1.5.2: the floor's horizon */
        g_f3_hz = c0.cy - (g_flow3d == FLOW_STYLE_TILTED ? F3_HZ_TILTED : F3_HZ_CAROUSEL) * c0.h;
        g_f3_floor = c0.cy + c0.h * 0.5f;              /* 1.5.4 */
        if (g_flow3d == FLOW_STYLE_CAROUSEL) carousel_setup(s, tab, gl);   /* 1.5.7 (1.5.3: carousel_step) */
        shelf_sizes(s);                                /* 1.5.4 */
        /* 1.5.2: under a panel (Settings, Game Settings...) the flow is dimmed
         * or behind glass: fewer details, so the PS3 keeps 60 fps with both */
        g_f3_lod = a->panel != PANEL_NONE && a->panel_anim > 0.25f;
        d_set_persp_aa(!g_f3_lod);
    }
    {
        CoverPos q1, q2;
        layout_cover(s, tab < PLAT_COUNT ? tab : PLAT_PS1, 1.0f, &q1);
        layout_cover(s, tab < PLAT_COUNT ? tab : PLAT_PS1, 2.0f, &q2);
        pitch = q2.cx - q1.cx;           /* the neighbours' spacing */
    }
    layout_cover(s, sel_plat(a, tab), 0.0f, &big);
    {
        float sc = DISPLAY_H / layout_sel_h();
        big.h *= sc; big.w *= sc;
        big.cy = DISPLAY_CY * H();
        big.cx = sf_lerp(big.cx, W() * 0.265f, pg) + xoff;
        big.bright = 1.0f;
    }
    if (gl->count <= 0 && tab == TAB_FAV) {          /* 1.5.0 */
        float cy = H() * layout_flow_cy();
        d_badge(ICON_STAR, W() * 0.5f + xoff, cy - H() * 0.085f, H() * 0.070f, sf_col_alpha(0xFFFFFFC0u, alpha));
        d_text(&g_font_main, W() * 0.5f + xoff, cy, H() * 0.040f, sf_col_alpha(TH_TEXT, alpha), "No favorites yet", ALIGN_CENTER);
        d_text(&g_font_main, W() * 0.5f + xoff, cy + H() * 0.055f, H() * 0.024f, sf_col_alpha(TH_TEXT_DIM, alpha),
               "Turn Favorite on in a game's Game Settings. The games you play show up here too.", ALIGN_CENTER);
        return;
    }
    if (gl->count <= 0) {
        /* 1.3.0: no demo library: say so, and how to add games */
        float cy = H() * layout_flow_cy();
        d_text(&g_font_main, W() * 0.5f + xoff, cy - H() * 0.025f, H() * 0.040f, sf_col_alpha(TH_TEXT, alpha),
               "There are no games in your library", ALIGN_CENTER);
        d_text(&g_font_main, W() * 0.5f + xoff, cy + H() * 0.035f, H() * 0.024f, sf_col_alpha(TH_TEXT_DIM, alpha),
               "Add games to your PS3 (or a USB / NTFS drive), then Settings > Game Library > Rescan Library", ALIGN_CENTER);
        return;
    }
    if (tab == a->tab) {   /* 0.9.8: the shine sweeps once the row stops on a game */
        static int s_tab = -1, s_idx = -1, s_armed;
        static double s_t0 = -100.0;
        float sx = a->view[tab].scroll.x;
        int c0 = (int)floorf(sx + 0.5f);
        int settled = sf_absf(sx - (float)c0) < 0.02f && sf_absf(a->view[tab].scroll.v) < 0.5f && a->mode != MODE_LOADING;
        if (c0 != s_idx || tab != s_tab) { s_idx = c0; s_tab = tab; s_armed = 1; }
        if (s_armed && settled) { s_t0 = a->time; s_armed = 0; }
        g_shine_p = s_armed ? -1.0f : (float)((a->time - s_t0) / SHINE_TIME);
    } else {
        g_shine_p = 10.0f;
    }
    /* a soft line in the UI color under the selected case: brightest in the
     * middle and fading out at both ends, glowing with the outlines */
    {
        CoverPos c0;
        float frac = sf_absf(scroll - (float)center);
        float la = alpha * (1.0f - sf_minf(1.0f, frac * 2.0f) * 0.6f) * (1.0f - de) * (1.0f - fl) * g_ui_k;
        layout_cover(s, sel_plat(a, tab), 0.0f, &c0);
        if (la > 0.0f) {
            uint32_t col = accent_or(0xFFFFFFFFu, 1.0f) | 0xFFu, clear = col & 0xFFFFFF00u;
            float lw = c0.w * 1.15f, cx = c0.cx + xoff, ly = (g_flow3d ? g_f3_floor : c0.cy + c0.h * 0.5f) + H() * 0.022f;
            float th = H() * 0.0040f, gh = H() * 0.016f;
            uint32_t core = sf_col_alpha(glow(col), la), haze = sf_col_alpha(glow(col), la * 0.22f);
            /* haze */
            d_rect_hgrad(cx - lw * 0.5f, ly - gh * 0.5f, lw * 0.5f, gh, clear, haze);
            d_rect_hgrad(cx, ly - gh * 0.5f, lw * 0.5f, gh, haze, clear);
            /* core line */
            d_rect_hgrad(cx - lw * 0.5f, ly - th * 0.5f, lw * 0.5f, th, clear, core);
            d_rect_hgrad(cx, ly - th * 0.5f, lw * 0.5f, th, core, clear);
        }
    }
    if (g_flow3d == FLOW_STYLE_TILTED && gl->count > 0) {   /* 1.6.7: the shelves' runs, once */
        int pc0 = sf_clampi((int)floorf(scroll), 0, gl->count - 1);
        shelf_runs_prepare(tab, gl, pc0, sf_clampi(pc0 + 1, 0, gl->count - 1));
    }
    for (k = g_flow3d == FLOW_STYLE_TILTED ? shelf_reach(s, tab, gl, scroll, center, xoff) : LY_MAX_DRAW + (fl > 0.0f ? 3 : 0); k >= 0; k--) {   /* 1.5.2: longer shelves; 1.6.7: wall to wall */
        int side;
        for (side = 0; side < (k == 0 ? 1 : 2); side++) {
            int idx = side == 0 ? center - k : center + k;
            CoverPos p;
            float ra, yaw = 0.0f, wfade = 1.0f;
            if (idx < 0 || idx >= gl->count) continue;
            int gp = app_game_plat(tab, &gl->games[idx]);
            tab_cover(s, tab, gl, idx, scroll, &p);
            if (g_flow3d) {                           /* 1.5.0: Tilted / Carousel */
                float run = -1.0f, hw_mid = 0.0f, hp_mid = 0.0f;
                if (g_flow3d == FLOW_STYLE_TILTED) {
                    /* 1.5.4: along the shelf by the cases between (each its own
                     * thickness), sliding from one game's layout to the next's */
                    int c0 = sf_clampi((int)floorf(scroll), 0, gl->count - 1), c1 = sf_clampi(c0 + 1, 0, gl->count - 1);
                    float f = sf_clampf(scroll - (float)c0, 0.0f, 1.0f);
                    hw_mid = sf_lerp(g_sh_hw[app_game_plat(tab, &gl->games[c0])], g_sh_hw[app_game_plat(tab, &gl->games[c1])], f);
                    hp_mid = sf_lerp(g_sh_hp[app_game_plat(tab, &gl->games[c0])], g_sh_hp[app_game_plat(tab, &gl->games[c1])], f);
                    if (sf_absf((float)idx - scroll) > 1.0f && idx != c0 && idx != c1)
                        run = sf_lerp(shelf_run_at(tab, gl, 0, c0, idx), shelf_run_at(tab, gl, 1, c1, idx), f);
                }
                if (g_flow3d == FLOW_STYLE_CAROUSEL) {   /* 1.5.7: its place on the wheel; turning away, or past the last place */
                    g_f3_th = carousel_angle_at(tab, gl, idx, scroll, &wfade);
                    if (sf_absf(g_f3_th) > F3_EDGE || wfade <= 0.003f) continue;
                }
                flow3d_pos(s, gp, (float)idx - scroll, &p, &yaw, run, hw_mid, hp_mid);
            }
            if (fl > 0.0f) {
                /* 0.8.5: fast gliding: every case a neighbour's size at an even pitch,
                 * so nothing grows and shrinks through the middle */
                float dd = (float)idx - scroll, e = ease_in_out(fl);
                CoverPos q;
                layout_cover(s, tab < PLAT_COUNT ? tab : gp, 2.0f, &q);
                p.cx = sf_lerp(p.cx, W() * 0.5f + dd * pitch, e);
                p.cy = sf_lerp(p.cy, q.cy, e);
                p.h = sf_lerp(p.h, q.h, e);
                p.w = sf_lerp(p.w, q.w, e);
                p.bright = sf_lerp(p.bright, sf_maxf(0.40f, 0.88f - sf_absf(dd) * 0.09f), e);
            }
            p.cx += xoff;
            if (de > 0.0f) {
                float dd = (float)idx - scroll, ad = sf_minf(1.0f, sf_absf(dd)), f = de * (1.0f - ad);
                float w0 = p.w;
                p.h = sf_lerp(p.h, big.h, f);
                p.w = sf_lerp(p.w, big.w, f);
                p.cy = sf_lerp(p.cy, big.cy, f);
                p.bright = sf_lerp(p.bright, 1.0f, f);
                p.cx = sf_lerp(p.cx, p.cx + (big.cx - xoff - W() * 0.5f), f);       /* follows the big case */
                /* neighbours make room for the big case (and go when the settings are beside it) */
                p.cx += (dd < 0.0f ? -1.0f : 1.0f) * ad * de * ((big.w - w0) * 0.5f + big.w * 0.04f);
                ra = sf_lerp(1.0f, DISPLAY_DIM, de * ad) * (1.0f - pg * ad);
            } else {
                ra = 1.0f;
            }
            if (p.cx + p.w * 0.5f < 0.0f || p.cx - p.w * 0.5f > W()) continue;
            {
                int slot = cc_lookup(&a->covers, tab, idx), tex = -1, no_cover = 1, stex = -1;
                float art = 0.0f;
                if (slot >= 0) {
                    const CcSlot *cs = &a->covers.slot[slot];
                    if (cs->state == CC_READY && cs->tex >= 0) {
                        tex = cs->tex;
                        stex = cs->spine_tex;        /* 1.5.4 */
                        art = sf_clampf((float)cc_ready_age(&a->covers, slot) / COVER_FADE_FRAMES, 0.0f, 1.0f);
                    }
                    /* while the cover is on its way, show an empty case, not a title card */
                    if (cs->state == CC_LOADING || cs->tex >= 0) no_cover = 0;
                } else if (a->host.covers && !(gl->games[idx].flags & GAME_DEMO)) {
                    no_cover = 0;     /* not queued yet: also on its way */
                }
                yaw *= 1.0f - de;                     /* the big case (Game Settings) faces front */
                if (sf_absf(yaw) > 0.015f) {
                    float fade = 1.0f;
                    if (g_flow3d == FLOW_STYLE_CAROUSEL)   /* 1.5.7: the places decide (1.5.0: from 0.40 rad before the edge) */
                        fade = clamp01((F3_EDGE - sf_absf(g_f3_th)) / 0.15f) * wfade;
                    /* 1.6.7: the shelves now run to the screen's edges: past F3_FULL_K cases a side the
                     * cheaper look, and the reflections fade out on the way (a shelf of 25 cases in full
                     * detail ran at 30 to 45 fps on the PS3) */
                    g_f3_far = g_flow3d == FLOW_STYLE_TILTED && k > F3_FULL_K;
                    g_f3_reflk = g_flow3d == FLOW_STYLE_TILTED ? clamp01((float)(F3_FULL_K - k) / 4.0f) : 1.0f;
                    if (g_f3_far) d_set_persp_aa(0);
                    draw_cover_3d(a, gp, &gl->games[idx], &p, yaw, alpha * ra * fade, tex, art, no_cover, stex);
                    if (g_f3_far) { d_set_persp_aa(!g_f3_lod); g_f3_far = 0; }
                    g_f3_reflk = 1.0f;
                } else {
                    draw_cover(a, app_game_plat(tab, &gl->games[idx]), &gl->games[idx], &p, alpha * ra, tex, art, no_cover,
                               sf_clampf(1.0f - sf_absf((float)idx - scroll) * 2.0f, 0.0f, 1.0f));
                }
            }
        }
    }
    d_set_persp_aa(1);                                /* 1.5.2: the edge fades back for everything else */
}

/* ------------------------------------------------------------------ */
/* Tabs                                                                */

static void pill_text(float cx, float cy, float w, float h, uint32_t fill, const char *txt, float em, uint32_t tc)
{
    d_rrect(cx - w * 0.5f, cy - h * 0.5f, w, h, h * 0.5f, fill);
    d_text(&g_font_main, cx, cy, em, tc, txt, ALIGN_CENTER);
}

/* 1.3.0: the tab bar's PKGi and Web tabs are symbols, not words */
static void tab_icon_bag(float cx, float cy, float s, uint32_t col)
{
    float bw = d_xu(s * 0.80f), bh = s * 0.66f, bx = cx - bw * 0.5f, by = cy - bh * 0.5f + s * 0.12f;
    d_rrect(bx, by, bw, bh, s * 0.08f, col);
    /* the handle: half a ring over the bag */
    d_arc(cx, by + s * 0.02f, s * 0.20f, s * 0.07f, -1.5708f, 1.5708f, col);   /* angle 0 = up */
    /* the bag's opening, cut into it */
    d_rect(bx + bw * 0.12f, by + bh * 0.16f, bw * 0.76f, s * 0.035f, sf_col_alpha(0x000000FFu, 0.35f * (float)(col & 255u) / 255.0f));
}

/* 1.4.1: drawn once, anti-aliased, in the icon atlas (tools/gen_icons.py):
 * a round globe (it was lines and boxes put together at run time) */
static void tab_icon_globe(float cx, float cy, float s, uint32_t col)
{
    d_badge(ICON_GLOBE, cx, cy, s * 0.92f, col);
}

static void draw_tabs(const App *a, float alpha, float yoff)
{
    const Screen *s = d_screen();
    UiMetrics m;
    int i, items[BAR_MAX], n = app_bar_items(a, items);
    float y, hl, hx, hw, tw[BAR_MAX], xs[BAR_MAX + 2], img_h, shoulder_w, total, x;
    layout_ui(s, &m);
    y = m.tabs_y + yoff;
    /* user logos fill most of the pill: fit inside 80% of its height and the
     * straight middle part of its width, keeping the logo's proportions */
    img_h = m.tab_h * 0.80f;
    shoulder_w = d_xu(m.tab_h * 0.62f * icons_aspect(ICON_L1));
    /* 1.3.0: as many pills as the bar has items, centred */
    total = 0.0f;
    for (i = 0; i < n; i++) {
        tw[i] = items[i] == BAR_ALL ? d_xu(m.tab_w * 1.35f) : (items[i] == BAR_PKGI || items[i] == BAR_WEB || items[i] == BAR_FAV) ? d_xu(m.tab_w * 0.62f) : d_xu(m.tab_w);
        if (items[i] == BAR_SEARCH)                  /* 1.5.0: a magnifier and the words */
            tw[i] = sf_minf(d_xu(m.tab_h * 1.25f) + d_text_width(&g_font_main, m.tab_em * 0.78f, a->search_q), d_xu(m.tab_w * 1.6f));
        total += tw[i] + (i ? d_xu(m.tab_gap) : 0.0f);
    }
    x = W() * 0.5f - total * 0.5f;
    for (i = 0; i < n; i++) { xs[i + 1] = x + tw[i] * 0.5f; x += tw[i] + d_xu(m.tab_gap); }
    xs[0] = W() * 0.5f - total * 0.5f - d_xu(m.small_gap) - shoulder_w * 0.5f;
    xs[n + 1] = W() * 0.5f + total * 0.5f + d_xu(m.small_gap) + shoulder_w * 0.5f;
    for (i = 0; i < n; i++) {
        float en = app_bar_enabled(a, items[i]) ? 1.0f : 0.40f, px = xs[i + 1] - tw[i] * 0.5f, py = y - m.tab_h * 0.5f;
        if (g_lit_top > 0.01f)                       /* 1.6.3: on a bright picture: a shadow under it (1.6.4: */
            d_rrect_shadow(px, py, tw[i], m.tab_h, m.tab_h * 0.5f, m.tab_h * 0.24f,   /* under all of it, not moved down) */
                           sf_col_alpha(0x000000FFu, 0.14f * g_lit_top * alpha * en));
        glass(px, py, tw[i], m.tab_h, m.tab_h * 0.5f, TH_TAB_INACTIVE, alpha * en, 1.0f);   /* 1.5.0 */
        if (g_lit_top > 0.01f)                       /* ... and darker glass */
            d_rrect(px, py, tw[i], m.tab_h, m.tab_h * 0.5f, sf_col_alpha(0x0B1520FFu, 0.16f * g_lit_top * alpha * en));
    }
    /* gliding active highlight (position and width interpolate) */
    hl = sf_clampf(a->tab_hl.x, 0.0f, (float)(n - 1));
    {
        int i0 = (int)floorf(hl), i1 = i0 < n - 1 ? i0 + 1 : n - 1;
        float f = hl - (float)i0;
        hx = sf_lerp(xs[i0 + 1], xs[i1 + 1], f);
        hw = sf_lerp(tw[i0], tw[i1], f);
    }
    /* active tab: an outline in the UI color (the pill itself stays dark).
     * 1.6.4: from a pixel outside the pill's edge, so it covers the pill's
     * own soft edge and the glass's rim all round (they showed under it) */
    {
        float e = 1.0f / sf_maxf(d_screen()->px, 0.01f);
        d_rrect_stroke(hx - hw * 0.5f - d_xu(e), y - m.tab_h * 0.5f - e, hw + 2.0f * d_xu(e), m.tab_h + 2.0f * e, m.tab_h * 0.5f + e,
                       0.0040f * H() + e, sf_col_alpha(glow(accent_or(TH_TAB_ACTIVE, 1.0f)), alpha));
    }
    for (i = 0; i < n; i++) {
        int it = items[i];
        float k = 1.0f - sf_minf(1.0f, sf_absf(hl - (float)i));
        float en = app_bar_enabled(a, it) ? 1.0f : 0.35f;      /* PS1 / PS2 without games: greyed out */
        uint32_t tc = sf_col_mix(TH_TEXT_DIM, TH_TEXT, k);
        float so = 0.0022f * H(), sa = 0.34f * g_lit_top * alpha * en;   /* 1.6.3: the icons' shadow on a bright picture */
        uint32_t shc = sf_col_alpha(0x000000FFu, sa);
        if (g_lit_top > 0.01f) tc = sf_col_mix(tc, 0xFFFFFFFFu, 0.5f * g_lit_top);   /* and brighter icons */
        if (it < PLAT_COUNT && g_tab_img[it].present) {
            const TabImage *ti = &g_tab_img[it];
            float box_w = tw[i] - d_xu(m.tab_h * 0.55f);           /* clear of the rounded ends */
            float ih = img_h, iw = d_xu(ih * (float)ti->w / (float)ti->h);
            uint32_t tint = ti->tintable ? tc : sf_col_dim(0xFFFFFFFFu, 0.6f + 0.4f * k);
            if (iw > box_w) { ih *= box_w / iw; iw = box_w; }        /* wide logo: fit the width */
            if (sa > 0.005f) d_image(ti->tex, xs[i + 1] - iw * 0.5f + d_xu(so * 0.8f), y - ih * 0.5f + so, iw, ih, shc);
            d_image(ti->tex, xs[i + 1] - iw * 0.5f, y - ih * 0.5f, iw, ih, sf_col_alpha(tint, alpha * en));
        } else if (it == BAR_PKGI) {
            if (sa > 0.005f) tab_icon_bag(xs[i + 1] + d_xu(so * 0.8f), y + so, m.tab_h * 0.62f, shc);
            tab_icon_bag(xs[i + 1], y, m.tab_h * 0.62f, sf_col_alpha(tc, alpha * en));
        } else if (it == BAR_WEB) {
            if (sa > 0.005f) tab_icon_globe(xs[i + 1] + d_xu(so * 0.8f), y + so, m.tab_h * 0.66f, shc);
            tab_icon_globe(xs[i + 1], y, m.tab_h * 0.66f, sf_col_alpha(tc, alpha * en));
        } else if (it == BAR_FAV) {                  /* 1.5.0 */
            if (sa > 0.005f) d_badge(ICON_STAR, xs[i + 1] + d_xu(so * 0.8f), y + so, m.tab_h * 0.62f, shc);
            d_badge(ICON_STAR, xs[i + 1], y, m.tab_h * 0.62f, sf_col_alpha(tc, alpha * en));
        } else if (it == BAR_SEARCH) {
            float x0 = xs[i + 1] - tw[i] * 0.5f + d_xu(m.tab_h * 0.48f), ic = m.tab_h * 0.50f;
            d_badge(ICON_SEARCH, x0, y, ic, sf_col_alpha(tc, alpha * en));
            d_text_fit(&g_font_main, x0 + d_xu(ic * 0.72f), y, m.tab_em * 0.78f, sf_col_alpha(tc, alpha * en), a->search_q, ALIGN_LEFT,
                       tw[i] - d_xu(m.tab_h * 1.05f));
        } else {
            const char *lb = it < PLAT_COUNT ? k_plat_short[it] : "All Games";
            text_sh(&g_font_main, xs[i + 1], y, m.tab_em * (it == BAR_ALL ? 0.85f : 1.0f), sf_col_alpha(tc, alpha * en), lb, ALIGN_CENTER, g_lit_top);
        }
    }
    d_badge(ICON_L1, xs[0], y, m.tab_h * 0.62f, sf_col_alpha(0xFFFFFFFFu, alpha));
    d_badge(ICON_R1, xs[n + 1], y, m.tab_h * 0.62f, sf_col_alpha(0xFFFFFFFFu, alpha));
    (void)xs;
    {
        float xs4 = xs[n + 1];
        (void)xs4;
    }
    if (a->lib->tab[a->tab].demo) {
        const char *txt = "Demo library";
        float em = m.small_em * 0.92f;
        float cw = d_text_width(&g_font_main, em, txt) + d_xu(m.small_h * 0.9f);
        float cx = xs[n + 1] + shoulder_w * 0.5f + d_xu(m.small_gap) + cw * 0.5f;
        pill_text(cx, y, cw, m.small_h * 0.85f, sf_col_alpha(TH_DEMO_CHIP, alpha), txt, em, sf_col_alpha(TH_TEXT_FAINT, alpha));
    }
}

/* ------------------------------------------------------------------ */
/* Title pill + chips                                                  */

float ui_title_fit(const char *title, float maxw, float em, float *em_out, int *truncated)
{
    float w = d_text_width(&g_font_main, em, title);
    *truncated = 0;
    *em_out = em;
    if (w <= maxw) return w;
    em *= 0.86f;
    *em_out = em;
    w = d_text_width(&g_font_main, em, title);
    if (w <= maxw) return w;
    *truncated = 1;
    return maxw;
}

/* 0.8.0: the title and info line move with the cover flow (Flow Settings drawer) */
static float g_info_dx;
#define INFO_CX (W() * 0.5f + g_info_dx)

static int chip_texts(const App *a, int tab, int idx, char out[6][32])
{
    const GameList *gl = &a->lib->tab[tab];
    const Game *g;
    int n = 0;
    if (idx < 0 || idx >= gl->count) return 0;
    g = &gl->games[idx];
    snprintf(out[n++], 32, "%d of %d", idx + 1, gl->count);      /* position in this tab */
    if (tab >= TAB_ALL) sf_strlcpy(out[n++], k_plat_short[app_game_plat(tab, g)], 32);   /* 1.2: whose game it is (1.5.0: Favorites, Search) */
    if (!(g->flags & GAME_DEMO)) {                                 /* 1.2: what kind of copy it is */
        const char *p = lib_path(a->lib, g);
        sf_strlcpy(out[n++], (g->flags & GAME_PKG) ? "PKG" : (g->flags & GAME_DIR) ? "Folder" :
                             strstr(p, ".ntfs[") ? "ISO (NTFS)" : "ISO", 32);
    }
    /* 1.0: no release year for now (0.9.9's table had wrong and missing years) */
    if (g->flags & GAME_HIDDEN) sf_strlcpy(out[n++], "Hidden", 32);   /* 1.1: shown by Show Hidden Games */
    if (g->pmax > 0) {
        if (g->pmin == g->pmax || g->pmin == 0) snprintf(out[n++], 32, "%d player%s", g->pmax, g->pmax == 1 ? "" : "s");
        else snprintf(out[n++], 32, "%d-%d players", g->pmin, g->pmax);
    }
    if (g->size > 0) sf_format_size(g->size, out[n++], 32);
    return n;
}

static void draw_chips(const App *a, int tab, int idx, float alpha, const UiMetrics *m)
{
    char txt[6][32];
    float w[6], total = 0.0f, x;
    int n = chip_texts(a, tab, idx, txt), i;
    if (n == 0 || alpha <= 0.0f) return;
    for (i = 0; i < n; i++) {
        w[i] = d_text_width(&g_font_main, m->chip_em, txt[i]) + 2.0f * d_xu(m->chip_pad);
        total += w[i];
    }
    total += (float)(n - 1) * d_xu(m->chip_gap);
    x = INFO_CX - total * 0.5f;
    for (i = 0; i < n; i++) {
        d_rrect(x, m->chips_y - m->chip_h * 0.5f, w[i], m->chip_h, m->chip_h * 0.5f, sf_col_alpha(TH_CHIP, alpha));
        d_rrect_stroke(x, m->chips_y - m->chip_h * 0.5f, w[i], m->chip_h, m->chip_h * 0.5f, 0.0028f * H(),
                       sf_col_alpha(glow(accent_or(0xFFFFFF80u, 0.90f)), alpha));
        d_text(&g_font_main, x + w[i] * 0.5f, m->chips_y, m->chip_em, sf_col_alpha(TH_TEXT_DIM, alpha), txt[i], ALIGN_CENTER);
        x += w[i] + d_xu(m->chip_gap);
    }
}

static const char *info_title(const App *a, int tab, int idx)
{
    const GameList *gl = &a->lib->tab[tab];
    if (idx < 0 || idx >= gl->count) return "";
    return lib_title(a->lib, &gl->games[idx]);
}

static void draw_title_text(const char *t, float alpha, const UiMetrics *m, float maxw)
{
    float em;
    int trunc;
    if (!t[0] || alpha <= 0.0f) return;
    ui_title_fit(t, maxw, m->title_em, &em, &trunc);
    if (trunc) {
        if (g_lit_top > 0.01f) {                     /* 1.6.3: a shadow on a bright picture */
            float o = 0.0024f * H();
            d_text_fit(&g_font_main, INFO_CX + d_xu(o * 0.8f), m->title_y + o, em, sf_col_alpha(0x000000FFu, 0.32f * g_lit_top * alpha), t, ALIGN_CENTER, maxw);
        }
        d_text_fit(&g_font_main, INFO_CX, m->title_y, em, sf_col_alpha(TH_TEXT, alpha), t, ALIGN_CENTER, maxw);
    } else {
        text_sh(&g_font_main, INFO_CX, m->title_y, em, sf_col_alpha(TH_TEXT, alpha), t, ALIGN_CENTER, g_lit_top);
    }
}

void ui_update_targets(App *a)
{
    UiMetrics mm;
    const UiMetrics *m = &mm;
    const char *cur;
    float pad, maxw, em, target;
    int trunc;
    if (a->mode != MODE_FLOW) return;
    layout_ui(d_screen(), &mm);
    cur = info_title(a, a->info_tab, a->info_idx);
    pad = d_xu(m->title_pad);
    maxw = W() * m->title_max_w - 2.0f * pad;
    target = ui_title_fit(cur, maxw, m->title_em, &em, &trunc) + 2.0f * pad;
    if (!a->title_w_init) { spring_snap(&a->title_w, target); a->title_w_init = 1; }
    else spring_set(&a->title_w, target);
}

/* ---- title / info styles (preview of options) ---- */
static int g_info_style = 2;   /* 0 pills, 1 minimal, 2 minimal + accent line (the design), 3 card */
void ui_set_info_style(int s) { g_info_style = s; }

#define MIDDOT "  \xC2\xB7  "

/* "Racing · 1-2 players · 7.6 GB · 25 of 73" pieces (count last) */
static int info_pieces(const App *a, int tab, int idx, char out[6][32])
{
    char t[6][32];
    int n = chip_texts(a, tab, idx, t), i;
    if (n <= 0) return 0;
    for (i = 1; i < n; i++) sf_strlcpy(out[i - 1], t[i], 32);
    sf_strlcpy(out[n - 1], t[0], 32);
    return n;
}

/* one centered line; separators (and the count) in the UI color when accent_seps */
static float info_line(const App *a, int tab, int idx, float y, float em, float alpha, int accent_seps, int dry)
{
    char p[6][32];
    int n = info_pieces(a, tab, idx, p), i;
    float sw = d_text_width(&g_font_main, em, MIDDOT), w = 0.0f, x;
    uint32_t sep = accent_seps ? glow(accent_or(0xFFFFFFFFu, 1.0f) | 0xFFu) : TH_TEXT_FAINT;
    if (n == 0) return 0.0f;
    for (i = 0; i < n; i++) w += d_text_width(&g_font_main, em, p[i]) + (i ? sw : 0.0f);
    if (dry || alpha <= 0.0f) return w;
    x = INFO_CX - w * 0.5f;
    {
        float lit = sf_maxf(g_lit_top, g_lit_bot);  /* 1.6.3: the line under the cover, on a bright picture */
        if (lit > 0.01f) {
            float o = 0.0022f * H(), xx = x;
            for (i = 0; i < n; i++) {
                if (i) xx += sw;
                d_text(&g_font_main, xx + d_xu(o * 0.8f), y + o, em, sf_col_alpha(0x000000FFu, 0.32f * lit * alpha), p[i], ALIGN_LEFT);
                d_text(&g_font_main, xx, y + o * 0.4f, em, sf_col_alpha(0x000000FFu, 0.16f * lit * alpha), p[i], ALIGN_LEFT);
                xx += d_text_width(&g_font_main, em, p[i]);
            }
        }
    }
    for (i = 0; i < n; i++) {
        uint32_t c = (i == n - 1) ? TH_TEXT_FAINT : TH_TEXT_DIM;
        if (i) { d_text(&g_font_main, x, y, em, sf_col_alpha(sep, alpha), MIDDOT, ALIGN_LEFT); x += sw; }
        d_text(&g_font_main, x, y, em, sf_col_alpha(c, alpha), p[i], ALIGN_LEFT);
        x += d_text_width(&g_font_main, em, p[i]);
    }
    return w;
}

/* 1.4.1: no drop shadow any more (cleaner): the name as it is */
static void shadow_text(const Font *f, float x, float y, float em, uint32_t col, const char *t, float maxw, float alpha)
{
    if (g_lit_top > 0.01f) {                         /* 1.6.3: the game's name under the bar, on a bright picture */
        float o = 0.0026f * H();
        d_text_fit(f, x + d_xu(o * 0.8f), y + o, em, sf_col_alpha(0x000000FFu, 0.34f * g_lit_top * alpha), t, ALIGN_CENTER, maxw);
        d_text_fit(f, x, y + o * 0.4f, em, sf_col_alpha(0x000000FFu, 0.18f * g_lit_top * alpha), t, ALIGN_CENTER, maxw);
    }
    d_text_fit(f, x, y, em, sf_col_alpha(col, alpha), t, ALIGN_CENTER, maxw);
}

/* the A-Z rail takes the info line's place while it shows (0.7.1) */
static float g_info_fade = 1.0f;
static float rail_alpha(const App *a)
{
    float t = a->letter_t, al;
    if (t >= LETTER_TIME || !a->letter[0]) return 0.0f;
    al = t < 0.45f ? 1.0f : sf_maxf(0.0f, 1.0f - (t - 0.45f) / (LETTER_TIME - 0.45f));
    return al * sf_minf(1.0f, a->letter_in / 0.12f);   /* fades in once, not on every jump */
}

static void draw_info_styled(App *a, float alpha, const UiMetrics *m, float ty, float cy)
{
    float t = ease_in_out(a->info_t), maxw = W() * 0.80f;
    int k;
    for (k = 0; k < 2; k++) {
        int tab = k ? a->info_tab : a->prev_tab, idx = k ? a->info_idx : a->prev_idx;
        float al = alpha * (k ? t : 1.0f - t);
        const char *title = info_title(a, tab, idx);
        if (al <= 0.003f || !title[0]) continue;
        if (g_info_style == 1 || g_info_style == 2) {
            float em = m->title_em * 1.25f;
            shadow_text(&g_font_main, INFO_CX, ty, em, TH_TEXT, title, maxw, al);
            if (g_info_style == 2) {   /* tapered accent line under the title */
                float tw = sf_minf(d_text_width(&g_font_main, em, title), maxw) + d_xu(H() * 0.06f);
                float ly = ty + em * 0.75f, th = H() * 0.0030f;
                uint32_t col = glow(accent_or(0xFFFFFFFFu, 1.0f) | 0xFFu), clear = col & 0xFFFFFF00u;
                d_rect_hgrad(INFO_CX - tw * 0.5f, ly, tw * 0.5f, th, clear, sf_col_alpha(col, al));
                d_rect_hgrad(INFO_CX, ly, tw * 0.5f, th, sf_col_alpha(col, al), clear);
            }
            if (a->settings.show_info) info_line(a, tab, idx, cy, m->chip_em * 1.10f, al * g_info_fade, g_info_style == 2, 0);
        } else if (g_info_style == 3) {
            /* one frosted card under the case: title + info line */
            float tem = m->title_em * 1.05f, iem = m->chip_em * 1.05f;
            float iw = a->settings.show_info ? info_line(a, tab, idx, 0, iem, 0, 1, 1) : 0.0f;
            float tw = sf_minf(d_text_width(&g_font_main, tem, title), maxw);
            float cw = sf_maxf(tw, iw) + d_xu(H() * 0.09f), ch = a->settings.show_info ? H() * 0.105f : H() * 0.068f;
            float cx = INFO_CX - cw * 0.5f, ctop = cy - ch * 0.5f;
            if (k == 1 || t < 1.0f) {
                d_rrect(cx, ctop, cw, ch, H() * 0.022f, sf_col_alpha(TH_CHIP, al * 0.92f));
                d_rrect_stroke(cx, ctop, cw, ch, H() * 0.022f, 0.0028f * H(), sf_col_alpha(glow(accent_or(0xFFFFFF80u, 0.90f)), al));
            }
            if (a->settings.show_info) {
                d_text_fit(&g_font_main, INFO_CX, ctop + ch * 0.36f, tem, sf_col_alpha(TH_TEXT, al), title, ALIGN_CENTER, maxw);
                info_line(a, tab, idx, ctop + ch * 0.72f, iem, al, 1, 0);
            } else {
                d_text_fit(&g_font_main, INFO_CX, cy, tem, sf_col_alpha(TH_TEXT, al), title, ALIGN_CENTER, maxw);
            }
        }
    }
}

static void draw_info(App *a, float alpha, const UiMetrics *m0)
{
    UiMetrics mm = *m0;
    const UiMetrics *m = &mm;
    /* centered between tabs/case and case/bar for the current tab's case
     * size (PS1 cases are shorter); glides during a tab switch */
    {
        float ty, cy;
        layout_info_y(d_screen(), m0, ref_plat(a->tab), &ty, &cy);
        if (a->tab_anim < 1.0f && a->tab_prev != a->tab) {
            float ty0, cy0, e = ease_in_out(a->tab_anim);
            layout_info_y(d_screen(), m0, ref_plat(a->tab_prev), &ty0, &cy0);
            ty = sf_lerp(ty0, ty, e);
            cy = sf_lerp(cy0, cy, e);
        }
        mm.title_y = ty;
        mm.chips_y = cy;
    }
    g_info_fade = 1.0f - ease_in_out(rail_alpha(a));
    if (g_info_style != 0) { ui_update_targets(a); draw_info_styled(a, alpha, m, mm.title_y, mm.chips_y); return; }
    {
    const char *cur = info_title(a, a->info_tab, a->info_idx);
    float pad = d_xu(m->title_pad);
    float maxw = W() * m->title_max_w - 2.0f * pad;
    float pw, t = ease_in_out(a->info_t);
    ui_update_targets(a);
    pw = sf_clampf(a->title_w.x, d_xu(m->title_h), W() * m->title_max_w);
    if (cur[0]) {
        d_rrect(INFO_CX - pw * 0.5f, m->title_y - m->title_h * 0.5f, pw, m->title_h, m->title_h * 0.5f, sf_col_alpha(TH_CHIP, alpha));
        d_rrect_stroke(INFO_CX - pw * 0.5f, m->title_y - m->title_h * 0.5f, pw, m->title_h, m->title_h * 0.5f,
                       0.0028f * H(), sf_col_alpha(glow(accent_or(0xFFFFFF80u, 0.90f)), alpha));
    }
    /* clip text to the (animating) pill so a wide old title never spills out */
    maxw = sf_minf(maxw, pw - 2.0f * pad * 0.6f);
    if (t < 1.0f) {
        draw_title_text(info_title(a, a->prev_tab, a->prev_idx), alpha * (1.0f - t), m, maxw);
        if (a->settings.show_info) draw_chips(a, a->prev_tab, a->prev_idx, alpha * (1.0f - t) * g_info_fade, m);
    }
    draw_title_text(cur, alpha * t, m, maxw);
    if (a->settings.show_info) draw_chips(a, a->info_tab, a->info_idx, alpha * t * g_info_fade, m);
    }
}

/* ------------------------------------------------------------------ */
/* Bottom bar                                                          */

static void group_add_badge(BarGroup *g, int icon, float size)
{
    BarItem *it = &g->item[g->nitems++];
    icon = phys_icon(icon);
    it->icon = icon;
    it->w = d_xu(size * icons_aspect(icon));
}

void ui_bar_layout(int panel_mode, BarLayout *L)
{
    const Screen *s = d_screen();
    UiMetrics m;
    g_ctl_bar = panel_mode == 0;
    int i, j;
    layout_ui(s, &m);
    memset(L, 0, sizeof(*L));
    L->em = m.bar_em;
    L->icon = m.icon_size;
    L->icon_gap = m.icon_gap;
    L->item_gap = m.icon_gap * 0.45f;
    L->bar_x = s->W * m.bar_margin_x;
    L->bar_w = s->W * (1.0f - 2.0f * m.bar_margin_x);
    L->bar_h = m.bar_h;
    L->bar_y = m.bar_y - m.bar_h * 0.5f;
    if (!panel_mode) {
        /* 1.4.0: □ Game Settings, △ Flow Settings (START still opens it too) */
        group_add_badge(&L->g[0], ICON_CROSS, L->icon);    L->g[0].label = "Launch";
        group_add_badge(&L->g[1], ICON_SQUARE, L->icon);   L->g[1].label = "Game Settings";
        group_add_badge(&L->g[2], ICON_TRIANGLE, L->icon); L->g[2].label = "Flow Settings";
        group_add_badge(&L->g[3], ICON_START, L->icon);    L->g[3].label = "Search";   /* 1.5.0 */
        group_add_badge(&L->g[4], ICON_L2, L->icon);
        group_add_badge(&L->g[4], ICON_R2, L->icon);
        L->g[4].label = "A\xE2\x80\x93Z";
        group_add_badge(&L->g[5], ICON_SELECT, L->icon);   L->g[5].label = "Next Song";
        group_add_badge(&L->g[6], ICON_CIRCLE, L->icon);   L->g[6].label = "Exit (Hold)";
        L->n = 7;
    } else if (panel_mode == 1) {        /* 0.8.2: a value row: <- / -> change it */
        group_add_badge(&L->g[0], ICON_DPAD_LR, L->icon);  L->g[0].label = "Change";
        group_add_badge(&L->g[1], ICON_CIRCLE, L->icon);   L->g[1].label = "Back";
        L->n = 2;
    } else if (panel_mode == 5) {        /* the About card */
        group_add_badge(&L->g[0], ICON_CIRCLE, L->icon);   L->g[0].label = "Back";
        L->n = 1;
    } else if (panel_mode >= 6 && panel_mode <= 10) {   /* 1.4.0: Controls, File Manager, the drawer's buttons */
        static const int ic[5][3] = { { ICON_DPAD_LR, ICON_CIRCLE, -1 }, { ICON_CROSS, ICON_L1, ICON_CIRCLE },
                                      { ICON_CROSS, ICON_CIRCLE, -1 }, { ICON_DPAD_LR, ICON_CROSS, ICON_CIRCLE },
                                      { ICON_CROSS, ICON_CIRCLE, -1 } };
        static const char *const lb[5][3] = { { "Change", "Back", NULL }, { "Open", "Page", "Back" },
                                              { "Install", "Cancel", NULL }, { "Choose", "Select", "Back" },
                                              { "Reset to Default", "Back", NULL } };
        int md = panel_mode - 6;
        for (i = 0; i < 3 && ic[md][i] >= 0; i++) {
            group_add_badge(&L->g[i], ic[md][i], L->icon);
            if (ic[md][i] == ICON_L1) group_add_badge(&L->g[i], ICON_R1, L->icon);
            L->g[i].label = lb[md][i];
        }
        L->n = i;
    } else if (panel_mode == 3) {
        group_add_badge(&L->g[0], ICON_CROSS, L->icon);    L->g[0].label = "Launch";
        group_add_badge(&L->g[1], ICON_TRIANGLE, L->icon); L->g[1].label = "Game Settings";
        group_add_badge(&L->g[2], ICON_CIRCLE, L->icon);   L->g[2].label = "Back";
        L->n = 3;
    } else {
        group_add_badge(&L->g[0], ICON_CROSS, L->icon);
        L->g[0].label = panel_mode == 4 ? "Select" : panel_mode >= 2 ? "Launch" : "Change";
        group_add_badge(&L->g[1], ICON_CIRCLE, L->icon);   L->g[1].label = "Back";
        L->n = 2;
    }
    {
        float widths[BAR_MAX_GROUPS], xs[BAR_MAX_GROUPS];
        for (i = 0; i < L->n; i++) {
            BarGroup *g = &L->g[i];
            float w = 0.0f;
            for (j = 0; j < g->nitems; j++) w += g->item[j].w + (j ? d_xu(L->item_gap) : 0.0f);
            g->label_w = d_text_width(&g_font_main, L->em, g->label);
            w += d_xu(L->icon_gap) + g->label_w;
            g->w = w;
            widths[i] = w;
        }
        L->gap = layout_space_evenly(L->bar_x, L->bar_w, widths, L->n, xs);
        for (i = 0; i < L->n; i++) L->g[i].x = xs[i];
    }
}

static void draw_bar_groups(const App *a, const BarLayout *L, float alpha, int show_ring)
{
    int i, j;
    float cy = L->bar_y + L->bar_h * 0.5f;
    for (i = 0; i < L->n; i++) {
        const BarGroup *g = &L->g[i];
        float x = g->x;
        for (j = 0; j < g->nitems; j++) {
            const BarItem *it = &g->item[j];
            if (j) x += d_xu(L->item_gap);
            {
                float bx = x + it->w * 0.5f;
                float ring = show_ring && it->icon == ICON_CIRCLE ? a->hold.shown : 0.0f;
                d_badge(it->icon, bx, cy, L->icon, sf_col_alpha(0xFFFFFFFFu, alpha));
                if (ring > 0.0f) {
                    /* 0.8.5: no white glow on the button; the ring glows like the controls bar's outline */
                    float rr = L->icon * 0.5f + 0.0075f * H();
                    d_arc(bx, cy, rr, 0.0110f * H(), 0.0f, 2.0f * PI_F * ring, sf_col_alpha(glow(accent_or(TH_EXIT_RING, 1.0f)), 0.22f * alpha));
                    d_arc(bx, cy, rr, 0.0042f * H(), 0.0f, 2.0f * PI_F * ring, sf_col_alpha(glow(accent_or(TH_EXIT_RING, 1.0f)), alpha));
                }
            }
            x += it->w;
        }
        x += d_xu(L->icon_gap);
        text_sh(&g_font_main, x, cy, L->em, sf_col_alpha(g_lit_bot > 0.01f ? sf_col_mix(TH_TEXT_DIM, 0xFFFFFFFFu, 0.6f * g_lit_bot) : TH_TEXT_DIM, alpha),
                g->label, ALIGN_LEFT, g_lit_bot);
    }
}

/* 1.3.0: a controls bar from (icon, label) pairs (the PKGi and Web tabs) */
static void bar_from(BarLayout *L, const int *icons, const char *const *labels, int n)
{
    int i, j;
    BarLayout base;
    ui_bar_layout(5, &base);
    *L = base;
    L->n = 0;
    for (i = 0; i < n && i < BAR_MAX_GROUPS; i++) {
        memset(&L->g[i], 0, sizeof(L->g[i]));
        group_add_badge(&L->g[i], icons[i], L->icon);
        if (icons[i] == ICON_L1) group_add_badge(&L->g[i], ICON_R1, L->icon);
        if (icons[i] == ICON_L2) group_add_badge(&L->g[i], ICON_R2, L->icon);
        L->g[i].label = labels[i];
        L->n++;
    }
    {
        float widths[BAR_MAX_GROUPS], xs[BAR_MAX_GROUPS];
        for (i = 0; i < L->n; i++) {
            BarGroup *g = &L->g[i];
            float w = 0.0f;
            for (j = 0; j < g->nitems; j++) w += g->item[j].w + (j ? d_xu(L->item_gap) : 0.0f);
            g->label_w = d_text_width(&g_font_main, L->em, g->label);
            w += d_xu(L->icon_gap) + g->label_w;
            g->w = w;
            widths[i] = w;
        }
        L->gap = layout_space_evenly(L->bar_x, L->bar_w, widths, L->n, xs);
        for (i = 0; i < L->n; i++) L->g[i].x = xs[i];
    }
}

static void sect_bar(const App *a, int sect, BarLayout *L)
{
    int icons[8];
    const char *labels[8];
    int n = 0;
    if (sect == SECT_WEB) n = web_bar(icons, labels, 8);
    else {
        icons[n] = ICON_CROSS; labels[n++] = !a->pkgi_installed ? "PKGi isn't installed" : a->pkgi_n > 1 ? "Choose PKGi" : "Open PKGi";
        icons[n] = ICON_L1; labels[n++] = "Tabs";
        icons[n] = ICON_SELECT; labels[n++] = "Next Song";
        icons[n] = ICON_TRIANGLE; labels[n++] = "Flow Settings";
        icons[n] = ICON_CIRCLE; labels[n++] = "Exit (Hold)";
    }
    bar_from(L, icons, labels, n);
}

/* 1.6.7: the selected row's tooltip: fades in TOOLTIP_DELAY seconds after
 * the last button press, out at the next one */
static const char *tooltip_text(const App *a)
{
    if (a->panel == PANEL_NONE || a->about || a->row < 0 || a->row >= a->nrows) return NULL;
    if (a->panel == PANEL_FLOW && a->hdr_sel != HDR_NONE) return NULL;
    return menu_help(a->rows[a->row]);
}

static float tooltip_alpha(const App *a)
{
    if (!tooltip_text(a)) return 0.0f;
    return clamp01((a->help_idle - TOOLTIP_DELAY) / 0.35f);
}

/* where the bar's buttons were: a glass strip with the text, one line or two */
static void draw_tooltip(const App *a, const BarLayout *L, float alpha)
{
    const char *t = tooltip_text(a);
    char l1[200], l2[200];
    float em = L->em * 0.95f, pad = d_xu(L->bar_h * 0.55f), maxw = L->bar_w - 2.0f * pad, w1, w2 = 0.0f, bw, bh, by, cx;
    size_t n, cut = 0, i;
    uint32_t acc = accent_or(0xFFFFFFFFu, 1.0f) | 0xFFu;
    if (!t || alpha <= 0.003f) return;
    n = strlen(t);
    sf_strlcpy(l1, t, sizeof(l1));
    l2[0] = '\0';
    if (d_text_width(&g_font_main, em, t) > maxw) {          /* two lines: break at the space nearest the middle that fits */
        for (i = 1; i < n && i < sizeof(l1) - 1; i++) {
            if (t[i] != ' ') continue;
            memcpy(l1, t, i); l1[i] = '\0';
            if (d_text_width(&g_font_main, em, l1) > maxw) break;
            cut = i;
            if (i >= n / 2) break;
        }
        if (cut > 0) {
            memcpy(l1, t, cut); l1[cut] = '\0';
            sf_strlcpy(l2, t + cut + 1, sizeof(l2));
        } else sf_strlcpy(l1, t, sizeof(l1));
    }
    w1 = sf_minf(d_text_width(&g_font_main, em, l1), maxw);
    if (l2[0]) w2 = sf_minf(d_text_width(&g_font_main, em, l2), maxw);
    bw = sf_maxf(w1, w2) + 2.0f * pad + d_xu(em * 1.4f);
    bh = l2[0] ? L->bar_h * 1.15f : L->bar_h * 0.80f;
    cx = L->bar_x + L->bar_w * 0.5f;
    by = L->bar_y + L->bar_h * 0.5f - bh * 0.5f;
    d_rrect_shadow(cx - bw * 0.5f, by, bw, bh, bh * 0.32f, bh * 0.35f, sf_col_alpha(0x000000FFu, 0.35f * alpha));
    glass(cx - bw * 0.5f, by, bw, bh, bh * 0.32f, 0x161A24D8u, alpha, 0.9f);
    d_rrect_stroke(cx - bw * 0.5f, by, bw, bh, bh * 0.32f, 0.0022f * H(), sf_col_alpha(acc, 0.55f * alpha));
    {   /* an "i" in the UI colour, then the text */
        float ix = cx - bw * 0.5f + pad + d_xu(em * 0.35f), iy = by + bh * 0.5f, tx = ix + d_xu(em * 0.85f);
        d_disc(ix, iy, em * 0.42f, sf_col_alpha(acc, 0.9f * alpha));
        d_text(&g_font_main, ix, iy, em * 0.62f, sf_col_alpha(0x10131AFFu, alpha), "i", ALIGN_CENTER);
        if (l2[0]) {
            d_text_fit(&g_font_main, tx, iy - em * 0.62f, em, sf_col_alpha(TH_TEXT, alpha), l1, ALIGN_LEFT, maxw);
            d_text_fit(&g_font_main, tx, iy + em * 0.62f, em, sf_col_alpha(TH_TEXT, alpha), l2, ALIGN_LEFT, maxw);
        } else {
            d_text_fit(&g_font_main, tx, iy, em, sf_col_alpha(TH_TEXT, alpha), l1, ALIGN_LEFT, maxw);
        }
    }
}

static void draw_bar(const App *a, float alpha)
{
    if (g_lit_bot > 0.01f) {                         /* 1.6.3: on a bright picture, a soft shade behind the bar */
        float h = H() * 0.13f;
        d_rect_grad(0.0f, H() - h, W(), h, 0x00000000u, sf_col_alpha(0x000000FFu, 0.20f * g_lit_bot * alpha));
    }
    BarLayout main_l, panel_l, sel_l, disp_l, about_l, sect_l, sect_prev_l;
    float pe = ease_out_cubic(a->panel_anim), de = ease_in_out(a->display_t), ab = ease_in_out(a->about_t);
    static float g_bar_sel = 0.0f;      /* 0: "Change" (a value row), 1: "Select" (a group or an action) */
    static double g_bar_time;
    int want_sel = a->panel != PANEL_NONE && a->row >= 0 && a->row < a->nrows && menu_is_action(a->rows[a->row]);
    float dt = (float)(a->time - g_bar_time);
    int jump = dt < 0.0f || dt > 0.2f;         /* not drawn for a while: no animation to catch up on */
    g_bar_time = a->time;
    if (a->panel_anim < 0.05f || jump) g_bar_sel = (float)want_sel;
    else anim_approach(&g_bar_sel, (float)want_sel, 1.0f / 0.15f, dt);
    ui_bar_layout(0, &main_l);
    ui_bar_layout(1, &panel_l);
    ui_bar_layout(a->panel == PANEL_DISC || a->panel == PANEL_PKGI ? 2 : 4, &sel_l);
    ui_bar_layout(3, &disp_l);
    if (a->card == CARD_CONTROLS) ui_bar_layout(a->ctl_row >= CTL_COUNT ? 10 : 6, &about_l);       /* 1.4.0 */
    else if (a->card == CARD_FILES) ui_bar_layout(a->fm_confirm ? 8 : 7, &about_l);
    else ui_bar_layout(5, &about_l);
    /* 1.4.0: no outline round the bar any more; 1.4.1: no grey band either:
     * the buttons and their names stand on their own */
    {
        /* display mode: the main controls fade out, then Launch and Back fade in.
         * 1.3.0: the PKGi and Web tabs' own controls crossfade with the tab */
        float mo = 1.0f - sf_clampf(de * 2.0f, 0.0f, 1.0f), di = sf_clampf(de * 2.0f - 1.0f, 0.0f, 1.0f);
        float se = ease_in_out(a->sect_anim);
        float wg = a->sect == SECT_GAMES ? se : 0.0f;                         /* the games' bar: in */
        if (a->sect_prev == SECT_GAMES && a->sect != SECT_GAMES) wg = 1.0f - se; /* ... out */
        if (a->sect == SECT_GAMES && a->sect_prev == SECT_GAMES) wg = 1.0f;
        if (pe < 1.0f && mo > 0.0f && wg > 0.0f) draw_bar_groups(a, &main_l, alpha * (1.0f - pe) * mo * wg, 1);
        if (pe < 1.0f && di > 0.0f) draw_bar_groups(a, &disp_l, alpha * (1.0f - pe) * di, 0);
        if (pe < 1.0f && a->sect != SECT_GAMES) {
            sect_bar(a, a->sect, &sect_l);
            draw_bar_groups(a, &sect_l, alpha * (1.0f - pe) * se, 1);
        }
        if (pe < 1.0f && se < 1.0f && a->sect_prev != SECT_GAMES && a->sect_prev != a->sect) {
            sect_bar(a, a->sect_prev, &sect_prev_l);
            draw_bar_groups(a, &sect_prev_l, alpha * (1.0f - pe) * (1.0f - se), 1);
        }
    }
    if (pe > 0.0f) {
        /* the panel's controls follow the selected row (crossfade); the About card has only Back.
         * 1.6.7: after TOOLTIP_DELAY on a row, its tooltip takes the bar's place */
        float tip = tooltip_alpha(a);
        float pa = alpha * pe * (1.0f - ab) * (1.0f - tip);
        if (tip > 0.0f) draw_tooltip(a, &panel_l, alpha * pe * (1.0f - ab) * tip);
        if (a->panel == PANEL_FLOW && a->hdr_sel != HDR_NONE) {     /* 1.4.0: on the Home / Power buttons */
            BarLayout hdr_l;
            ui_bar_layout(9, &hdr_l);
            if (pa > 0.0f) draw_bar_groups(a, &hdr_l, pa, 0);
        } else {
            if (g_bar_sel < 1.0f && pa > 0.0f) draw_bar_groups(a, &panel_l, pa * (1.0f - g_bar_sel), 0);
            if (g_bar_sel > 0.0f && pa > 0.0f) draw_bar_groups(a, &sel_l, pa * g_bar_sel, 0);
        }
        if (ab > 0.0f) draw_bar_groups(a, &about_l, alpha * pe * ab, 0);
    }
}

/* ------------------------------------------------------------------ */
/* Panels                                                              */

/* 1.4.2: Game Settings beside the big case: a soft drop shadow under each
 * word, light from above (a ring of faint dark copies a little below it) */
static float g_row_shadow;
static void shadow_under(const Font *f, float x, float y, float em, const char *t, int align, float maxw, float al)
{
    static const float k_o[7][2] = { { 0.0f, 0.075f }, { 0.045f, 0.06f }, { -0.045f, 0.06f }, { 0.03f, 0.11f },
                                     { -0.03f, 0.11f }, { 0.0f, 0.13f }, { 0.0f, 0.035f } };
    int i;
    if (g_row_shadow <= 0.0f || al <= 0.003f || !t[0]) return;
    for (i = 0; i < 7; i++)
        d_text_fit(f, x + d_xu(k_o[i][0] * em), y + k_o[i][1] * em, em, sf_col_alpha(0x000000FFu, 0.13f * al * g_row_shadow), t, align, maxw);
}

/* arrows: 1 the left one, 2 the right one (1.6.7: each only where the value
 * can still go; its room is kept, so the value doesn't move) */
static void draw_value(float xr, float cy, float em, const char *val, int selected, int arrows, float alpha)
{
    uint32_t c = sf_col_alpha(selected ? TH_TEXT : TH_TEXT_DIM, alpha);
    if (arrows && selected) {
        float aw = d_text_width(&g_font_main, em, "\xE2\x80\xBA");
        float vw;
        if (arrows & 2) {
            shadow_under(&g_font_main, xr, cy, em, "\xE2\x80\xBA", ALIGN_RIGHT, 1.0e6f, alpha);
            d_text(&g_font_main, xr, cy, em, c, "\xE2\x80\xBA", ALIGN_RIGHT);
        }
        xr -= aw + d_xu(em * 0.45f);
        shadow_under(&g_font_main, xr, cy, em, val, ALIGN_RIGHT, 1.0e6f, alpha);
        vw = d_text(&g_font_main, xr, cy, em, c, val, ALIGN_RIGHT);
        xr -= vw + d_xu(em * 0.45f);
        if (arrows & 1) {
            shadow_under(&g_font_main, xr, cy, em, "\xE2\x80\xB9", ALIGN_RIGHT, 1.0e6f, alpha);
            d_text(&g_font_main, xr, cy, em, c, "\xE2\x80\xB9", ALIGN_RIGHT);
        }
    } else {
        shadow_under(&g_font_main, xr, cy, em, val, ALIGN_RIGHT, 1.0e6f, alpha);   /* 1.4.2 (Game Settings only) */
        d_text(&g_font_main, xr, cy, em, c, val, ALIGN_RIGHT);
    }
}

/* 1.6.7: which of draw_value's arrows the selected row gets */
static int row_arrows(const App *a, RowKind k)
{
    return (app_row_can_change(a, k, -1) ? 1 : 0) | (app_row_can_change(a, k, +1) ? 2 : 0);
}

/* room one of draw_value's ‹ › takes */

/* 0.8.5: a frosted card: under it, a blurred copy of the background (Stage,
 * a picture) or, for the soft drawn backgrounds, their colour, so what's
 * behind it isn't readable; then the dark tint and the tabs' see-through white */
static uint32_t g_frost_rgb = 0xFFFFFFFFu;    /* 0.9.6: the live copy is darkened as it's drawn */
static void frost_part(int tex, float x, float y, float w, float h, float al)
{
    float u0 = x / W(), u1 = (x + w) / W(), v0 = y / H(), v1 = (y + h) / H();
    if (w <= 0.0f || h <= 0.0f) return;
    d_image_rot(tex, x + w * 0.5f, y + h * 0.5f, w * PA(), h, 0.0f, u0, u1, v0, v1, sf_col_alpha(g_frost_rgb, al));
}

/* 0.9.6: real frosted glass. Just before a card is drawn, what is on the
 * screen behind it (background, covers, tabs, the drawer under the About
 * card...) is copied small and blurred by the renderer (r_snapshot); the card
 * shows that copy, darkened, under the tabs' see-through white: the same look
 * on every background, and it moves with what's behind it. -1: no copy this
 * frame (the backend can't), the 0.9.5 glass is drawn instead. */
static int g_live_tex = -1;
static void frost_snapshot(int slot) { g_live_tex = r_snapshot(slot); }

/* 0.9.6: only when the live copy (r_snapshot) can't be made.
 * 0.9.5: a background's frosted glass: a picture's own blurred copy, the
 * Stage's for every other background (they were a flat dark card, the
 * drawn backgrounds having no copy to blur: all cards look like Stage's now) */
static int frost_tex_for(int bg)
{
    if (bg == BG_CUSTOM && g_bg_blur >= 0 && g_bg_tex >= 0) return g_bg_blur;
    if (bg == BG_STAGE && g_stage_blur >= 0 && g_stage_baked) return g_stage_blur;   /* 0.9.7: Stage's own again */
    return -1;
}

/* 0.9.7: the drawn backgrounds' own card colour (theirs before 0.9.5: the
 * dark night blue with a touch of the UI colour, under the tabs' white),
 * laid over the live glass so the card keeps that light but stays see-through.
 * Stage and a picture show the glass as it is. */
#define FROST_OWN_K 0.74f
static float frost_own(int bg) { return (bg == BG_STAGE || bg == BG_CUSTOM) ? 0.0f : 1.0f; }
static uint32_t frost_own_col(void)
{
    float ai = (float)(TH_TAB_INACTIVE & 255u) / 255.0f;
    uint32_t c1 = sf_col_mix(TH_BG_BOTTOM | 0xFFu, ui_tint(), 0.10f);
    return sf_col_mix(c1, 0xFFFFFFFFu, ai) | 0xFFu;
}

static void frost_shape(int tex, float x, float y, float w, float h, float r, float al);

static void frost_rect(const App *a, float x, float y, float w, float h, float r, float al)
{
    int tex = frost_tex_for(a->settings.background);
    if (g_live_tex >= 0) {
        float ai = (float)(TH_TAB_INACTIVE & 255u) / 255.0f;
        float own = frost_own(a->settings.background);
        if (g_bgfade_from >= 0 && g_bgfade_f < 1.0f)      /* switching: the light changes with the background */
            own = sf_lerp(frost_own(g_bgfade_from), own, g_bgfade_f);
        g_frost_rgb = 0xB3B3B3FFu;                 /* 70%: the old glass's dark tint */
        frost_shape(g_live_tex, x, y, w, h, r, al);
        g_frost_rgb = 0xFFFFFFFFu;
        if (own > 0.0f) {
            /* the card's own colour, the white already in it */
            d_rrect(x, y, w, h, r, sf_col_alpha(frost_own_col(), FROST_OWN_K * own * al));
            if (own < 1.0f) d_rrect(x, y, w, h, r, sf_col_alpha(0xFFFFFFFFu, ai * (1.0f - own) * al));
        } else {
            d_rrect(x, y, w, h, r, sf_col_alpha(0xFFFFFFFFu, ai * al));
        }
        return;
    }
    if (tex >= 0) {
        /* switching to or from a picture: its frost fades with the background */
        int from = g_bgfade_from >= 0 && g_bgfade_f < 1.0f ? frost_tex_for(g_bgfade_from) : -1;
        float xf = stage_xf();
        if (from >= 0 && from != tex) frost_shape(from == g_stage_blur && xf < 1.0f && g_stage_blur_prev >= 0 ? g_stage_blur_prev : from, x, y, w, h, r, al);
        if (tex == g_stage_blur && xf < 1.0f && g_stage_blur_prev >= 0) {
            /* a new UI colour: the old glass, the new one fading in with the scene */
            if (!(from >= 0 && from != tex)) frost_shape(g_stage_blur_prev, x, y, w, h, r, al);
            frost_shape(tex, x, y, w, h, r, al * xf * (from >= 0 && from != tex ? g_bgfade_f : 1.0f));
        } else {
            frost_shape(tex, x, y, w, h, r, from >= 0 && from != tex ? al * g_bgfade_f : al);
        }
        return;
    }
    frost_shape(-1, x, y, w, h, r, al);
}

static void frost_shape(int tex, float x, float y, float w, float h, float r, float al)
{
    if (tex >= 0) {
        /* 0.8.7: the copy (tint already in it) cut to the card's rounded
         * shape in thin strips, corners included (0.8.5 left the corner
         * squares unfrosted: the "glitched" edges). The outline covers the
         * strips' steps. */
        enum { N = 16 };
        int k;
        if (r > h * 0.5f) r = h * 0.5f;
        for (k = 0; k < N; k++) {
            float y0 = r * (float)k / N, y1 = r * (float)(k + 1) / N, dy = r - (y0 + y1) * 0.5f;
            float in = d_xu(r - sqrtf(sf_maxf(r * r - dy * dy, 0.0f)));
            frost_part(tex, x + in, y + y0, w - 2.0f * in, y1 - y0, al);
            frost_part(tex, x + in, y + h - y1, w - 2.0f * in, y1 - y0, al);
        }
        frost_part(tex, x, y + r, w, h - 2.0f * r, al);
    } else {
        /* the dark card and the see-through white as one colour. 0.9.1: fully
         * opaque (it was 91%), so the dim isn't drawn under it here either */
        float ai = (float)(TH_TAB_INACTIVE & 255u) / 255.0f;
        uint32_t c1 = sf_col_mix(TH_BG_BOTTOM | 0xFFu, bg_tint(), 0.10f);
        d_rrect(x, y, w, h, r, sf_col_alpha(sf_col_mix(c1, 0xFFFFFFFFu, ai), al));
    }
}

/* the card covers its own area completely (Stage or a picture, fully shown) */
static int frost_opaque(const App *a, float al)
{
    (void)a;
    return al >= 0.999f;      /* 0.9.1: the solid card too */
}

/* 0.8.7: a full-screen dim, but not under an opaque card (it would be
 * drawn over at once): up to 0.7 of a screen less for the RSX to fill */
static void dim_around(float x, float y, float w, float h, float r, int cut, uint32_t col)
{
    float rx = d_xu(r);
    if ((col & 255u) == 0) return;
    if (!cut) { d_rect(0, 0, W(), H(), col); return; }
    d_rect(0, 0, W(), y, col);
    d_rect(0, y + h, W(), H() - (y + h), col);
    d_rect(0, y, x, h, col);
    d_rect(x + w, y, W() - (x + w), h, col);
    d_rect(x, y, rx, r, col);                    /* the corners outside the rounding */
    d_rect(x + w - rx, y, rx, r, col);
    d_rect(x, y + h - r, rx, r, col);
    d_rect(x + w - rx, y + h - r, rx, r, col);
}

/* ---- Settings panels (0.8.0) ----------------------------------------
 * Flow Settings is a drawer on the right (the cover flow slides left and
 * dims); Game Settings and Choose Disc sit in a column beside the big case
 * (the display-mode case, moved to the left). Values are shown as what
 * they are: switches, Default / On / Off choices, colour dots, background
 * thumbnails, sliders. Rows cascade in when a page appears. */
typedef struct {
    float x, w;            /* the rows' left edge and width (x units) */
    float card_x, card_y, card_w, card_h;   /* the drawer card */
    float title_y, line_y, list_y, bottom;
    float rh, rg, em, alpha, slide;   /* slide: x offset of the whole panel while it opens */
    int vis, drawer;
} PanelGeo;

#define PANEL_BG_ROW_K 2.55f     /* the Background row is this much taller (1.4.0: the carousel) */

static void panel_geo(const App *a, PanelGeo *g)
{
    /* 0.8.4: the drawer slides away while the About card shows */
    float e = ease_out_cubic(a->panel_anim * (1.0f - ease_in_out(a->about_t)));
    memset(g, 0, sizeof(*g));
    g->vis = app_panel_visible_rows(a);
    g->alpha = clamp01(a->panel_anim * (1.0f - ease_in_out(a->about_t)) * 1.6f);
    if (a->panel == PANEL_FLOW || a->panel == PANEL_PKGI) {   /* 1.6.5: Choose PKGi too (no case beside it) */
        /* 0.8.1: a whole card that slides in, its glowing outline all round */
        float dw = sf_minf(d_xu(0.645f * H()), W() * 0.56f), pad = d_xu(0.040f * H());   /* 0.36 W at 16:9, wider share at 4:3 */
        float mx = d_xu(0.032f * H());
        float x0 = W() - mx - dw + (1.0f - e) * (dw + 2.0f * mx);
        g->drawer = 1;
        g->card_x = x0; g->card_w = dw; g->card_y = 0.032f * H(); g->card_h = 0.866f * H() - g->card_y;
        g->x = x0 + pad; g->w = dw - 2.0f * pad;
        g->title_y = g->card_y + 0.070f * H();
        g->line_y = g->title_y + 0.040f * H();
        g->list_y = g->line_y + 0.034f * H();
        g->bottom = g->card_y + g->card_h - 0.02f * H();
        g->rh = 0.072f * H(); g->rg = 0.014f * H(); g->em = 0.0275f * H();
    } else {
        /* 0.8.7: centred in the space right of the big case (it sat close to the screen's edge) */
        float cw = d_xu(DISPLAY_H * H() * layout_case_aspect(sel_plat(a, a->tab)) * layout_case_scale(sel_plat(a, a->tab)));
        float left = W() * 0.265f + cw * 0.5f, space = W() - left;
        g->w = sf_minf(W() * 0.435f, space * 0.84f);
        g->x = left + (space - g->w) * 0.5f;
        g->slide = (1.0f - e) * W() * 0.06f;
        g->x += g->slide;
        /* 1.4.1: seven rows fit (Category): a little higher and closer; 1.5.0: eight */
        g->title_y = 0.200f * H(); g->line_y = 0.240f * H();
        g->list_y = 0.272f * H();
        g->bottom = 0.885f * H();
        g->rh = 0.062f * H(); g->rg = 0.0115f * H(); g->em = 0.0255f * H();
    }
}

static float panel_row_h(const App *a, const PanelGeo *g, int i)
{
    return (i >= 0 && i < a->nrows && a->rows[i] == ROW_F_BACKGROUND) ? g->rh * PANEL_BG_ROW_K : g->rh;
}

/* top of row position fi (fractional: the highlight glides between rows) */
static float panel_row_y(const App *a, const PanelGeo *g, float fi)
{
    int i, n = (int)floorf(fi);
    float y = 0.0f, f = fi - (float)n;
    for (i = 0; i < n; i++) y += panel_row_h(a, g, i) + g->rg;
    if (n >= 0) y += f * (panel_row_h(a, g, n) + g->rg);
    return y;
}

/* per-row animated values (switch knobs, the chosen choice, the ring) */
static float g_row_anim[MENU_MAX_ROWS];
static int g_row_anim_page = -1;
static double g_row_anim_time;

static float approach_now(float *v, float target, float rate, float dt, int snap)
{
    if (snap) *v = target;
    else *v += (target - *v) * sf_minf(1.0f, dt * rate);
    return *v;
}

static void draw_switch(float xr, float cy, float on_t, int sel, float al)
{
    float h = 0.034f * H(), w = d_xu(0.064f * H()), x = xr - w;
    uint32_t off = 0x464A58FFu, onc = wmix(accent_hue() | 0xFFu, 0xD8DCE6FFu);
    uint32_t track = sf_col_mix(off, onc, on_t);
    float kx = x + d_xu(h * 0.5f) + (w - d_xu(h)) * on_t;
    if (on_t > 0.01f) {
        /* 1.4.1: on, the colour glows round the track (breathing like the outlines) */
        uint32_t hc = glow(onc);
        d_rrect_glow(x, cy - h * 0.5f, w, h, h * 0.5f, 0.024f * H(), sf_col_alpha(hc, 0.55f * on_t * al * (0.80f + 0.20f * g_glow)));
        d_rrect_glow(x, cy - h * 0.5f, w, h, h * 0.5f, 0.009f * H(), sf_col_alpha(hc, 0.45f * on_t * al));
    }
    glass(x, cy - h * 0.5f, w, h, h * 0.5f, track, al, 0.9f);       /* 1.5.0: glass, sharp at its size (draw.c shape_tex) */
    if (sel) d_rrect_stroke(x, cy - h * 0.5f, w, h, h * 0.5f, 0.0022f * H(), sf_col_alpha(0xFFFFFF55u, al));
    d_blob(kx, cy + h * 0.06f, h * 0.62f, sf_col_alpha(0x000000FFu, 0.30f * al));   /* the knob's soft shadow */
    {
        float kr = h * 0.38f;
        d_rrect_rows(kx - d_xu(kr), cy - kr, d_xu(kr * 2.0f), kr * 2.0f, kr, sf_col_alpha(0xFFFFFFFFu, al), sf_col_alpha(0xF4F5F8FFu, al),
                     sf_col_alpha(0xF4F5F8FFu, al), sf_col_alpha(0xDCDEE6FFu, al));
        d_rrect_rim(kx - d_xu(kr), cy - kr, d_xu(kr * 2.0f), kr * 2.0f, kr, sf_col_alpha(0xFFFFFFFFu, al), sf_col_alpha(0xFFFFFF40u, al),
                    sf_col_alpha(0x0000001Au, al), sf_col_alpha(0x00000030u, al));
    }
}

static void draw_segments(float xr, float cy, float em, const char *const *names, int n, float pos, int sel, float al)
{
    /* 0.8.4: every choice as wide as the widest, the chosen one a pill inset in the track */
    float ws[4], total = 0.0f, h = 0.042f * H(), x, pad = d_xu(em * 0.80f), wmax = 0.0f, in = 0.0045f * H();
    int i;
    float hx, hw;
    for (i = 0; i < n && i < 4; i++) wmax = sf_maxf(wmax, d_text_width(&g_font_main, em * 0.82f, names[i]));
    for (i = 0; i < n && i < 4; i++) { ws[i] = wmax + 2.0f * pad; total += ws[i]; }
    x = xr - total;
    glass(x, cy - h * 0.5f, total, h, h * 0.5f, TH_TAB_INACTIVE, al, 0.7f);   /* 0.8.5: the settings' see-through colour; 1.5.0: glass */
    /* the chosen one: a pill that glides between the choices */
    {
        int i0 = sf_clampi((int)floorf(pos), 0, n - 1), i1 = i0 + 1 < n ? i0 + 1 : i0;
        float f = clamp01(pos - (float)i0), x0 = x;
        for (i = 0; i < i0; i++) x0 += ws[i];
        hx = x0 + f * ws[i0];
        hw = sf_lerp(ws[i0], ws[i1], f);
    }
    (void)sel;
    d_rrect(hx + d_xu(in), cy - h * 0.5f + in, hw - 2.0f * d_xu(in), h - 2.0f * in, (h - 2.0f * in) * 0.5f,
            0x00000000u);
    glass(hx + d_xu(in), cy - h * 0.5f + in, hw - 2.0f * d_xu(in), h - 2.0f * in, (h - 2.0f * in) * 0.5f, 0xFFFFFF38u, al, 1.2f);   /* the chosen one: a lit glass pill */
    for (i = 0; i < n && i < 4; i++) {
        float d = sf_absf(pos - (float)i), on = 1.0f - sf_minf(1.0f, d);
        uint32_t c = sf_col_mix(TH_TEXT_DIM, TH_TEXT, on);
        shadow_under(&g_font_main, x + ws[i] * 0.5f, cy, em * 0.82f, names[i], ALIGN_CENTER, 1.0e6f, al * 0.8f);   /* 1.4.2 */
        d_text(&g_font_main, x + ws[i] * 0.5f, cy, em * 0.82f, sf_col_alpha(c, al), names[i], ALIGN_CENTER);
        x += ws[i];
    }
}

#define COLOR_DOT_STEP 0.0315f   /* 1.5.2: twelve colours (it was 0.040 for seven) */
static void draw_color_dots(float xr, float cy, float ring, float al)
{
    float r = 0.0112f * H(), step = d_xu(COLOR_DOT_STEP * H()), x0 = xr - step * (float)(UI_COLOR_COUNT - 1) - d_xu(r);
    int i;
    for (i = 0; i < UI_COLOR_COUNT; i++)        /* 1.5.2: by hue, White last; ring = the place shown */
        d_disc(x0 + step * (float)i, cy, r, sf_col_alpha(k_accent[settings_color_at(i)] | 0xFFu, al));
    d_arc(x0 + step * ring, cy, r * 1.62f, 0.0028f * H(), 0.0f, 2.0f * PI_F, sf_col_alpha(0xFFFFFFE6u, al));
}

/* 1.4.0: the Background carousel. The frame in the middle stays where it is
 * and the choices slide through it, the ones beside it turned away like the
 * cases in the cover flow: the 7 styles, then every picture with its own
 * thumbnail (bgthumb.c; a placeholder until it's made). pos = the animated
 * position (choice index). */
static void bg_placeholder(float xl, float yl0, float yl1, float xr, float yr0, float yr1, uint32_t col, float al)
{
    float cx = (xl + xr) * 0.5f, cy = (yl0 + yl1 + yr0 + yr1) * 0.25f, h = sf_minf(yl1 - yl0, yr1 - yr0);
    {   /* 1.5.1: anti-aliased (d_poly) */
        float qx[4] = { xl, xr, xr, xl }, qy[4] = { yl0, yr0, yr1, yl1 };
        float tx[3] = { cx - d_xu(h * 0.42f), cx - d_xu(h * 0.12f), cx + d_xu(h * 0.18f) }, ty[3] = { cy + h * 0.24f, cy - h * 0.10f, cy + h * 0.24f };
        d_poly(qx, qy, 4, sf_col_alpha(0x2A2E3AFFu, al));
        d_disc(cx + d_xu(h * 0.30f), cy - h * 0.16f, h * 0.08f, sf_col_alpha(col, 0.55f * al));
        d_poly(tx, ty, 3, sf_col_alpha(col, 0.45f * al));
    }
}

/* 1.5.2: how far out the side card r places beyond the first one sits:
 * each as wide as it is drawn (5% smaller every step) plus the gap */
static float bg_side_run(float r, float sw, float gap)
{
    float run = 0.0f, k = 1.0f, prev = sw;
    while (r > 0.0f) {
        float step = sf_minf(r, 1.0f), kn = sf_maxf(0.70f, k - 0.05f), wn = sw * kn;
        run += step * ((prev + wn) * 0.5f + gap);
        prev = wn; k = kn; r -= step;
    }
    return run;
}

static void draw_bg_carousel(const App *a, float x, float y, float w, float h, float pos, float al)
{
    int n = app_bg_choices(a), lo, hi, i, j, idx[16], ni = 0;
    float ch = h, cw = d_xu(ch * 16.0f / 9.0f), cx = x + w * 0.5f, cy = y + h * 0.5f;
    /* 1.5.2: the ones beside it turned further and side by side, each in its
     * own room (they were half as wide as the middle one, a little over half
     * of that apart: piled over each other), a little smaller going out */
    float sh = ch * 0.84f, sw = cw * 0.36f, gap = d_xu(0.010f * H()), step1 = cw * 0.5f + gap * 1.6f + sw * 0.5f;
    if (n <= 0 || al <= 0.003f) return;
    lo = sf_clampi((int)floorf(pos) - 6, 0, n - 1);
    hi = sf_clampi((int)ceilf(pos) + 6, 0, n - 1);
    for (i = lo; i <= hi && ni < 16; i++) idx[ni++] = i;
    for (i = 1; i < ni; i++)                        /* the far ones first, the middle one last */
        for (j = i; j > 0 && sf_absf((float)idx[j - 1] - pos) < sf_absf((float)idx[j] - pos); j--) {
            int t = idx[j]; idx[j] = idx[j - 1]; idx[j - 1] = t;
        }
    for (j = ni - 1; j >= 0; j--) {                 /* textures: the nearest first (a few are uploaded per frame) */
        int pic;
        if (app_bg_choice(a, idx[j], &pic) == BG_CUSTOM) (void)bgt_tex(pic);
    }
    for (j = 0; j < ni; j++) {
        int k = idx[j], pic, bg = app_bg_choice(a, k, &pic);
        float d = (float)k - pos, ad = sf_absf(d), t = sf_minf(ad, 1.0f), side = d < 0.0f ? -1.0f : 1.0f;
        float kk = ad <= 1.0f ? 1.0f : sf_maxf(0.70f, 1.0f - 0.05f * (ad - 1.0f));        /* further out: smaller */
        float hh = sf_lerp(ch, sh, t) * kk, ww = sf_lerp(cw, sw, t) * kk, far_h = hh * sf_lerp(1.0f, 0.70f, t);
        float off = ad <= 1.0f ? ad * step1 : step1 + bg_side_run(ad - 1.0f, sw, gap);
        float icx = cx + side * off, xl = icx - ww * 0.5f, xr = icx + ww * 0.5f;
        float in_h = hh, yl0, yl1, yr0, yr1, fa;
        uint32_t shade = sf_col_mix(0xFFFFFFFFu, 0x8E92A0FFu, 0.45f * t);
        if (side > 0.0f) { yl0 = cy - in_h * 0.5f; yl1 = cy + in_h * 0.5f; yr0 = cy - far_h * 0.5f; yr1 = cy + far_h * 0.5f; }
        else { yl0 = cy - far_h * 0.5f; yl1 = cy + far_h * 0.5f; yr0 = cy - in_h * 0.5f; yr1 = cy + in_h * 0.5f; }
        fa = al * (1.0f - 0.14f * sf_minf(ad, 3.0f));
        if (xl < x) fa *= clamp01(1.0f - (x - xl) / (ww * 0.9f));            /* fade out at the row's ends */
        if (xr > x + w) fa *= clamp01(1.0f - (xr - (x + w)) / (ww * 0.9f));
        if (fa <= 0.003f) continue;
        if (bg == BG_CUSTOM) {
            int tex = bgt_tex(pic);
            if (tex >= 0) d_tex_tilt(tex, 0.0f, 1.0f, 0.0f, 1.0f, xl, yl0, yl1, xr, yr0, yr1, sf_col_alpha(shade, fa));
            else bg_placeholder(xl, yl0, yl1, xr, yr0, yr1, 0xC8CCD8FFu, fa);
        } else {
            float u0, u1;
            int icon = ICON_THUMB0 + (bg == BG_ANIMATED ? 0 : bg - 1);
            uint32_t tint = sf_col_mix(bg_col_of(bg), 0xFFFFFFFFu, 0.40f);   /* 1.6.1: the background's own colour */
            if (d_badge_uv(icon, &u0, &u1) == 0)
                d_tex_tilt(TEX_ICONS, u0, u1, 0.0f, 1.0f, xl, yl0, yl1, xr, yr0, yr1, sf_col_alpha(sf_col_mix(tint, shade, 0.5f), fa));
        }
    }
    {   /* the frame in the middle stays put; a small spinner while the picture loads */
        float p = 0.006f * H();
        d_rrect_stroke(cx - cw * 0.5f - d_xu(p), cy - ch * 0.5f - p, cw + d_xu(2.0f * p), ch + 2.0f * p, ch * 0.10f, 0.0034f * H(),
                       sf_col_alpha(0xFFFFFFF0u, al));
        if (a->bg_pend) {
            float r = ch * 0.10f, ang = (float)fmod(a->time * 5.0, 6.2832);
            d_disc(cx + cw * 0.5f - d_xu(r * 1.6f), cy - ch * 0.5f + r * 1.6f, r * 1.25f, sf_col_alpha(0x000000FFu, 0.45f * al));
            d_arc(cx + cw * 0.5f - d_xu(r * 1.6f), cy - ch * 0.5f + r * 1.6f, r, r * 0.28f, ang, ang + 4.2f, sf_col_alpha(0xFFFFFFFFu, al));
        }
    }
}

/* what a row's animation heads for (switch 0/1, the chosen choice, the
 * colour, the background, the slider); 0 = the row has none */
static int row_anim_target(const App *a, RowKind k, float *t)
{
    const char *const *names = NULL;
    int cur = 0;
    if (k == ROW_F_BACKGROUND) {           /* 1.4.0: the carousel's position */
        *t = (float)sf_clampi(a->bg_pick, 0, app_bg_choices(a) - 1);
        return 1;
    }
    if (k == ROW_F_UI_COLOR) { *t = (float)settings_color_place(a->settings.ui_color); return 1; }
    if (menu_toggle(k, &a->settings) >= 0) { *t = (float)menu_toggle(k, &a->settings); return 1; }
    if (menu_is_slider(k)) { *t = menu_slider_value(k, &a->settings); return 1; }
    if ((a->panel == PANEL_GAME) && menu_segments(k, a->panel_plat, &a->panel_cfg, &names, &cur) > 0) { *t = (float)cur; return 1; }
    return 0;
}

/* how wide a row's value is drawn (so its name can take the rest) */
static float row_value_w(const App *a, RowKind k, const char *val, float em, int sel)
{
    const char *const *names = NULL;
    int cur = 0, n, i;
    float w = 0.0f, arrows = 2.0f * (d_text_width(&g_font_main, em, "\xE2\x80\xBA") + d_xu(em * 0.45f));
    if (menu_is_group(k)) return d_text_width(&g_font_main, em * 1.25f, "\xE2\x80\xBA");
    if (k == ROW_F_UI_COLOR) return d_xu(COLOR_DOT_STEP * H()) * (float)(UI_COLOR_COUNT - 1) + d_xu(0.0112f * H() * 3.3f);
    if (menu_toggle(k, &a->settings) >= 0) return d_xu(0.064f * H());
    if (menu_is_slider(k)) return d_xu(0.15f * H()) + d_xu(em * 0.6f) + d_text_width(&g_font_main, em, val);
    if (a->panel == PANEL_GAME && (n = menu_segments(k, a->panel_plat, &a->panel_cfg, &names, &cur)) > 0) {
        float wmax = 0.0f;
        for (i = 0; i < n; i++) wmax = sf_maxf(wmax, d_text_width(&g_font_main, em * 0.82f, names[i]));
        (void)w;
        return (float)n * (wmax + 2.0f * d_xu(em * 0.80f));
    }
    if (!val[0]) return 0.0f;
    (void)sel;      /* the arrows' room is kept when not selected too: nothing moves when the highlight comes */
    return d_text_width(&g_font_main, em, val) + (!menu_is_action(k) ? arrows : 0.0f);
}

/* 1.4.0: a round button in the drawer's corner: 0 = Home (a house), 1 = Power */
static void hdr_button(float cx, float cy, float r, int kind, int sel, float al, uint32_t hot)
{
    uint32_t ic = sf_col_alpha(sel ? 0xFFFFFFFFu : 0xFFFFFFD8u, al);
    float th = r * 0.12f;
    if (sel) d_blob(cx, cy, r * 2.3f, sf_col_alpha(hot, 0.22f * al * (0.75f + 0.25f * g_glow)));
    glass(cx - d_xu(r), cy - r, d_xu(r * 2.0f), r * 2.0f, r, sel ? 0xFFFFFF3Cu : TH_TAB_INACTIVE, al, 1.0f);   /* 1.5.0 */
    if (sel) d_arc(cx, cy, r, 0.0030f * H(), 0.0f, 2.0f * PI_F, sf_col_alpha(glow(accent_or(TH_TAB_ACTIVE, 1.0f)), al));
    /* 1.4.1: the symbols from the icon atlas: anti-aliased, a house as wide
     * as it is tall (it was drawn from separate lines: jagged, too tall) */
    (void)th;
    d_badge(kind == 0 ? ICON_HOME : ICON_POWER, cx, cy - (kind == 0 ? r * 0.02f : 0.0f), kind == 0 ? r * 1.32f : r * 1.20f, ic);
}

static void draw_panel(App *a)
{
    PanelGeo g;
    const Game *game = NULL;
    int per_game = a->panel == PANEL_GAME || a->panel == PANEL_DISC, i;
    float dt, scroll_y, clip_top, clip_bot;
    uint32_t hot = accent() | 0xFFu;
    char gtitle[64];
    const char *ptitle = a->panel == PANEL_GAME ? "Game Settings" : a->panel == PANEL_DISC ? "Choose Disc" :
                         a->panel == PANEL_PKGI ? "Choose PKGi" : "Settings";
    int page_key = a->panel * 64 + a->flow_group + 1, snap;
    if (a->panel_anim <= 0.0f) return;
    if (per_game) {
        if (a->panel_game < 0 || a->panel_game >= a->lib->tab[a->panel_tab].count) return;
        game = &a->lib->tab[a->panel_tab].games[a->panel_game];
    }
    if (a->panel == PANEL_FLOW && a->flow_group >= 0) {
        sf_strlcpy(gtitle, menu_label((RowKind)a->flow_group), sizeof(gtitle));
        ptitle = gtitle;
    }
    panel_geo(a, &g);
    /* per-row animations: snap on a new page */
    dt = (float)(a->time - g_row_anim_time);
    g_row_anim_time = a->time;
    snap = page_key != g_row_anim_page || a->page_t < 0.02f || dt < 0.0f || dt > 0.2f;
    g_row_anim_page = page_key;

    if (g.drawer) {
        /* the drawer: a whole card with a soft shadow and the breathing outline all round */
        float r = 0.040f * H();
        d_rrect_glow(g.card_x, g.card_y, g.card_w, g.card_h, r, 0.040f * H(), sf_col_alpha(0x000000FFu, 0.55f * g.alpha));
        /* 0.8.5: frosted: the blurred background under the tabs' see-through white */
        frost_rect(a, g.card_x, g.card_y, g.card_w, g.card_h, r, g.alpha);
        glass(g.card_x, g.card_y, g.card_w, g.card_h, r, 0xFFFFFF00u, g.alpha, 0.8f);   /* 1.5.0 */
        d_rrect_glow(g.card_x, g.card_y, g.card_w, g.card_h, r, 0.014f * H(),
                     sf_col_alpha(hot, 0.22f * g.alpha * (0.6f + 0.4f * g_glow)));
        d_rrect_stroke(g.card_x, g.card_y, g.card_w, g.card_h, r, 0.0035f * H(), sf_col_alpha(glow(accent_or(0xFFFFFF99u, 0.95f)), g.alpha));
    } else {
        /* beside the big case: darken the right side a little so the rows read */
        d_rect_hgrad(W() * 0.42f, 0.0f, W() * 0.58f, H(), 0x00000000u, sf_col_alpha(0x000000FFu, 0.50f * g.alpha));
    }

    /* title (cascades in first) */
    {
        float rt = clamp01((a->page_t - 0.02f) / 0.24f), re = ease_out_cubic(rt);
        float ox = (1.0f - re) * (float)a->page_dir * d_xu(0.05f * H()), al = g.alpha * re;
        float tem = g.drawer ? 0.040f * H() : 0.045f * H();
        if (g.drawer && a->panel != PANEL_FLOW) {       /* 1.6.5: Choose PKGi: the title alone */
            d_text_fit(&g_font_main, g.x + ox, g.title_y, tem, sf_col_alpha(TH_TEXT, al), ptitle, ALIGN_LEFT, g.w);
        } else if (g.drawer) {
            /* 1.4.0: the title on the left, the round Home and Power buttons on the right */
            float br = 0.027f * H(), bx1 = g.x + ox + g.w - d_xu(br), bx0 = bx1 - d_xu(br * 2.0f + 0.018f * H());
            d_text_fit(&g_font_main, g.x + ox, g.title_y, tem, sf_col_alpha(TH_TEXT, al), ptitle, ALIGN_LEFT,
                       bx0 - d_xu(br + 0.02f * H()) - (g.x + ox));
            hdr_button(bx0, g.title_y, br, 0, a->hdr_sel == HDR_HOME, al, hot);
            hdr_button(bx1, g.title_y, br, 1, a->hdr_sel == HDR_POWER, al, hot);
        } else {
            d_text_fit(&g_font_main, g.x + ox + g.w * 0.5f, g.title_y, tem, sf_col_alpha(TH_TEXT, al), ptitle, ALIGN_CENTER, g.w);   /* 0.8.2: centered */
        }
        {   /* 0.8.1: a full glowing line under the title, bright in the middle, fading at both ends
             * (like the line under the selected case) */
            uint32_t col = glow(hot), clear = col & 0xFFFFFF00u;
            float lx = g.x + ox, lw = g.w, th = 0.0036f * H(), gh = 0.016f * H();
            uint32_t core = sf_col_alpha(col, al), haze = sf_col_alpha(col, al * 0.24f);
            d_rect_hgrad(lx, g.line_y - gh * 0.5f, lw * 0.5f, gh, clear, haze);
            d_rect_hgrad(lx + lw * 0.5f, g.line_y - gh * 0.5f, lw * 0.5f, gh, haze, clear);
            d_rect_hgrad(lx, g.line_y - th * 0.5f, lw * 0.5f, th, clear, core);
            d_rect_hgrad(lx + lw * 0.5f, g.line_y - th * 0.5f, lw * 0.5f, th, core, clear);
        }
    }

    scroll_y = panel_row_y(a, &g, a->list_scroll.x);
    clip_top = g.list_y - g.rh * 0.6f;
    clip_bot = g.bottom - 0.01f * H();
    /* 0.8.3: every row's background first, then the highlight gliding over
     * them, then the names and values (before, the rows were drawn over the
     * highlight and cut it while it moved) */
    for (i = 0; i < a->nrows; i++) {
        float ry = g.list_y + panel_row_y(a, &g, (float)i) - scroll_y, rh = panel_row_h(a, &g, i);
        float rt = clamp01((a->page_t - 0.04f - (float)(i + 1) * 0.035f) / 0.24f), re = ease_out_cubic(rt);
        float ox = (1.0f - re) * (float)a->page_dir * d_xu(0.06f * H()), fa = g.alpha * re;
        if (ry + rh < clip_top || ry > clip_bot) continue;
        if (ry < g.list_y - 0.002f * H()) fa *= clamp01(1.0f - (g.list_y - ry) / (g.rh * 0.6f));
        if (ry + rh > clip_bot - g.rh * 0.6f) fa *= clamp01((clip_bot - ry - rh) / (g.rh * 0.6f) + 1.0f);
        if (fa > 0.003f && !g.drawer)   /* 1.4.2: beside the big case: darker under the glass, so the words read on any background */
            d_rrect(g.x + ox, ry, g.w, rh, g.rh * 0.5f, sf_col_alpha(0x07080CFFu, 0.42f * fa));
        if (fa > 0.003f) glass(g.x + ox, ry, g.w, rh, g.rh * 0.5f, TH_TAB_INACTIVE, fa, 0.8f);   /* the console tabs' colour; 1.5.0: glass */
    }
    /* the gliding highlight: a lighter pill; only its glow and outline are in the UI colour */
    {
        float hy = g.list_y + panel_row_y(a, &g, a->row_hl.x) - scroll_y;
        int r0 = (int)floorf(a->row_hl.x + 0.5f), i0 = sf_clampi((int)floorf(a->row_hl.x), 0, a->nrows - 1);
        float hf = clamp01(a->row_hl.x - (float)i0);
        float hh = sf_lerp(panel_row_h(a, &g, i0), panel_row_h(a, &g, sf_clampi(i0 + 1, 0, a->nrows - 1)), hf);
        float rt = clamp01((a->page_t - 0.04f - (float)(r0 + 1) * 0.035f) / 0.24f), re = ease_out_cubic(rt);
        float ox = (1.0f - re) * (float)a->page_dir * d_xu(0.06f * H()), al = g.alpha * re;
        float grow = d_xu(0.004f * H());
        if (a->panel == PANEL_FLOW && a->hdr_sel != HDR_NONE) al = 0.0f;     /* 1.4.0: on the round buttons */
        if (hy + hh > clip_top && hy < clip_bot && al > 0.0f) {
            /* like the selected console tab: no fill of its own, just the glowing
             * outline, right on the row's edge (0.8.5: no gap between them) */
            (void)grow;
            d_rrect_glow(g.x + ox, hy, g.w, hh, g.rh * 0.5f, 0.022f * H(), sf_col_alpha(hot, 0.30f * al * (0.75f + 0.25f * g_glow)));
            d_rrect_stroke(g.x + ox, hy, g.w, hh, g.rh * 0.5f, 0.0040f * H(), sf_col_alpha(glow(accent_or(TH_TAB_ACTIVE, 1.0f)), al));
        }
    }
    for (i = 0; i < a->nrows; i++) {        /* 0.8.1: every row's animation, drawn or not */
        float tgt;
        if (row_anim_target(a, a->rows[i], &tgt)) approach_now(&g_row_anim[i], tgt, 15.0f, dt, snap);
    }
    g_row_shadow = g.drawer ? 0.0f : 1.0f;     /* 1.4.2: soft shadows under the words beside the big case */
    for (i = 0; i < a->nrows; i++) {
        RowKind k = a->rows[i];
        float ry = g.list_y + panel_row_y(a, &g, (float)i) - scroll_y, rh = panel_row_h(a, &g, i);
        float rt = clamp01((a->page_t - 0.04f - (float)(i + 1) * 0.035f) / 0.24f), re = ease_out_cubic(rt);
        float ox = (1.0f - re) * (float)a->page_dir * d_xu(0.06f * H());
        float fa = g.alpha * re, cy = ry + g.rh * 0.5f, xl, xr, xl0, xr0;
        float slot = d_text_width(&g_font_main, g.em, "\xE2\x80\xBA") + d_xu(g.em * 0.45f);   /* one of the ‹ › */
        int sel = i == a->row;
        uint32_t tc;
        char val[64];
        if (ry + rh < clip_top || ry > clip_bot) continue;
        if (ry < g.list_y - 0.002f * H()) fa *= clamp01(1.0f - (g.list_y - ry) / (g.rh * 0.6f));   /* scrolled off the top */
        if (ry + rh > clip_bot - g.rh * 0.6f) fa *= clamp01((clip_bot - ry - rh) / (g.rh * 0.6f) + 1.0f);
        if (fa <= 0.003f) continue;
        xl = g.x + ox + d_xu(g.rh * 0.36f);
        xr = g.x + ox + g.w - d_xu(g.rh * 0.34f);       /* 1.4.1: the scrollbar is outside the rows now */
        /* 0.8.4: every name in the same colour: moving changes nothing but where the outline is */
        tc = TH_TEXT;
        if (k == ROW_P_PKGI) {                       /* 1.6.5: a PKGi app: its name, version and ID */
            const ScanPkgi *pk = i < a->pkgi_n ? &a->pkgi[i] : NULL;
            char lab[96];
            if (!pk) continue;
            snprintf(val, sizeof(val), "%s%s%s", pk->ver, pk->ver[0] ? "  " : "", pk->id);
            sf_strlcpy(lab, pk->title[0] ? pk->title : "PKGi", sizeof(lab));
            {
                float gap = d_xu(g.em * 1.4f), vw = d_text_width(&g_font_main, g.em * 0.9f, val);
                float lw = sf_minf(d_text_width(&g_font_main, g.em, lab), xr - xl - vw - gap);
                float x0 = (xl + xr) * 0.5f - (lw + gap + vw) * 0.5f;
                d_text_fit(&g_font_main, x0, cy, g.em, sf_col_alpha(tc, fa), lab, ALIGN_LEFT, lw);
                d_text(&g_font_main, x0 + lw + gap + vw, cy, g.em * 0.9f, sf_col_alpha(TH_TEXT_DIM, fa), val, ALIGN_RIGHT);
            }
            continue;
        }
        if (k == ROW_D_DISC) {
            const Disc *dd = lib_game_disc(a->lib, game, i);
            char lab[TITLE_MAX];
            lib_disc_name(a->lib, dd, i, lab, sizeof(lab));
            val[0] = '\0';
            if (dd && dd->size) sf_format_size(dd->size, val, sizeof(val));
            {   /* 0.8.2: name and size centered together */
                float gap = d_xu(g.em * 1.4f), vw = val[0] ? d_text_width(&g_font_main, g.em * 0.9f, val) : 0.0f;
                float lw = sf_minf(d_text_width(&g_font_main, g.em, lab), xr - xl - vw - (val[0] ? gap : 0.0f));
                float x0 = (xl + xr) * 0.5f - (lw + (val[0] ? gap + vw : 0.0f)) * 0.5f;
                d_text_fit(&g_font_main, x0, cy, g.em, sf_col_alpha(tc, fa), lab, ALIGN_LEFT, lw);
                if (val[0]) d_text(&g_font_main, x0 + lw + gap + vw, cy, g.em * 0.9f, sf_col_alpha(TH_TEXT_DIM, fa), val, ALIGN_RIGHT);
            }
            continue;
        }
        app_row_value(a, k, val, sizeof(val));
        xl0 = xl; xr0 = xr;
        {   /* 0.8.2: the name and its value centered together in the row (the
             * name gets all the room the value leaves); the value is drawn
             * ending at xr */
            float vw = row_value_w(a, k, val, g.em, sel), gap = vw > 0.0f ? d_xu(g.em * (menu_is_group(k) ? 0.7f : 1.4f)) : 0.0f;
            float lw = sf_minf(d_text_width(&g_font_main, g.em, menu_label(k)), sf_maxf(xr - xl - vw - gap, (xr - xl) * 0.30f));
            float x0 = (xl + xr) * 0.5f - (lw + gap + vw) * 0.5f;
            shadow_under(&g_font_main, x0, cy, g.em, menu_label(k), ALIGN_LEFT, lw, fa);
            d_text_fit(&g_font_main, x0, cy, g.em, sf_col_alpha(tc, fa), menu_label(k), ALIGN_LEFT, lw);
            xr = x0 + lw + gap + vw;
        }
        if (menu_is_group(k)) {
            d_text(&g_font_main, xr, cy, g.em * 1.25f, sf_col_alpha(tc, fa), "\xE2\x80\xBA", ALIGN_RIGHT);
        } else if (k == ROW_F_BACKGROUND) {
            draw_value(sel ? xr : xr - slot, cy, g.em, val, sel, sel ? row_arrows(a, k) : 0, fa);
            draw_bg_carousel(a, xl0, ry + g.rh * 0.90f, xr0 - xl0, rh - g.rh * 0.90f - 0.016f * H(), g_row_anim[i], fa);
        } else if (k == ROW_F_UI_COLOR) {
            draw_color_dots(xr, cy, g_row_anim[i], fa);
        } else if (menu_toggle(k, &a->settings) >= 0) {
            draw_switch(xr, cy, g_row_anim[i], sel, fa);
        } else if (per_game && k != ROW_G_PS2CFG) {
            const char *const *names = NULL;
            int cur = 0, n = menu_segments(k, a->panel_plat, &a->panel_cfg, &names, &cur);
            if (n > 0) draw_segments(xr, cy, g.em, names, n, g_row_anim[i], sel, fa);
            else if (val[0]) draw_value(sel ? xr : xr - slot, cy, g.em, val, sel, sel ? row_arrows(a, k) : 0, fa);
        } else if (menu_is_slider(k)) {
            float tw = d_xu(0.15f * H()), th2 = 0.0075f * H(), tx = xr - tw;
            float v = g_row_anim[i];
            d_rrect(tx, cy - th2 * 0.5f, tw, th2, th2 * 0.5f, sf_col_alpha(0x464A58FFu, fa));
            d_rrect(tx, cy - th2 * 0.5f, tw * v, th2, th2 * 0.5f, sf_col_alpha(hot, fa));
            d_disc(tx + tw * v, cy, 0.0125f * H(), sf_col_alpha(0xFAFAFCFFu, fa));
            draw_value(tx - d_xu(g.em * 0.6f), cy, g.em, val, sel, 0, fa);
        } else if (k == ROW_G_PS2CFG && (!a->ps2cfg_ok || a->ps2cfg_avail == 1u)) {
            draw_value(xr - slot, cy, g.em, val, 0, 0, fa * 0.6f);       /* 1.2: nothing to pick: no arrows */
        } else if (val[0]) {
            draw_value((sel || menu_is_action(k)) ? xr : xr - slot, cy, g.em, val, sel, sel && !menu_is_action(k) ? row_arrows(a, k) : 0, fa);
        }
    }
    g_row_shadow = 0.0f;
    /* scrollbar. 1.4.1: wider, centred in the margin between the rows and
     * the drawer's edge (it sat on the rows' right ends) */
    if (a->nrows > g.vis) {
        /* 1.4.2: from just under the line to well above the drawer's bottom edge
         * (the visible rows' height, with the tall Background row, ran over it) */
        float view = clip_bot - g.list_y, top = g.list_y + 0.004f * H(), span = clip_bot - 0.032f * H() - top;
        float total = panel_row_y(a, &g, (float)a->nrows) - g.rg;
        float frac = sf_clampf(view / sf_maxf(total, 1.0f), 0.08f, 1.0f), pos = scroll_y / sf_maxf(1.0f, total - view);
        float bw = d_xu(0.0075f * H()), br = 0.00375f * H();
        float tx = g.drawer ? (g.x + g.w + g.card_x + g.card_w) * 0.5f - bw * 0.5f : g.x + g.w + d_xu(0.022f * H());
        d_rrect(tx, top, bw, span, br, sf_col_alpha(TH_SCROLL_TRACK, g.alpha));
        d_rrect(tx, top + (span * (1.0f - frac)) * clamp01(pos), bw, span * frac, br, sf_col_alpha(accent_or(TH_SCROLL_THUMB, 0.85f), g.alpha));
    }
}

/* ---- About (1.4.0: written again): what Cover Flow Pro is, and who made it ---- */
static const char *const k_about_lines[] = {
    "Your PS1, PS2 and PS3 games from the hard drive, USB and NTFS drives",
    "Covers found and downloaded for you, in high resolution",
    "PKGi and a web browser one tab away",
    "Backgrounds, colours, music and your own button layout",
    "A file manager that browses your drives and installs packages",
};

static void title_line(float lx, float lw, float y, uint32_t hot, float al)
{
    uint32_t col = glow(hot), clear = col & 0xFFFFFF00u;
    float th = 0.0036f * H(), gh = 0.016f * H();
    uint32_t core = sf_col_alpha(col, al), haze = sf_col_alpha(col, al * 0.24f);
    d_rect_hgrad(lx, y - gh * 0.5f, lw * 0.5f, gh, clear, haze);
    d_rect_hgrad(lx + lw * 0.5f, y - gh * 0.5f, lw * 0.5f, gh, haze, clear);
    d_rect_hgrad(lx, y - th * 0.5f, lw * 0.5f, th, clear, core);
    d_rect_hgrad(lx + lw * 0.5f, y - th * 0.5f, lw * 0.5f, th, core, clear);
}

static void wordmark_text(float cx, float wy, float em, float alpha);

static void draw_about(const App *a)
{
    float e = ease_out_cubic(a->about_t), al = ease_in_out(a->about_t), sc = 0.94f + 0.06f * e;
    float w = sf_minf(d_xu(1.10f * H()), W() * 0.88f) * sc, h = 0.66f * H() * sc;
    float x = W() * 0.5f - w * 0.5f, y = 0.462f * H() - h * 0.5f, cx = W() * 0.5f, r = 0.040f * H();
    float iw = w * 0.84f, yy;
    uint32_t hot = accent() | 0xFFu, head = sf_col_mix(hot, 0xFFFFFFFFu, 0.55f);
    char ver[64];
    int i;
    if (al <= 0.003f) return;
    frost_snapshot(1);                     /* 0.9.6: what's behind this card, drawer included */
    dim_around(x, y, w, h, r, frost_opaque(a, al), sf_col_alpha(0x000000FFu, 0.62f * al));
    d_rrect_glow(x, y, w, h, r, 0.040f * H(), sf_col_alpha(0x000000FFu, 0.6f * al));
    frost_rect(a, x, y, w, h, r, al);
    d_rrect_glow(x, y, w, h, r, 0.014f * H(), sf_col_alpha(hot, 0.22f * al * (0.6f + 0.4f * g_glow)));
    d_rrect_stroke(x, y, w, h, r, 0.0035f * H(), sf_col_alpha(glow(accent_or(0xFFFFFF99u, 0.95f)), al));
    yy = y + 0.085f * H() * sc;
    wordmark_text(cx, yy, 0.064f * H() * sc, al);
    snprintf(ver, sizeof(ver), "Version %s", APP_VERSION);
    yy += 0.056f * H() * sc;
    d_text(&g_font_main, cx, yy, 0.021f * H() * sc, sf_col_alpha(TH_TEXT_DIM, al), ver, ALIGN_CENTER);
    yy += 0.034f * H() * sc;
    title_line(cx - iw * 0.5f, iw, yy, hot, al);
    yy += 0.066f * H() * sc;
    d_text_box(&g_font_main, cx, yy, iw, 0.026f * H() * sc, 2, sf_col_alpha(TH_TEXT, al),
               "Cover Flow Pro shows your game library as a cover flow and starts any game with one press.");
    yy += 0.072f * H() * sc;
    for (i = 0; i < (int)(sizeof(k_about_lines) / sizeof(k_about_lines[0])); i++) {
        d_text_fit(&g_font_main, cx, yy, 0.0215f * H() * sc, sf_col_alpha(TH_TEXT_DIM, al), k_about_lines[i], ALIGN_CENTER, iw);
        yy += 0.032f * H() * sc;
    }
    yy += 0.030f * H() * sc;
    d_text(&g_font_main, cx, yy, 0.030f * H() * sc, sf_col_alpha(head, al), "Created by SwaggHeavyy", ALIGN_CENTER);
    yy += 0.040f * H() * sc;
    d_text(&g_font_main, cx, yy, 0.021f * H() * sc, sf_col_alpha(TH_TEXT_DIM, al), "Built with Claude by Anthropic", ALIGN_CENTER);
    d_text(&g_font_main, cx, y + h - 0.058f * H() * sc, 0.017f * H() * sc, sf_col_alpha(TH_TEXT_FAINT, al),
           "Inspired by Spooky Flow", ALIGN_CENTER);
    d_text(&g_font_main, cx, y + h - 0.032f * H() * sc, 0.016f * H() * sc, sf_col_alpha(TH_TEXT_FAINT, al),
           "DualShock 3 drawing: Anna Debenham, Game Console Browsers (CC BY-SA 3.0)", ALIGN_CENTER);   /* 1.5.1 */
}

/* ---- 1.5.0: About This Game: the case, the name, Wikipedia's summary ---- */
static void card_frame(const App *a, float x, float y, float w, float h, float r, float al);

/* text in lines no wider than maxw, from (x, y) down; the last one that
 * fits ends with an ellipsis when there is more. Returns the lines drawn. */
static int draw_wrapped(float x, float y, float maxw, float em, float lh, int maxl, uint32_t col, const char *s)
{
    int lines = 0;
    while (*s && lines < maxl) {
        const char *p = s, *brk = NULL;
        float w;
        while (*p) {                                   /* as many words as fit */
            const char *q = p;
            while (*q && *q != ' ') q++;
            w = d_text_width_n(&g_font_main, em, s, (size_t)(q - s));
            if (w > maxw && brk) break;
            brk = q;
            if (!*q) break;
            p = q + 1;
        }
        if (!brk) brk = s + strlen(s);
        if (lines == maxl - 1 && *brk) {               /* the last line: an ellipsis */
            float ew = d_text_width(&g_font_main, em, "\xE2\x80\xA6");
            size_t n = (size_t)(brk - s);
            while (n > 0 && d_text_width_n(&g_font_main, em, s, n) + ew > maxw) n--;
            d_text_n(&g_font_main, x, y, em, col, s, n);
            d_text(&g_font_main, x + d_text_width_n(&g_font_main, em, s, n), y, em, col, "\xE2\x80\xA6", ALIGN_LEFT);
            return lines + 1;
        }
        d_text_n(&g_font_main, x, y, em, col, s, (size_t)(brk - s));
        lines++;
        y += lh;
        s = *brk ? brk + 1 : brk;
        while (*s == ' ') s++;
    }
    return lines;
}

static void draw_details(const App *a)
{
    float e = ease_out_cubic(a->about_t), al = ease_in_out(a->about_t), sc = 0.94f + 0.06f * e;
    float w = sf_minf(d_xu(1.20f * H()), W() * 0.90f) * sc, h = 0.68f * H() * sc;
    float x = W() * 0.5f - w * 0.5f, y = 0.462f * H() - h * 0.5f, r = 0.040f * H();
    float pad = d_xu(0.050f * H()), tx, tw, yy;
    const GameList *gl = &a->lib->tab[a->panel_tab];
    const Game *g = a->panel_game >= 0 && a->panel_game < gl->count ? &gl->games[a->panel_game] : NULL;
    uint32_t hot = accent() | 0xFFu;
    if (al <= 0.003f || !g) return;
    card_frame(a, x, y, w, h, r, al);
    {   /* the case on the left */
        int plat = app_game_plat(a->panel_tab, g), slot = cc_lookup((CoverCache *)&a->covers, a->panel_tab, a->panel_game), tex = -1;
        CoverPos p;
        float ch = h * 0.62f;
        p.h = ch; p.w = d_xu(ch * layout_case_aspect(plat));
        p.cx = x + pad + p.w * 0.5f; p.cy = y + h * 0.48f; p.bright = 1.0f;
        if (slot >= 0 && a->covers.slot[slot].state == CC_READY) tex = a->covers.slot[slot].tex;
        draw_cover(a, plat, g, &p, al, tex, tex >= 0 ? 1.0f : 0.0f, tex < 0, 0.0f);
        tx = p.cx + p.w * 0.5f + pad;
    }
    tw = x + w - pad - tx;
    yy = y + 0.075f * H() * sc;
    d_text_fit(&g_font_main, tx, yy, 0.036f * H() * sc, sf_col_alpha(TH_TEXT, al), lib_title(a->lib, g), ALIGN_LEFT, tw);
    yy += 0.046f * H() * sc;
    {
        char line[200];
        static const char *const con[PLAT_COUNT] = { "PlayStation", "PlayStation 2", "PlayStation 3" };
        int plat = app_game_plat(a->panel_tab, g);
        if (a->det_state == DET_READY && a->det.desc[0]) snprintf(line, sizeof(line), "%s  \xC2\xB7  %s", con[plat], a->det.desc);
        else snprintf(line, sizeof(line), "%s", con[plat]);
        d_text_fit(&g_font_main, tx, yy, 0.022f * H() * sc, sf_col_alpha(sf_col_mix(hot, 0xFFFFFFFFu, 0.45f), al), line, ALIGN_LEFT, tw);
    }
    yy += 0.034f * H() * sc;
    d_rect_hgrad(tx, yy, tw, 0.0025f * H(), sf_col_alpha(glow(hot), al), sf_col_alpha(glow(hot), 0.0f));
    yy += 0.050f * H() * sc;
    if (a->det_state == DET_READY) {
        float em = 0.0250f * H() * sc;
        draw_wrapped(tx, yy, tw, em, em * 1.40f, 10, sf_col_alpha(TH_TEXT_DIM, al), a->det.text);
        d_text(&g_font_main, tx, y + h - 0.040f * H() * sc, 0.017f * H() * sc, sf_col_alpha(TH_TEXT_FAINT, al),
               "From Wikipedia (CC BY-SA)", ALIGN_LEFT);
    } else {
        const char *msg = a->det_state == DET_LOADING ? "Looking it up\xE2\x80\xA6" :
                          a->det_state == DET_NOTFOUND ? "No description found for this game" :
                          "Couldn't reach Wikipedia. Is the PS3 online?";
        if (a->det_state == DET_LOADING) {
            float t = (float)a->time * 4.0f, sr = 0.014f * H();
            d_arc(tx + d_xu(sr), yy, sr, sr * 0.24f, t, t + 4.2f, sf_col_alpha(hot, al));
            d_text(&g_font_main, tx + d_xu(sr * 3.0f), yy, 0.023f * H() * sc, sf_col_alpha(TH_TEXT_DIM, al), msg, ALIGN_LEFT);
        } else {
            d_text_fit(&g_font_main, tx, yy, 0.023f * H() * sc, sf_col_alpha(TH_TEXT_DIM, al), msg, ALIGN_LEFT, tw);
        }
    }
}

/* ---- 1.4.0: Flow Settings > Controls: a plain DualShock 3 and the buttons' jobs ---- */
static void card_frame(const App *a, float x, float y, float w, float h, float r, float al)
{
    uint32_t hot = accent() | 0xFFu;
    frost_snapshot(1);
    dim_around(x, y, w, h, r, frost_opaque(a, al), sf_col_alpha(0x000000FFu, 0.62f * al));
    d_rrect_glow(x, y, w, h, r, 0.040f * H(), sf_col_alpha(0x000000FFu, 0.6f * al));
    frost_rect(a, x, y, w, h, r, al);
    glass(x, y, w, h, r, 0x0C0E1480u, al, 0.8f);            /* 1.5.0: a smoked tint (what is behind shows less), its gloss and rim of light */
    d_rrect_glow(x, y, w, h, r, 0.014f * H(), sf_col_alpha(hot, 0.22f * al * (0.6f + 0.4f * g_glow)));
    d_rrect_stroke(x, y, w, h, r, 0.0035f * H(), sf_col_alpha(glow(accent_or(0xFFFFFF99u, 0.95f)), al));
}

/* 1.5.1: the DualShock 3 itself (ds3.c: Anna Debenham's drawing), hh high,
 * centred on cx, cy; the chosen button lit on it as before */
static void draw_ds3_art(float cx, float cy, float hh, int hl, float al)
{
    float ww = d_xu(hh * (float)g_ds3.w / (float)g_ds3.h), x0 = cx - ww * 0.5f, y0 = cy - hh * 0.5f;
    uint32_t hot = accent() | 0xFFu;
    d_blob_ellipse(cx, cy + hh * 0.46f, ww * 0.42f * PA(), hh * 0.09f, sf_col_alpha(0x000000FFu, 0.45f * al));   /* its shadow */
    d_image_rot(TEX_DS3, cx, cy, ww * PA(), hh, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, sf_col_alpha(0xFFFFFFFFu, al));
    if (hl >= 0 && hl < CTL_COUNT) {
        float bx = x0 + ww * g_ds3.spot[hl][0], by = y0 + hh * g_ds3.spot[hl][1], br = hh * g_ds3.spot[hl][2];
        d_blob(bx, by, br * 2.3f, sf_col_alpha(hot, 0.55f * al * (0.7f + 0.3f * g_glow)));
        d_arc(bx, by, br * 1.08f, 0.0040f * H(), 0.0f, 2.0f * PI_F, sf_col_alpha(glow(accent_or(TH_TAB_ACTIVE, 1.0f)), al));
    }
}

static void draw_controls(const App *a)
{
    float e = ease_out_cubic(a->about_t), al = ease_in_out(a->about_t), sc = 0.94f + 0.06f * e;
    float w = sf_minf(d_xu(1.36f * H()), W() * 0.92f) * sc, h = 0.80f * H() * sc;
    float x = W() * 0.5f - w * 0.5f, y = 0.462f * H() - h * 0.5f, r = 0.040f * H();
    float lx = x + w * 0.05f, lw = w * 0.42f, rx = x + w * 0.51f, rw = w * 0.45f;
    float rh = 0.050f * H() * sc, top = y + 0.135f * H() * sc, em = 0.023f * H() * sc;
    uint32_t hot = accent() | 0xFFu;
    int b;
    if (al <= 0.003f) return;
    card_frame(a, x, y, w, h, r, al);
    d_text(&g_font_main, x + w * 0.05f, y + 0.060f * H() * sc, 0.038f * H() * sc, sf_col_alpha(TH_TEXT, al), "Controls", ALIGN_LEFT);
    d_text(&g_font_main, x + w * 0.95f, y + 0.060f * H() * sc, 0.020f * H() * sc, sf_col_alpha(TH_TEXT_FAINT, al),
           "For the cover flow. The D-pad, sticks and menu buttons never change", ALIGN_RIGHT);
    title_line(x + w * 0.05f, w * 0.90f, y + 0.095f * H() * sc, hot, al);
    {   /* 1.5.1: the real DualShock 3, as wide as the left half allows */
        float hh = sf_minf(0.40f * H() * sc, (lw / d_xu(1.0f)) * 0.97f * (float)g_ds3.h / (float)g_ds3.w);
        draw_ds3_art(lx + lw * 0.5f, y + h * 0.53f, hh, a->ctl_row < CTL_COUNT ? a->ctl_row : -1, al);
        d_text(&g_font_main, lx + lw * 0.5f, y + h - 0.045f * H() * sc, 0.015f * H() * sc, sf_col_alpha(TH_TEXT_FAINT, al),
               "Drawing: Anna Debenham, Game Console Browsers (CC BY-SA 3.0)", ALIGN_CENTER);
    }
    for (b = 0; b <= CTL_COUNT; b++) {
        float ry = top + (float)b * (rh + 0.006f * H() * sc), cy = ry + rh * 0.5f;
        int sel = a->ctl_row == b;
        if (b == CTL_COUNT) ry += 0.012f * H() * sc, cy += 0.012f * H() * sc;
        glass(rx, ry, rw, rh, rh * 0.5f, sel ? 0xFFFFFF30u : TH_TAB_INACTIVE, al, 0.8f);   /* 1.5.0 */
        if (sel) {
            d_rrect_glow(rx, ry, rw, rh, rh * 0.5f, 0.016f * H(), sf_col_alpha(hot, 0.28f * al * (0.75f + 0.25f * g_glow)));
            d_rrect_stroke(rx, ry, rw, rh, rh * 0.5f, 0.0032f * H(), sf_col_alpha(glow(accent_or(TH_TAB_ACTIVE, 1.0f)), al));
        }
        if (b == CTL_COUNT) {
            d_text(&g_font_main, rx + rw * 0.5f, cy, em, sf_col_alpha(ctl_is_default(a->ctl_map) ? TH_TEXT_DIM : TH_TEXT, al),
                   "Reset to Default", ALIGN_CENTER);
            continue;
        }
        d_badge(k_ctl_icon[b], rx + d_xu(rh * 0.70f), cy, rh * 0.62f, sf_col_alpha(0xFFFFFFFFu, al));
        d_text_fit(&g_font_main, rx + d_xu(rh * 1.35f), cy, em, sf_col_alpha(TH_TEXT_DIM, al), ctl_button_name(b), ALIGN_LEFT, rw * 0.26f);
        {
            float vr = rx + rw - d_xu(rh * 0.45f);
            const char *fn = ctl_function_name(a->ctl_map[b]);
            uint32_t c = sf_col_alpha(a->ctl_map[b] == b ? TH_TEXT : sf_col_mix(hot, 0xFFFFFFFFu, 0.55f), al);
            if (sel) {
                float aw = d_text_width(&g_font_main, em, "\xE2\x80\xBA"), fw;
                d_text(&g_font_main, vr, cy, em, c, "\xE2\x80\xBA", ALIGN_RIGHT);
                vr -= aw + d_xu(em * 0.45f);
                fw = d_text_fit(&g_font_main, vr, cy, em, c, fn, ALIGN_RIGHT, rw * 0.52f);
                d_text(&g_font_main, vr - fw - d_xu(em * 0.45f), cy, em, c, "\xE2\x80\xB9", ALIGN_RIGHT);
            } else {
                d_text_fit(&g_font_main, vr, cy, em, c, fn, ALIGN_RIGHT, rw * 0.58f);
            }
        }
    }
    if (a->ctl_confirm) {   /* 1.5.1: leaving after a change: keep them? (the old ones come back on their own) */
        float bw = w * 0.56f, bh = 0.26f * H() * sc, bx = x + (w - bw) * 0.5f, by = y + (h - bh) * 0.5f, br = 0.030f * H();
        float t = sf_maxf(0.0f, a->ctl_confirm_t), gy = by + bh * 0.76f, hx;
        char line[96];
        d_rrect(x, y, w, h, r, sf_col_alpha(0x000000FFu, 0.55f * al));
        d_rrect_glow(bx, by, bw, bh, br, 0.030f * H(), sf_col_alpha(0x000000FFu, 0.6f * al));
        d_rrect(bx, by, bw, bh, br, sf_col_alpha(0x15171DFFu, 0.97f * al));
        glass(bx, by, bw, bh, br, 0x00000000u, al, 0.9f);
        d_rrect_stroke(bx, by, bw, bh, br, 0.0030f * H(), sf_col_alpha(glow(accent_or(0xFFFFFF99u, 0.95f)), al));
        d_text(&g_font_main, bx + bw * 0.5f, by + bh * 0.24f, 0.032f * H() * sc, sf_col_alpha(TH_TEXT, al), "Keep these controls?", ALIGN_CENTER);
        snprintf(line, sizeof(line), "If not, the old ones come back in %d s", (int)ceilf(t));
        d_text(&g_font_main, bx + bw * 0.5f, by + bh * 0.47f, em * 0.92f, sf_col_alpha(TH_TEXT_DIM, al), line, ALIGN_CENTER);
        d_rect(bx + bw * 0.15f, by + bh * 0.60f, bw * 0.70f * (t / CTL_CONFIRM_TIME), 0.0030f * H(), sf_col_alpha(hot, al));   /* time left */
        hx = bx + bw * 0.30f;                    /* menus always: ✖ yes, ◯ no */
        d_badge(ICON_CROSS, hx - d_xu(em * 1.4f), gy, em * 1.35f, sf_col_alpha(0xFFFFFFFFu, al));
        d_text(&g_font_main, hx - d_xu(em * 0.45f), gy, em, sf_col_alpha(TH_TEXT, al), "Keep", ALIGN_LEFT);
        hx = bx + bw * 0.66f;
        d_badge(ICON_CIRCLE, hx - d_xu(em * 1.4f), gy, em * 1.35f, sf_col_alpha(0xFFFFFFFFu, al));
        d_text(&g_font_main, hx - d_xu(em * 0.45f), gy, em, sf_col_alpha(TH_TEXT, al), "Undo", ALIGN_LEFT);
    }
}

/* ---- 1.4.0: System > File Manager ---- */
static void fm_glyph(int kind, float cx, float cy, float s, uint32_t col, uint32_t hot)
{
    float hw = d_xu(s * 0.50f), hh = s * 0.40f;
    switch (kind) {
    case FM_K_DEVICE:
        d_rrect(cx - hw, cy - hh * 0.75f, hw * 2.0f, hh * 1.5f, s * 0.12f, sf_col_alpha(col, 0.85f));
        d_disc(cx + hw * 0.55f, cy, s * 0.07f, sf_col_alpha(0x1A1D24FFu, (col & 255u) / 255.0f));
        break;
    case FM_K_DIR:
        d_rrect(cx - hw, cy - hh, hw * 0.9f, hh * 0.5f, s * 0.08f, col);
        d_rrect(cx - hw, cy - hh * 0.72f, hw * 2.0f, hh * 1.72f, s * 0.10f, col);
        break;
    case FM_K_PKG: {
        uint32_t c = sf_col_alpha(hot, (col & 255u) / 255.0f);
        d_rrect(cx - hw * 0.86f, cy - hh, hw * 1.72f, hh * 2.0f, s * 0.08f, c);
        d_rect(cx - d_xu(s * 0.05f), cy - hh, d_xu(s * 0.10f), hh * 2.0f, sf_col_alpha(0xFFFFFFFFu, 0.55f * (col & 255u) / 255.0f));
        break;
    }
    default: {
        float px = cx - hw * 0.74f, pw = hw * 1.48f;
        d_rrect(px, cy - hh * 1.05f, pw, hh * 2.1f, s * 0.07f, sf_col_alpha(col, 0.70f));
        if (kind == FM_K_IMAGE || kind == FM_K_VIDEO || kind == FM_K_AUDIO || kind == FM_K_DISC) {
            uint32_t mark = sf_col_alpha(0x1A1D24FFu, (col & 255u) / 255.0f);
            if (kind == FM_K_DISC) { d_disc(cx, cy, s * 0.22f, mark); d_disc(cx, cy, s * 0.06f, sf_col_alpha(col, 0.70f)); }
            else if (kind == FM_K_VIDEO) {
                float tx[3] = { cx - d_xu(s * 0.12f), cx + d_xu(s * 0.18f), cx - d_xu(s * 0.12f) }, ty[3] = { cy - s * 0.17f, cy, cy + s * 0.17f };
                d_poly(tx, ty, 3, mark);
            } else if (kind == FM_K_AUDIO) {
                d_disc(cx - d_xu(s * 0.06f), cy + s * 0.12f, s * 0.08f, mark);
                d_rect(cx + d_xu(s * 0.01f), cy - s * 0.20f, d_xu(s * 0.04f), s * 0.32f, mark);
            } else {
                float tx[3] = { cx - d_xu(s * 0.24f), cx - d_xu(s * 0.04f), cx + d_xu(s * 0.14f) }, ty[3] = { cy + s * 0.20f, cy - s * 0.10f, cy + s * 0.20f };
                d_poly(tx, ty, 3, mark);
            }
        }
        break;
    }
    }
}

static void draw_files(const App *a)
{
    static float s_scroll = -1.0f;
    static double s_t;
    const Fm *f = app_fm();
    float e = ease_out_cubic(a->about_t), al = ease_in_out(a->about_t), sc = 0.94f + 0.06f * e;
    float w = sf_minf(d_xu(1.36f * H()), W() * 0.92f) * sc, h = 0.80f * H() * sc;
    float x = W() * 0.5f - w * 0.5f, y = 0.462f * H() - h * 0.5f, r = 0.040f * H();
    float lx = x + w * 0.05f, lw = w * 0.90f, rh = 0.054f * H() * sc, gap = 0.006f * H() * sc;
    float top = y + 0.150f * H() * sc, bot = y + h - 0.070f * H() * sc, em = 0.024f * H() * sc;
    uint32_t hot = accent() | 0xFFu;
    char ttl[FM_PATH_MAX + 64], info[96], lb[32];
    int vis = (int)((bot - top) / (rh + gap)), i, first;
    float target, dt;
    if (al <= 0.003f) return;
    card_frame(a, x, y, w, h, r, al);
    d_text(&g_font_main, lx, y + 0.058f * H() * sc, 0.038f * H() * sc, sf_col_alpha(TH_TEXT, al), "File Manager", ALIGN_LEFT);
    fm_title(f, ttl, sizeof(ttl));
    d_text_fit(&g_font_main, lx + lw, y + 0.058f * H() * sc, 0.021f * H() * sc, sf_col_alpha(TH_TEXT_DIM, al), ttl, ALIGN_RIGHT, lw * 0.62f);
    title_line(lx, lw, y + 0.095f * H() * sc, hot, al);
    if (vis < 1) vis = 1;
    /* the list glides so the selected row stays in view */
    first = f->sel - vis / 2;
    first = sf_clampi(first, 0, f->n > vis ? f->n - vis : 0);
    target = (float)first;
    dt = (float)(a->time - s_t);
    s_t = a->time;
    if (s_scroll < 0.0f || dt < 0.0f || dt > 0.2f || a->about_t < 0.5f) s_scroll = target;
    else s_scroll += (target - s_scroll) * sf_minf(1.0f, dt * 14.0f);
    for (i = (int)floorf(s_scroll); i < f->n && i <= (int)floorf(s_scroll) + vis; i++) {
        const FmEntry *en;
        float ry, cy, fa = al;
        int sel;
        if (i < 0) continue;
        en = &f->e[i];
        ry = top + ((float)i - s_scroll) * (rh + gap);
        cy = ry + rh * 0.5f;
        sel = i == f->sel;
        if (ry < top - rh * 0.5f) fa *= clamp01(1.0f - (top - ry) / rh);
        if (ry + rh > bot) fa *= clamp01(1.0f - (ry + rh - bot) / rh);
        if (fa <= 0.003f) continue;
        glass(lx, ry, lw, rh, rh * 0.5f, sel ? 0xFFFFFF30u : TH_TAB_INACTIVE, fa, 0.8f);   /* 1.5.0 */
        if (sel) {
            d_rrect_glow(lx, ry, lw, rh, rh * 0.5f, 0.016f * H(), sf_col_alpha(hot, 0.28f * fa * (0.75f + 0.25f * g_glow)));
            d_rrect_stroke(lx, ry, lw, rh, rh * 0.5f, 0.0032f * H(), sf_col_alpha(glow(accent_or(TH_TAB_ACTIVE, 1.0f)), fa));
        }
        fm_glyph(en->kind, lx + d_xu(rh * 0.72f), cy, rh * 0.62f, sf_col_alpha(0xE8EBF2FFu, fa), sf_col_mix(hot, 0xFFFFFFFFu, 0.25f));
        {
            const char *nm = en->kind == FM_K_DEVICE ? fm_device_label(en->name, lb, sizeof(lb)) : en->name;
            char side[48] = "";
            if (en->kind == FM_K_DEVICE) snprintf(side, sizeof(side), "/%s", en->name);
            else if (en->kind == FM_K_DIR) sf_strlcpy(side, "Folder", sizeof(side));
            else sf_format_size(en->size, side, sizeof(side));
            if (en->kind == FM_K_PKG) {
                char t2[64];
                snprintf(t2, sizeof(t2), "Package  \xC2\xB7  %s", side);
                sf_strlcpy(side, t2, sizeof(side));
            }
            d_text_fit(&g_font_main, lx + d_xu(rh * 1.40f), cy, em, sf_col_alpha(sel ? TH_TEXT : 0xFFFFFFE0u, fa), nm, ALIGN_LEFT, lw * 0.66f);
            d_text(&g_font_main, lx + lw - d_xu(rh * 0.55f), cy, em * 0.86f, sf_col_alpha(TH_TEXT_FAINT, fa), side, ALIGN_RIGHT);
        }
    }
    if (f->failed) snprintf(info, sizeof(info), "This folder can't be read");
    else if (f->n == 0) snprintf(info, sizeof(info), "Empty folder");
    else snprintf(info, sizeof(info), "%d item%s%s", f->n, f->n == 1 ? "" : "s", f->truncated ? " (the first 1024)" : "");
    d_text(&g_font_main, x + w * 0.5f, y + h - 0.036f * H() * sc, 0.019f * H() * sc, sf_col_alpha(TH_TEXT_FAINT, al), info, ALIGN_CENTER);
    if (a->fm_confirm && f->sel >= 0 && f->sel < f->n) {     /* install this package? */
        float bw = w * 0.62f, bh = 0.26f * H() * sc, bx = x + w * 0.5f - bw * 0.5f, by = y + h * 0.5f - bh * 0.5f;
        d_rrect(x, y, w, h, r, sf_col_alpha(0x000000FFu, 0.55f * al));
        d_rrect(bx, by, bw, bh, 0.030f * H(), sf_col_alpha(0x23262FF2u, al));
        d_rrect_stroke(bx, by, bw, bh, 0.030f * H(), 0.0030f * H(), sf_col_alpha(glow(accent_or(0xFFFFFF99u, 0.95f)), al));
        d_text(&g_font_main, bx + bw * 0.5f, by + bh * 0.22f, 0.032f * H() * sc, sf_col_alpha(TH_TEXT, al), "Install this package?", ALIGN_CENTER);
        d_text_fit(&g_font_main, bx + bw * 0.5f, by + bh * 0.46f, 0.024f * H() * sc, sf_col_alpha(sf_col_mix(hot, 0xFFFFFFFFu, 0.55f), al),
                   f->e[f->sel].name, ALIGN_CENTER, bw * 0.88f);
        d_text_box(&g_font_main, bx + bw * 0.5f, by + bh * 0.74f, bw * 0.86f, 0.020f * H() * sc, 2, sf_col_alpha(TH_TEXT_DIM, al),
                   "Cover Flow Pro closes and the PS3 installs it from the XMB.");
    }
}

/* 0.8.7: Storage (Flow Settings > Games & Library): how much space the
 * games take, by console and in all. Demo games don't count; games whose
 * size isn't known (folder games, for now) are counted and noted. */
static void draw_storage(const App *a)
{
    float e = ease_out_cubic(a->about_t), al = ease_in_out(a->about_t), sc = 0.94f + 0.06f * e;
    float w = sf_minf(d_xu(0.98f * H()), W() * 0.86f) * sc, h = 0.50f * H() * sc;
    float x = W() * 0.5f - w * 0.5f, y = 0.462f * H() - h * 0.5f, cx = W() * 0.5f, r = 0.040f * H();
    float iw = w * 0.80f, lx = cx - iw * 0.5f, rxe = cx + iw * 0.5f, yy, em = 0.030f * H() * sc;
    uint32_t hot = accent() | 0xFFu, head = sf_col_mix(hot, 0xFFFFFFFFu, 0.45f);
    uint64_t total = 0;
    int ngames = 0, unknown = 0, p;
    char buf[64], sz[32];
    if (al <= 0.003f) return;
    frost_snapshot(1);                     /* 0.9.6: what's behind this card, drawer included */
    dim_around(x, y, w, h, r, frost_opaque(a, al), sf_col_alpha(0x000000FFu, 0.62f * al));
    d_rrect_glow(x, y, w, h, r, 0.040f * H(), sf_col_alpha(0x000000FFu, 0.6f * al));
    frost_rect(a, x, y, w, h, r, al);
    d_rrect_glow(x, y, w, h, r, 0.014f * H(), sf_col_alpha(hot, 0.22f * al * (0.6f + 0.4f * g_glow)));
    d_rrect_stroke(x, y, w, h, r, 0.0035f * H(), sf_col_alpha(glow(accent_or(0xFFFFFF99u, 0.95f)), al));
    yy = y + 0.085f * H() * sc;
    d_text(&g_font_main, cx, yy, 0.045f * H() * sc, sf_col_alpha(TH_TEXT, al), "Storage", ALIGN_CENTER);
    yy += 0.045f * H() * sc;
    title_line(lx, iw, yy, hot, al);
    yy += 0.075f * H() * sc;
    for (p = 0; p < PLAT_COUNT; p++) {
        const GameList *gl = &a->lib->tab[p];
        uint64_t s = 0;
        int i, n = 0, u = 0;
        static const char *const names[PLAT_COUNT] = { "PS1", "PS2", "PS3" };
        for (i = 0; i < gl->count && !gl->demo; i++) {
            const Game *g = &gl->games[i];
            if (g->flags & GAME_DEMO) continue;
            n++;
            if (g->size > 0) s += g->size; else u++;
        }
        total += s; ngames += n; unknown += u;
        d_text(&g_font_main, lx, yy, em, sf_col_alpha(head, al), names[p], ALIGN_LEFT);
        if (n == 0) sf_strlcpy(buf, "No games", sizeof(buf));
        else snprintf(buf, sizeof(buf), "%d game%s", n, n == 1 ? "" : "s");
        d_text(&g_font_main, cx - iw * 0.08f, yy, em, sf_col_alpha(TH_TEXT_DIM, al), buf, ALIGN_CENTER);
        if (n > 0 && s > 0) sf_format_size(s, sz, sizeof(sz)); else sf_strlcpy(sz, n > 0 ? "Unknown" : "", sizeof(sz));
        d_text(&g_font_main, rxe, yy, em, sf_col_alpha(TH_TEXT, al), sz, ALIGN_RIGHT);
        yy += 0.068f * H() * sc;
    }
    d_rect(lx, yy - 0.036f * H() * sc, iw, 0.0022f * H(), sf_col_alpha(TH_TAB_INACTIVE, al * 2.0f));
    yy += 0.012f * H() * sc;
    d_text(&g_font_main, lx, yy, em * 1.08f, sf_col_alpha(TH_TEXT, al), "All Games", ALIGN_LEFT);
    snprintf(buf, sizeof(buf), "%d game%s", ngames, ngames == 1 ? "" : "s");
    d_text(&g_font_main, cx - iw * 0.08f, yy, em * 1.08f, sf_col_alpha(TH_TEXT_DIM, al), buf, ALIGN_CENTER);
    if (total > 0) sf_format_size(total, sz, sizeof(sz)); else sf_strlcpy(sz, "0 GB", sizeof(sz));
    d_text(&g_font_main, rxe, yy, em * 1.08f, sf_col_alpha(hot, al), sz, ALIGN_RIGHT);
    if (app_sizes_busy(a)) {
        sf_strlcpy(buf, "Adding up folder games\xE2\x80\xA6", sizeof(buf));
        d_text_fit(&g_font_main, cx, y + h - 0.050f * H() * sc, 0.021f * H() * sc, sf_col_alpha(TH_TEXT_FAINT, al), buf, ALIGN_CENTER, iw);
    } else if (unknown > 0) {
        snprintf(buf, sizeof(buf), "%d game%s with no size (nothing could be read)", unknown, unknown == 1 ? "" : "s");
        d_text_fit(&g_font_main, cx, y + h - 0.050f * H() * sc, 0.021f * H() * sc, sf_col_alpha(TH_TEXT_FAINT, al), buf, ALIGN_CENTER, iw);
    }
}

/* 0.9.2: Download Missing Covers: how it's going (it carries on in the
 * background when the card is closed; covers fade in as they arrive) */
static void draw_download(const App *a)
{
    float e = ease_out_cubic(a->about_t), al = ease_in_out(a->about_t), sc = 0.94f + 0.06f * e;
    float w = sf_minf(d_xu(1.02f * H()), W() * 0.86f) * sc, h = 0.40f * H() * sc;
    float x = W() * 0.5f - w * 0.5f, y = 0.462f * H() - h * 0.5f, cx = W() * 0.5f, r = 0.040f * H();
    float iw = w * 0.80f, lx = cx - iw * 0.5f, yy, em = 0.027f * H() * sc;
    uint32_t hot = accent() | 0xFFu;
    int pos = 0, n = 0, got = 0, busy = app_download_busy(a, &pos, &n, &got);
    float frac = busy ? (n > 0 ? (float)pos / (float)n : 0.0f) : 1.0f;   /* done: full */
    char line[128];
    if (al <= 0.003f) return;
    frost_snapshot(1);                     /* 0.9.6: what's behind this card, drawer included */
    dim_around(x, y, w, h, r, frost_opaque(a, al), sf_col_alpha(0x000000FFu, 0.62f * al));
    d_rrect_glow(x, y, w, h, r, 0.040f * H(), sf_col_alpha(0x000000FFu, 0.6f * al));
    frost_rect(a, x, y, w, h, r, al);
    d_rrect_glow(x, y, w, h, r, 0.014f * H(), sf_col_alpha(hot, 0.22f * al * (0.6f + 0.4f * g_glow)));
    d_rrect_stroke(x, y, w, h, r, 0.0035f * H(), sf_col_alpha(glow(accent_or(0xFFFFFF99u, 0.95f)), al));
    yy = y + 0.080f * H() * sc;
    d_text_fit(&g_font_main, cx, yy, 0.040f * H() * sc, sf_col_alpha(TH_TEXT, al), "Download Missing Covers", ALIGN_CENTER, iw);
    yy += 0.042f * H() * sc;
    title_line(lx, iw, yy, hot, al);
    yy += 0.066f * H() * sc;
    if (busy) snprintf(line, sizeof(line), "Looking for covers\xE2\x80\xA6  %d of %d games", pos, n);
    else if (a->dl_note[0]) sf_strlcpy(line, a->dl_note, sizeof(line));
    else snprintf(line, sizeof(line), "Done: %d cover%s added", got, got == 1 ? "" : "s");
    d_text_fit(&g_font_main, cx, yy, em, sf_col_alpha(TH_TEXT, al), line, ALIGN_CENTER, iw);
    yy += 0.050f * H() * sc;
    {   /* the progress bar: a track in the tabs' see-through colour, filled in the UI colour */
        float bh = 0.012f * H(), bw = iw, bx = lx, rr = bh * 0.5f;
        static float shown = 0.0f;
        shown += (frac - shown) * 0.15f;
        if (frac < shown) shown = frac;
        d_rrect(bx, yy - bh * 0.5f, bw, bh, rr, sf_col_alpha(TH_TAB_INACTIVE, al * 1.6f));
        if (shown > 0.002f)
            d_rrect(bx, yy - bh * 0.5f, sf_maxf(bw * shown, bh), bh, rr, sf_col_alpha(glow(accent_or(0xFFFFFFFFu, 1.0f)), al));
    }
    yy += 0.058f * H() * sc;
    if (a->dl_replaced > 0)   /* 1.2 */
        snprintf(line, sizeof(line), "Added %d (%d replaced)  \xC2\xB7  Not found %d  \xC2\xB7  Already had one %d", a->dl_got, a->dl_replaced, a->dl_missing, a->dl_have);
    else
        snprintf(line, sizeof(line), "Added %d  \xC2\xB7  Not found %d  \xC2\xB7  Already had one %d", a->dl_got, a->dl_missing, a->dl_have);
    d_text_fit(&g_font_main, cx, yy, 0.023f * H() * sc, sf_col_alpha(TH_TEXT_DIM, al), line, ALIGN_CENTER, iw);
    yy += 0.040f * H() * sc;
    if (busy) sf_strlcpy(line, "You can close this: it carries on, covers appear as they arrive", sizeof(line));
    else if (a->dl_tls) sf_strlcpy(line, "Some sources need HTTPS, which this version can't use yet", sizeof(line));
    else if (a->dl_noid > 0) snprintf(line, sizeof(line), "%d game%s without a title ID can't be looked up", a->dl_noid, a->dl_noid == 1 ? "" : "s");
    else line[0] = '\0';
    if (line[0]) d_text_fit(&g_font_main, cx, yy, 0.021f * H() * sc, sf_col_alpha(TH_TEXT_FAINT, al), line, ALIGN_CENTER, iw);
}

/* ------------------------------------------------------------------ */
/* Overlays                                                            */

/* A-Z jump feedback (L2/R2): the alphabet as a strip above the controls bar.
 * The letter you're on grows and glows in the UI color, the focus glides from
 * the letter you came from, letters with no games are dimmed; it fades out
 * after LETTER_TIME. */
static void draw_letter(const App *a)
{
    const GameList *gl = &a->lib->tab[a->tab];
    float t = a->letter_t, al;
    float span = W() * 0.62f, x0 = W() * 0.5f - span * 0.5f, step = span / (float)(LIB_BUCKETS - 1);
    float y = H() * 0.868f, ph = H() * 0.062f, k, pos;
    uint32_t acc;
    int b;
    if (t >= LETTER_TIME || !a->letter[0]) return;
    if (a->settings.show_info) {
        /* in the info line's place: the line fades out as the rail fades in */
        UiMetrics m;
        float ty, cy;
        layout_ui(d_screen(), &m);
        layout_info_y(d_screen(), &m, ref_plat(a->tab), &ty, &cy);
        y = cy;
    } else {
        /* no title/info line: the rail sits halfway between the selected case and the controls bar */
        CoverPos c0;
        BarLayout L;
        float case_bot;
        layout_cover(d_screen(), sel_plat(a, a->tab), 0.0f, &c0);
        ui_bar_layout(0, &L);
        case_bot = c0.cy + c0.h * 0.5f;
        y = sf_clampf((case_bot + L.bar_y) * 0.5f, case_bot + ph * 0.6f, L.bar_y - ph * 0.6f);
    }
    al = ease_in_out(rail_alpha(a));
    k = ease_out_cubic(sf_minf(1.0f, t / 0.30f));
    pos = sf_lerp((float)a->letter_prev_bucket, (float)a->letter_bucket, k);
    acc = wmix(sf_col_mix(accent_hue() | 0xFFu, 0xFFFFFFFFu, 0.30f), TH_TEXT);
    /* same fill and breathing outline as the controls bar */
    d_rrect(x0 - step * 1.2f, y - ph * 0.5f, span + step * 2.4f, ph, ph * 0.5f, sf_col_alpha(TH_BAR, al));
    d_rrect_stroke(x0 - step * 1.2f, y - ph * 0.5f, span + step * 2.4f, ph, ph * 0.5f, 0.0028f * H(),
                   sf_col_alpha(glow(accent_or(0xFFFFFF80u, 0.90f)), al));
    /* 1.1: no glow behind the letter any more (the letter itself stays in the UI colour) */
    for (b = 0; b < LIB_BUCKETS; b++) {
        char c[2];
        float d = (float)b - pos, f = clamp01(1.0f - sf_absf(d)), em = H() * (0.019f + 0.027f * f);   /* 0.8.2: neighbours stay small */
        int has = gl->first[b] >= 0;
        uint32_t col;
        c[0] = title_bucket_char(b); c[1] = '\0';
        if (sf_absf(d) < 0.5f) col = sf_col_alpha(acc, al);
        else col = sf_col_alpha(TH_TEXT, al * (has ? 0.35f + 0.45f * f : 0.13f));
        d_text(&g_font_main, x0 + (float)b * step, y, em, col, c, ALIGN_CENTER);
    }
}

/* Background music: a "now playing" card in the top-left corner when a song
 * starts (or SELECT skips): a music note, a little equalizer, the song name.
 * Same fill and glowing outline as the controls bar; slides in from the
 * left, stays MUSIC_CARD_TIME, slides back out. */
#define MCARD_SCROLL_WAIT  1.5f    /* s before a long name starts to scroll */
#define MCARD_SCROLL_END   1.6f    /* s it rests at the end of the name */
#define MCARD_OUT          0.5f    /* slide-out time */

static void draw_music_card(App *a, float ia)
{
    float t = a->music_card_t, len, in, out, al, slide, over, speed, off = 0.0f, swap, ny;
    float h = 0.112f * H(), r = h * 0.5f, x, y = 0.028f * H(), w;
    float kh, kw, kx, ky, tx, em_l = 0.017f * H(), em_n = 0.027f * H(), maxw, namew, tw, fade;
    float now = (float)a->time;
    int i;
    if (!a->music_name[0]) return;
    /* a music note on the left, inside the rounded end */
    kh = h * 0.62f;
    kw = d_xu(kh);
    maxw = W() * (0.283f - 0.022f) - (d_xu(h * 0.30f) + kw + d_xu(h * 0.22f) + d_xu(h * 0.38f));   /* clear of the L1 badge */
    tw = d_text_width(&g_font_main, em_n, a->music_name);
    over = tw - maxw;
    speed = d_xu(0.075f * H());                           /* scroll speed (x units per s) */
    /* a long name keeps the card up until it has scrolled all the way */
    len = MUSIC_CARD_TIME;
    if (over > 0.0f) len = sf_maxf(len, MCARD_SCROLL_WAIT + over / speed + MCARD_SCROLL_END + MCARD_OUT);
    a->music_card_len = len;
    if (t >= len || a->asleep) return;
    in = ease_out_cubic(sf_minf(1.0f, t / 0.45f));
    out = t > len - MCARD_OUT ? ease_in_out((t - (len - MCARD_OUT)) / MCARD_OUT) : 0.0f;
    al = sf_clampf(in * (1.0f - out), 0.0f, 1.0f) * ia;
    if (al <= 0.0f) return;
    if (over > 0.0f) off = sf_clampf((t - MCARD_SCROLL_WAIT) * speed, 0.0f, over);
    namew = sf_minf(tw, maxw);
    namew = sf_maxf(namew, d_text_width(&g_font_main, em_l, "NOW PLAYING") + d_xu(0.05f * H()));
    w = d_xu(h * 0.30f) + kw + d_xu(h * 0.22f) + namew + d_xu(h * 0.38f);
    swap = a->music_swap_t < 1.0f && a->music_prev_name[0] ? ease_in_out(a->music_swap_t) : 1.0f;
    if (swap < 1.0f && a->music_prev_w > 0.0f) w = sf_lerp(a->music_prev_w, w, swap);   /* the card eases to the new width */
    a->music_cur_w = w;
    a->music_cur_off = off;
    slide = (1.0f - in) + out;
    x = 0.022f * W() - slide * (w + 0.03f * W());
    d_rrect(x, y, w, h, r, sf_col_alpha(TH_BAR, al));
    d_rrect_stroke(x, y, w, h, r, 0.0028f * H(), sf_col_alpha(glow(accent_or(0xFFFFFF80u, 0.90f)), al));
    /* the note bobs a little to the beat */
    kx = x + d_xu(h * 0.30f);
    ky = y + h * 0.5f - kh * 0.5f - fabsf(sinf(now * 3.4f)) * 0.004f * H();
    {
        uint32_t ac = glow(accent_or(0xFFFFFFFFu, 1.0f) | 0xFFu);
        float cx = kx + kw * 0.5f, cy = ky + kh * 0.5f, u = kh;
        d_disc(cx, cy, u * 0.5f, sf_col_alpha(ac, 0.22f * al));
        d_disc(cx - d_xu(u * 0.17f), cy + u * 0.18f, u * 0.115f, sf_col_alpha(0xFFFFFFFFu, al));
        d_disc(cx + d_xu(u * 0.15f), cy + u * 0.12f, u * 0.115f, sf_col_alpha(0xFFFFFFFFu, al));
        d_rect(cx - d_xu(u * 0.17f) + d_xu(u * 0.08f), cy - u * 0.24f, d_xu(u * 0.045f), u * 0.42f, sf_col_alpha(0xFFFFFFFFu, al));
        d_rect(cx + d_xu(u * 0.15f) + d_xu(u * 0.08f), cy - u * 0.30f, d_xu(u * 0.045f), u * 0.42f, sf_col_alpha(0xFFFFFFFFu, al));
        d_line(cx - d_xu(u * 0.17f) + d_xu(u * 0.10f), cy - u * 0.22f, cx + d_xu(u * 0.15f) + d_xu(u * 0.10f), cy - u * 0.28f,
               u * 0.07f, sf_col_alpha(0xFFFFFFFFu, al));
    }
    /* label + equalizer, then the song name */
    tx = kx + kw + d_xu(h * 0.22f);
    d_text(&g_font_main, tx, y + h * 0.32f, em_l, sf_col_alpha(accent_or(TH_TEXT_DIM, 1.0f), al), "NOW PLAYING", ALIGN_LEFT);
    {
        float bx = tx + d_text_width(&g_font_main, em_l, "NOW PLAYING") + d_xu(0.010f * H());
        float bw = d_xu(0.0045f * H()), gap = d_xu(0.0035f * H()), base = y + h * 0.32f + em_l * 0.36f;
        for (i = 0; i < 4; i++) {
            float lv = 0.35f + 0.65f * fabsf(sinf(now * (4.1f + 1.3f * (float)i) + (float)i * 1.7f));
            float bh = em_l * 0.95f * lv;
            d_rect(bx + (float)i * (bw + gap), base - bh, bw, bh, sf_col_alpha(accent_or(TH_TEXT_DIM, 1.0f), al));
        }
    }
    fade = d_xu(0.016f * H());
    ny = y + h * 0.68f;
    if (swap < 1.0f) {
        /* the old name rises and fades out, then the new one comes up into place */
        float st = a->music_swap_t, go = ease_in_out(sf_clampf(st * 1.8f, 0.0f, 1.0f));
        d_text_window(&g_font_main, tx - a->music_prev_off, ny - go * h * 0.16f, em_n, sf_col_alpha(TH_TEXT, al * (1.0f - go)),
                      a->music_prev_name, tx - fade + sf_minf(a->music_prev_off, fade), tx + maxw + fade * 0.5f, fade);
        swap = ease_in_out(sf_clampf((st - 0.4f) / 0.6f, 0.0f, 1.0f));
        ny += (1.0f - swap) * h * 0.16f;
    }
    if (over <= 0.0f) {
        d_text(&g_font_main, tx, ny, em_n, sf_col_alpha(TH_TEXT, al * swap), a->music_name, ALIGN_LEFT);
    } else {
        /* too long: scrolls left until the end shows; the letters fade at the edges */
        d_text_window(&g_font_main, tx - off, ny, em_n, sf_col_alpha(TH_TEXT, al * swap), a->music_name,
                      tx - fade + sf_minf(off, fade), tx + maxw + fade * 0.5f, fade);   /* no left fade before it moves */
    }
}

static void draw_toast(const App *a)
{
    float t = a->toast_t, al, em = 0.024f * H(), w, h = 0.05f * H(), y;
    if (t >= TOAST_TIME || !a->toast[0]) return;
    al = sf_minf(1.0f, t / 0.15f);
    if (t > TOAST_TIME - 0.4f) al = (TOAST_TIME - t) / 0.4f;
    w = sf_minf(d_text_width(&g_font_main, em, a->toast) + d_xu(h * 1.2f), W() * 0.7f);
    y = H() * 0.868f - (1.0f - ease_out_cubic(sf_minf(1.0f, t / 0.2f))) * 0.01f * H();
    glass(W() * 0.5f - w * 0.5f, y - h * 0.5f, w, h, h * 0.5f, TH_TOAST, al, 0.9f);   /* 1.5.0 */
    d_rrect_stroke(W() * 0.5f - w * 0.5f, y - h * 0.5f, w, h, h * 0.5f, 0.0025f * H(), sf_col_alpha(glow(accent_or(0xFFFFFF80u, 0.90f)), al));
    d_text_fit(&g_font_main, W() * 0.5f, y, em, sf_col_alpha(TH_TEXT, al), a->toast, ALIGN_CENTER, w - d_xu(h));
}

/* 1.4.2: Rescan's cover download, a slim bar like the loading screen's
 * under one line of text, above the controls (it was a toast per game) */
static void draw_dl_bar(const App *a)
{
    float al = ease_in_out(sf_clampf(a->dl_bar, 0.0f, 1.0f)), em = 0.021f * H(), bw = d_xu(0.40f * H()), bh = 0.0055f * H();
    float y = H() * 0.852f, bx = W() * 0.5f - bw * 0.5f, by = y + 0.020f * H();
    char t[96];
    if (al <= 0.003f || a->mode != MODE_FLOW) return;
    if (a->dl_bar_n <= 0) snprintf(t, sizeof(t), "Looking for covers\xE2\x80\xA6");
    else if (a->dl_bar_got > 0)
        snprintf(t, sizeof(t), "Looking for covers  \xC2\xB7  %d of %d  \xC2\xB7  %d new", a->dl_bar_pos, a->dl_bar_n, a->dl_bar_got);
    else snprintf(t, sizeof(t), "Looking for covers  \xC2\xB7  %d of %d", a->dl_bar_pos, a->dl_bar_n);
    d_text(&g_font_main, W() * 0.5f, y, em, sf_col_alpha(TH_TEXT_DIM, al), t, ALIGN_CENTER);
    d_rrect(bx, by, bw, bh, bh * 0.5f, sf_col_alpha(TH_PROGRESS_TRACK, al));
    d_rrect(bx, by, bw * sf_clampf(a->dl_frac, 0.0f, 1.0f), bh, bh * 0.5f, sf_col_alpha(accent_or(TH_PROGRESS_FILL, 1.0f), al));
}

/* ------------------------------------------------------------------ */
/* Loading screen                                                      */


/* the "Cover Flow Pro" wordmark with its ghostly glow */
/* 0.8.4: the name with a slight glow (loading screens, About): a faint halo
 * and a soft ring of faint copies right around the letters */
static void wordmark_text(float cx, float wy, float em, float alpha)
{
    int i, n = (int)strlen(APP_NAME);
    float tw = d_text_width(&g_font_big, em, APP_NAME), x0 = cx - tw * 0.5f, wprev = 0.0f;
    char pre[32];
    /* 0.8.8: a soft halo behind every letter, so the glow comes from the
     * whole name (one big blob in the middle made it glow from the centre) */
    for (i = 0; i < n && i < 31; i++) {
        float wnext;
        memcpy(pre, APP_NAME, (size_t)i + 1u); pre[i + 1] = '\0';
        wnext = d_text_width(&g_font_big, em, pre);
        d_blob(x0 + (wprev + wnext) * 0.5f, wy, em * 0.95f, sf_col_alpha(TH_WORDMARK_GLOW, 0.030f * alpha));
        wprev = wnext;
    }
    for (i = 0; i < 16; i++) {      /* the letters' own glow: two rings of faint copies */
        float ang = (float)(i & 7) * PI_F * 0.25f + (i >= 8 ? PI_F * 0.125f : 0.0f), r = em * (i >= 8 ? 0.085f : 0.045f);
        d_text(&g_font_big, cx + d_xu(cosf(ang) * r), wy + sinf(ang) * r, em,
               sf_col_alpha(TH_WORDMARK_GLOW, (i >= 8 ? 0.020f : 0.035f) * alpha), APP_NAME, ALIGN_CENTER);
    }
    d_text(&g_font_big, cx, wy, em, sf_col_alpha(TH_WORDMARK, alpha), APP_NAME, ALIGN_CENTER);
}

static void draw_wordmark(const App *a, float wy, float em, float alpha)
{
    (void)a;
    wordmark_text(W() * 0.5f, wy, em, alpha);
}

/* ---- Stage reveal (0.6.9): the opening when the background is Stage -----
 * From black, the horizon line draws itself out from the middle, the scene
 * opens up from it, the shapes and particles drift in, then the name appears.
 * The cover flow then comes in over the same scene. rt = seconds since it started. */
#define REVEAL_LINE_T0   0.15f
#define REVEAL_LINE_T    1.10f
#define REVEAL_OPEN_T0   0.90f
#define REVEAL_OPEN_T    1.70f
#define REVEAL_ITEMS_T0  2.00f
#define REVEAL_ITEMS_T   0.90f

static void stage_reveal_overlay(float rt)
{
    float hy = H() * LY_HORIZON_Y;
    float open = ease_in_out(clamp01((rt - REVEAL_OPEN_T0) / REVEAL_OPEN_T));
    uint32_t lite = sf_col_mix(stage_tint(), 0xFFFFFFFFu, 0.45f), clear = lite & 0xFFFFFF00u;
    if (open < 1.0f) {
        float g = 0.22f * H(), hb = open * (sf_maxf(hy, H() - hy) + g), gw = sf_minf(g, hb);
        float top = hy - hb, bot = hy + hb;
        if (top > 0.0f) d_rect(0, 0, W(), top, 0x000000FFu);
        if (gw > 0.0f) {
            d_rect_grad(0, top, W(), gw, 0x000000FFu, 0x00000000u);
            d_rect_grad(0, bot - gw, W(), gw, 0x00000000u, 0x000000FFu);
        }
        if (bot < H()) d_rect(0, bot, W(), H() - bot, 0x000000FFu);
        if (hb <= 0.0f) d_rect(0, 0, W(), H(), 0x000000FFu);
    }
    /* the line drawing itself across, then handing over to the scene's own */
    {
        float grow = ease_out_cubic(clamp01((rt - REVEAL_LINE_T0) / REVEAL_LINE_T));
        float la = 1.0f - ease_in_out(clamp01((rt - 1.8f) / 1.0f));
        if (grow > 0.0f && la > 0.0f) {
            float hw = W() * 0.5f * grow, th = 0.0035f * H(), gh = 0.030f * H();
            uint32_t core = sf_col_alpha(lite, la), haze = sf_col_alpha(lite, 0.30f * la);
            d_rect_hgrad(W() * 0.5f - hw, hy - gh * 0.5f, hw, gh, clear, haze);
            d_rect_hgrad(W() * 0.5f, hy - gh * 0.5f, hw, gh, haze, clear);
            d_rect_hgrad(W() * 0.5f - hw, hy - th * 0.5f, hw, th, clear, core);
            d_rect_hgrad(W() * 0.5f, hy - th * 0.5f, hw, th, core, clear);
            d_blob_ellipse(W() * 0.5f, hy, (0.06f + 0.22f * grow) * W() * PA(), 0.030f * H(), sf_col_alpha(lite, 0.40f * la));
        }
    }
}

/* ---- where the name stands on the loading screens (0.7.1) -------------
 * Exactly where the selected game's case will stand, so the cover flow
 * takes over the same spot. */
typedef struct { float cx, bottom, case_w, case_h; } NameSpot;
static void name_spot(const App *a, NameSpot *k)
{
    CoverPos c;
    layout_cover(d_screen(), sel_plat(a, a->tab), 0.0f, &c);
    k->cx = c.cx; k->bottom = c.cy + c.h * 0.5f; k->case_w = c.w; k->case_h = c.h;
}

/* where the name sits: centred where the selected game's case will stand */
static float wordmark_y(const NameSpot *k) { return k->bottom - k->case_h * 0.5f; }
#define WORDMARK_EM (0.095f)

/* the name over the Stage (no status text or progress line: 0.7.1) */
static void draw_loading_stage(const App *a, float alpha, float rt)
{
    float t = (float)a->time;
    float ea = alpha * ease_in_out(clamp01((rt - REVEAL_ITEMS_T0) / REVEAL_ITEMS_T));
    float rise = 1.0f - ease_out_cubic(clamp01((rt - REVEAL_ITEMS_T0) / (REVEAL_ITEMS_T * 1.3f)));
    NameSpot k;
    if (ea <= 0.002f) return;
    name_spot(a, &k);
    draw_wordmark(a, wordmark_y(&k) + 0.02f * H() * rise, WORDMARK_EM * H(), ea);
    (void)t;
}

/* ---- Falling letters (0.7.4): the loading screen of every background
 * but Stage. The name's letters drop in one by one from above with a little
 * bounce, and the name settles into its ghostly glow, in the same spot as on
 * the Stage screen. */
#define ENTRANCE_START 2.0f /* seconds into loading the animation begins */
#define FALL_N0    0.85f    /* the first letter starts falling */
#define FALL_NL    0.075f   /* each next letter */
#define FALL_D     0.55f    /* how long a letter falls */
#define FALL_DROP  0.14f    /* from how high (fraction of the screen) */

static void draw_name_falling(const App *a, float cx, float wy, float em, float rt, float alpha)
{
    const char *name = APP_NAME;
    float total = d_text_width(&g_font_big, em, name), x = cx - total * 0.5f;
    int i, n = (int)strlen(name);
    float done = clamp01((rt - (FALL_N0 + (float)(n - 1) * FALL_NL + FALL_D)) / 0.5f);
    if (done > 0.0f) draw_wordmark(a, wy, em, alpha * done);     /* the settled name, with its ghostly glow */
    if (done >= 1.0f) return;
    for (i = 0; i < n; i++) {
        char c[2];
        float cw, u, la, dy;
        c[0] = name[i]; c[1] = '\0';
        cw = d_text_width(&g_font_big, em, c);
        u = clamp01((rt - (FALL_N0 + (float)i * FALL_NL)) / FALL_D);
        if (u > 0.0f) {
            la = clamp01(u * 3.0f);
            dy = (1.0f - ease_out_back(u)) * FALL_DROP * H();
            d_text(&g_font_big, x, wy - dy, em, sf_col_alpha(TH_WORDMARK, alpha * la * (1.0f - done)), c, ALIGN_LEFT);
        }
        x += cw;
    }
}

static void draw_loading_entrance(const App *a, float alpha, float rt)
{
    NameSpot k;
    if (alpha <= 0.002f) return;
    name_spot(a, &k);
    draw_name_falling(a, k.cx, wordmark_y(&k), WORDMARK_EM * H(), rt, alpha);
}

/* ---- 1.5.0: the title screen: at start-up the name falls in on black,
 * whatever the background (a picture behind it fought with the white name);
 * then a circle opens from the name onto the cover flow, a ring of light at
 * its edge, the name growing a little as it fades. Rescan keeps its own. ---- */
#define TITLE_Y 0.47f
static int g_title_black;          /* the start-up used it: the intro opens the circle */

/* ---- 1.6.0: the name in code rain --------------------------------------
 * Green code rains down the black; a stream runs down to each of the name's
 * letters, its head flickering through characters until it locks into the
 * letter with a flash of white, its trail fading behind it. Then the name
 * settles into its glow (1.5.0 to 1.5.8: the letters dropped in, a line
 * under the name filled as the library loaded). */
#define RAIN_T0    0.20f   /* the background streams begin */
#define RAIN_N0    0.55f   /* the first letter's stream begins */
#define RAIN_NL    0.09f   /* each next letter */
#define RAIN_FALL  0.90f   /* a letter's stream: from above the screen to its place
                              * (the last letter is in place at 2.62 s, the name settled
                              * at 3.37 s: TITLE_SHOW_TIME in app.h waits for it) */
#define RAIN_TRAIL 9       /* characters in a letter's trail */
#define RAIN_COLS  30      /* background streams */
static const char k_rain_chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ#";
static uint32_t rain_hash(uint32_t a, uint32_t b)
{
    uint32_t h = a * 2654435761u ^ (b * 0x85EBCA6Bu + 0x9E3779B9u);
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
static void rain_char(char *c, uint32_t a, uint32_t b)
{
    c[0] = k_rain_chars[rain_hash(a, b) % (uint32_t)(sizeof(k_rain_chars) - 1)];
    c[1] = '\0';
}
static float rain_lock_time(int i) { return RAIN_N0 + (float)i * RAIN_NL + RAIN_FALL; }

static void draw_code_rain(float rt, float alpha)
{
    float em = 0.030f * H(), sp = em * 1.18f;
    int j, k;
    if (alpha <= 0.003f) return;
    for (j = 0; j < RAIN_COLS; j++) {
        uint32_t h = rain_hash((uint32_t)j, 77u);
        float x = ((float)j + 0.25f + 0.5f * (float)(h & 255) / 255.0f) * W() / (float)RAIN_COLS;
        float speed = (0.22f + 0.30f * (float)((h >> 8) & 255) / 255.0f) * H();
        int len = 7 + (int)((h >> 16) % 12u);
        float span = H() + (float)len * sp + 0.25f * H();
        float yh = fmodf((float)((h >> 4) & 1023) / 1023.0f * span + speed * (rt - RAIN_T0), span) - 0.1f * H();
        for (k = 0; k < len; k++) {
            float y = yh - (float)k * sp, a = (1.0f - (float)k / (float)len);
            char c[2];
            if (y < -em || y > H() + em) continue;
            rain_char(c, (uint32_t)(j * 97 + (int)((y + 10000.0f) / sp)), (uint32_t)(rt * (k == 0 ? 16.0f : 6.0f)) + (uint32_t)k * 13u);
            d_text(&g_font_main, x, y, em, sf_col_alpha(k == 0 ? 0xC8FFD8FFu : sf_col_mix(0x3CE878FFu, 0x0C5A28FFu, (float)k / (float)len),
                                                       alpha * (k == 0 ? 0.9f : 0.55f * a * a)), c, ALIGN_CENTER);
        }
    }
}

static void draw_name_rain(float cx, float wy, float em, float rt, float alpha)
{
    const char *name = APP_NAME;
    int n = (int)strlen(name), i, k, last = 0;
    float total = d_text_width(&g_font_big, em, name), x = cx - total * 0.5f, done, tem = em * 0.42f, sp = em * 0.52f;
    for (i = 0; i < n; i++) if (name[i] != ' ') last = i;
    done = clamp01((rt - rain_lock_time(last) - 0.15f) / 0.6f);
    if (done > 0.0f) draw_wordmark(NULL, wy, em, alpha * ease_in_out(done));   /* the settled name, in its glow */
    for (i = 0; i < n; i++) {
        char c[2];
        float cw, lx, u, ytop = -0.15f * H(), yh;
        c[0] = name[i]; c[1] = '\0';
        cw = d_text_width(&g_font_big, em, c);
        lx = x + cw * 0.5f;
        x += cw;
        if (name[i] == ' ') continue;
        u = (rt - (rain_lock_time(i) - RAIN_FALL)) / RAIN_FALL;
        if (u <= 0.0f) continue;
        yh = ytop + (wy - ytop) * clamp01(u);
        {   /* the trail above the head, fading out once it has locked */
            float ta = alpha * (u < 1.0f ? 1.0f : 1.0f - clamp01((u - 1.0f) * RAIN_FALL / 0.7f));
            for (k = 1; k <= RAIN_TRAIL && ta > 0.003f; k++) {
                float y = yh - (float)k * sp - em * 0.15f, a = 1.0f - (float)(k - 1) / (float)RAIN_TRAIL;
                char t[2];
                if (y < -em) break;
                rain_char(t, (uint32_t)(i * 131 + k), (uint32_t)(rt * 9.0f) + (uint32_t)k * 7u);
                d_text(&g_font_big, lx, y, tem, sf_col_alpha(sf_col_mix(0x5CFF8AFFu, 0x0F6E30FFu, (float)(k - 1) / (float)RAIN_TRAIL),
                                                             ta * 0.75f * a * a), t, ALIGN_CENTER);
            }
        }
        if (u < 1.0f) {                  /* the head: a flickering character, growing as it nears its place */
            float g = ease_in_out(clamp01((u - 0.7f) / 0.3f)), hem = tem + (em - tem) * g;
            char h[2];
            rain_char(h, (uint32_t)(i * 31 + 5), (uint32_t)(rt * 18.0f));
            d_text(&g_font_big, lx, yh, hem, sf_col_alpha(sf_col_mix(0xC8FFD8FFu, 0xFFFFFFFFu, g), alpha), h, ALIGN_CENTER);
        } else {                         /* locked: the letter, a flash of white fading */
            float since = (u - 1.0f) * RAIN_FALL, fl = 1.0f - clamp01(since / 0.35f);
            if (fl > 0.0f) d_blob(lx, wy, em * 0.9f, sf_col_alpha(0xB8FFD0FFu, 0.35f * fl * alpha));
            if (done < 1.0f)
                d_text(&g_font_big, lx, wy, em, sf_col_alpha(sf_col_mix(TH_WORDMARK, 0xB8FFD0FFu, fl * 0.6f), alpha * (1.0f - done)), c, ALIGN_CENTER);
        }
    }
}

static void draw_title_black(const App *a, float rt)
{
    float em = WORDMARK_EM * H(), wy = H() * TITLE_Y;
    int last = (int)strlen(APP_NAME) - 1;
    float settled = clamp01((rt - rain_lock_time(last) - 0.4f) / 1.2f);
    (void)a;
    d_rect(0, 0, W(), H(), 0x000000FFu);
    draw_code_rain(rt, ease_in_out(clamp01((rt - RAIN_T0) / 0.8f)) * (1.0f - ease_in_out(settled)) * 0.7f);
    draw_name_rain(W() * 0.5f, wy, em, rt, 1.0f);
}

/* the black around a circle of radius r (soft edge), the ring of light on it */
static void title_iris(const App *a, float f)
{
    enum { N = 72 };
    float cx = W() * 0.5f, cy = H() * TITLE_Y, pa = PA();
    float far = sqrtf((W() * pa * 0.5f) * (W() * pa * 0.5f) + H() * H()) * 1.05f;
    float soft = 0.08f * H(), r = ease_in_out(f) * (far + soft) - soft * 0.5f;
    uint32_t lite = sf_col_mix(accent_or(0xFFFFFFFFu, 1.0f) | 0xFFu, 0xFFFFFFFFu, 0.35f);
    int i;
    (void)a;
    if (f >= 1.0f) return;
    if (r < 0.0f) r = 0.0f;
    r_strip_begin();                     /* the soft edge: clear inside, black outside */
    for (i = 0; i <= N; i++) {
        float ang = 6.2832f * (float)i / N, c = cosf(ang) / pa, s = sinf(ang);
        r_vtx(cx + c * r, cy + s * r, 0x00000000u);
        r_vtx(cx + c * (r + soft), cy + s * (r + soft), 0x000000FFu);
    }
    r_tris_end();
    r_strip_begin();                     /* and black out to the corners */
    for (i = 0; i <= N; i++) {
        float ang = 6.2832f * (float)i / N, c = cosf(ang) / pa, s = sinf(ang);
        r_vtx(cx + c * (r + soft), cy + s * (r + soft), 0x000000FFu);
        r_vtx(cx + c * (far + soft * 2.0f), cy + s * (far + soft * 2.0f), 0x000000FFu);
    }
    r_tris_end();
    if (r > 0.0f) {                      /* the ring of light, fading as it grows */
        float la = 1.0f - ease_in_out(f);
        d_arc(cx, cy, r + soft * 0.35f, 0.040f * H(), 0.0f, 6.2832f, sf_col_alpha(lite, 0.16f * la));
        d_arc(cx, cy, r + soft * 0.35f, 0.0040f * H(), 0.0f, 6.2832f, sf_col_alpha(lite, 0.75f * la));
    }
}

/* 1: the loading screen is the Stage reveal; 2: the name's entrance over
 * the chosen background; -1: black (settings / Stage not ready yet);
 * 3 (1.5.0): the title screen on black (start-up) */
static int loading_style(const App *a)
{
    int stage_ok = g_stage_tex >= 0 || g_src_base != NULL;
    if (!a->settings_ready && !a->rescan) return -1;      /* a rescan has them already */
    if (!a->rescan) return 3;
    if (a->settings.background != BG_STAGE) return 2;
    if (stage_ok) return 1;
    return a->load_step <= LOAD_PREPARE ? -1 : 2;        /* Stage failed to load: the entrance */
}

static void draw_loading(const App *a, float alpha)
{
    float t = (float)a->time;
    float wy = H() * 0.565f, em = 0.105f * H(), breathe = 0.75f + 0.25f * sinf(t * 1.6f);
    int i;
    /* ghostly glow: soft blob + faint offset copies */
    d_blob(W() * 0.5f, wy, 0.34f * H(), sf_col_alpha(TH_WORDMARK_GLOW, 0.09f * alpha * breathe));
    {
        /* two soft rings of faint offset copies approximate a blur */
        static const float rr[2] = { 0.008f, 0.017f }, aa[2] = { 0.030f, 0.016f };
        int ring;
        for (ring = 0; ring < 2; ring++) {
            for (i = 0; i < 12; i++) {
                float ang = (float)i * PI_F / 6.0f + t * 0.25f + (float)ring * 0.26f, r = rr[ring] * H();
                d_text(&g_font_big, W() * 0.5f + d_xu(cosf(ang) * r), wy + sinf(ang) * r, em,
                       sf_col_alpha(TH_WORDMARK_GLOW, aa[ring] * alpha * breathe), APP_NAME, ALIGN_CENTER);
            }
        }
    }
    d_text(&g_font_big, W() * 0.5f, wy, em, sf_col_alpha(TH_WORDMARK, alpha), APP_NAME, ALIGN_CENTER);
    d_text(&g_font_main, W() * 0.5f, H() * 0.685f, 0.024f * H(), sf_col_alpha(TH_TEXT_DIM, alpha), a->load_status, ALIGN_CENTER);
    {
        float bw = d_xu(0.42f * H()), bh = 0.0065f * H(), bx = W() * 0.5f - bw * 0.5f, by = H() * 0.725f;
        d_rrect(bx, by, bw, bh, bh * 0.5f, sf_col_alpha(TH_PROGRESS_TRACK, alpha));
        d_rrect(bx, by, bw * sf_clampf(a->load_shown, 0.0f, 1.0f), bh, bh * 0.5f, sf_col_alpha(accent_or(TH_PROGRESS_FILL, 1.0f), alpha));
    }
}

/* ------------------------------------------------------------------ */

/* 1.3.0: the PKGi tab: PKGi's own icon big in the middle, its name and
 * version, and ✖ opens it (PKGi PS3 RUS MOD, NP00PKGI3) */
static void draw_pkgi_page(const App *a, float xoff, float alpha)
{
    float cx = W() * 0.5f + xoff, cy = H() * 0.40f, ih = 0.30f * H(), iw = d_xu(ih * 320.0f / 176.0f);
    uint32_t acc = accent_or(0xFFFFFFFFu, 1.0f) | 0xFFu;
    if (alpha <= 0.003f) return;
    d_blob(cx, cy, 0.40f * H(), sf_col_alpha(acc, 0.10f * alpha));
    if (a->pkgi_tex >= 0) {             /* 1.4.0: no outline or glow round the icon */
        d_image(a->pkgi_tex, cx - iw * 0.5f, cy - ih * 0.5f, iw, ih, sf_col_alpha(0xFFFFFFFFu, alpha));
    } else {
        d_rrect(cx - iw * 0.5f, cy - ih * 0.5f, iw, ih, 0.022f * H(), sf_col_alpha(0x1A1D26FFu, alpha));
        d_text(&g_font_big, cx, cy, 0.11f * H(), sf_col_alpha(0xFFFFFFC0u, alpha), "PKGi", ALIGN_CENTER);
    }
    {
        char ln[96];
        float y = cy + ih * 0.5f + 0.065f * H();
        if (a->pkgi_installed) {
            snprintf(ln, sizeof(ln), "%s%s%s", a->pkgi_title[0] ? a->pkgi_title : "PKGi PS3", a->pkgi_ver[0] ? "  \xC2\xB7  " : "", a->pkgi_ver);
            d_text(&g_font_main, cx, y, 0.040f * H(), sf_col_alpha(TH_TEXT, alpha), ln, ALIGN_CENTER);
            if (a->pkgi_n > 1) {                         /* 1.6.5 */
                char more[80];
                snprintf(more, sizeof(more), "%d PKGi apps installed: choose which one to open", a->pkgi_n);
                d_text(&g_font_main, cx, y + 0.050f * H(), 0.025f * H(), sf_col_alpha(TH_TEXT_DIM, alpha), more, ALIGN_CENTER);
            } else
                d_text(&g_font_main, cx, y + 0.050f * H(), 0.025f * H(), sf_col_alpha(TH_TEXT_DIM, alpha),
                       "Download games, DLC, themes and avatars straight to your PS3", ALIGN_CENTER);
            {   /* the button */
                const char *bt = a->pkgi_n > 1 ? "Choose PKGi" : "Open PKGi";
                float em = 0.030f * H(), bh = 0.062f * H(), tw = d_text_width(&g_font_main, em, bt), bw = tw + d_xu(bh * 1.6f);
                float by = y + 0.125f * H();
                d_rrect(cx - bw * 0.5f, by - bh * 0.5f, bw, bh, bh * 0.5f, sf_col_alpha(acc, 0.90f * alpha));
                d_badge(ICON_CROSS, cx - bw * 0.5f + d_xu(bh * 0.55f), by, bh * 0.58f, sf_col_alpha(0xFFFFFFFFu, alpha));
                d_text(&g_font_main, cx + d_xu(bh * 0.25f), by, em, sf_col_alpha(0xFFFFFFFFu, alpha), bt, ALIGN_CENTER);
            }
        } else {
            d_text(&g_font_main, cx, y, 0.036f * H(), sf_col_alpha(TH_TEXT, alpha), "PKGi isn't installed", ALIGN_CENTER);
            d_text(&g_font_main, cx, y + 0.048f * H(), 0.024f * H(), sf_col_alpha(TH_TEXT_DIM, alpha),
                   "Install any PKGi PS3 from Package Manager, then Rescan Library", ALIGN_CENTER);
        }
    }
}

/* 1.3.0: one tab's page: the cover flow, PKGi or the Web */
static void draw_flow_ui(App *a, const UiMetrics *mm, float intro, float ia);
static void draw_flow_rows(App *a, const UiMetrics *mm, float intro, float ia, float xoff, float sa);

static void draw_sect(App *a, int sect, const UiMetrics *m, float intro, float ia, float xoff, float sa)
{
    if (sect == SECT_PKGI) draw_pkgi_page(a, xoff, ia * sa);
    else if (sect == SECT_WEB) web_draw(xoff, ia * sa * g_ui_k, accent_or(0xFFFFFFFFu, 1.0f) | 0xFFu);
    else draw_flow_rows(a, m, intro, ia, xoff, sa);
}

/* the cover flow and everything over it; ia = its opacity (0.7.1: also used
 * to fade it out when Rescan Library starts) */
static void draw_flow_ui(App *a, const UiMetrics *mm, float intro, float ia)
{
    UiMetrics m = *mm;
    float pgame = (a->panel == PANEL_GAME || a->panel == PANEL_DISC) ? ease_in_out(a->panel_anim) : 0.0f;
    /* 0.8.7: Hide Cover Flow UI: only the cases (and the background); it all
     * comes back while a settings panel is open */
    float uk = 1.0f - ease_in_out(a->hide_t) * (1.0f - ease_in_out(a->panel_anim));
    float bark = sf_maxf(uk, sf_minf(1.0f, a->hold.shown * 6.0f));   /* holding ◯ shows the bar and its ring */
    /* 1.5.1: a card over a panel (Controls, About This Game, Storage...) covers
     * nearly the whole screen: the tabs and the cover row fade out as it opens
     * and aren't drawn at all once it's open (the drawer already does). Behind
     * the card's frosted glass only the background is left: on the PS3 the
     * Controls page was 30 fps with all of it still drawn underneath. */
    float behind = (a->panel != PANEL_NONE && a->about) ? 1.0f - ease_in_out(a->about_t) : 1.0f;
    g_ui_k = uk;
    case_light_update(a);
    /* tabs */
    {   /* 0.8.1: display mode dims the console tabs like the other cases; Game Settings hides them */
        static float s_tk = -1.0f;       /* 1.1: PS3 Games Only: the tabs fade out (and back) */
        static double s_tt = -1.0;
        /* 1.3.0: the tab bar always shows (PKGi and the Web are tabs too) */
        float target = 1.0f, dtk = s_tt < 0.0 ? 1.0f : (float)(a->time - s_tt);
        float ta;
        if (s_tk < 0.0f || dtk < 0.0f || a->intro < 1.0f) s_tk = target;
        else s_tk += (target - s_tk) * sf_minf(1.0f, sf_minf(dtk, 0.1f) * 5.0f);
        if (sf_absf(target - s_tk) < 0.003f) s_tk = target;
        s_tt = a->time;
        ta = ia * uk * sf_lerp(1.0f, DISPLAY_DIM, ease_in_out(a->display_t)) * (1.0f - pgame) * ease_in_out(s_tk) * behind;
        if (ta > 0.003f) draw_tabs(a, ta, -(1.0f - intro) * 0.05f * H());
    }
    /* 1.3.0: the tab's page; switching between the games, PKGi and the Web
     * slides the old page out and the new one in */
    if (behind <= 0.003f) {
        /* under an open card: nothing of the page */
    } else if (a->sect_anim < 1.0f && a->sect_prev != a->sect) {
        float e = ease_out_cubic(a->sect_anim), dist = W() * 0.45f;
        draw_sect(a, a->sect_prev, &m, intro, ia * behind, -(float)a->sect_dir * e * dist, 1.0f - e);
        draw_sect(a, a->sect, &m, intro, ia * behind, (float)a->sect_dir * (1.0f - e) * dist, e);
    } else {
        draw_sect(a, a->sect, &m, intro, ia * behind, 0.0f, 1.0f);
    }
    if (a->panel != PANEL_NONE) {
        if (a->panel == PANEL_FLOW || a->panel == PANEL_PKGI) {      /* the cover flow dims under the drawer */
            PanelGeo g;
            panel_geo(a, &g);
            if (g.drawer && g.alpha > 0.003f) frost_snapshot(0);   /* 0.9.6: the cover flow, for the drawer's glass */
            dim_around(g.card_x, g.card_y, g.card_w, g.card_h, 0.040f * H(), frost_opaque(a, g.alpha),
                       sf_col_alpha(0x000000FFu, 0.40f * ease_in_out(a->panel_anim) * (1.0f - ease_in_out(a->about_t))));
        }
        draw_panel(a);
    }
    draw_music_card(a, ia * uk * behind);
    if (a->panel != PANEL_NONE && a->about_t > 0.0f) {   /* 0.8.5: over the music card */
        if (a->card == CARD_STORAGE) draw_storage(a);
        else if (a->card == CARD_DOWNLOAD) draw_download(a);
        else if (a->card == CARD_CONTROLS) draw_controls(a);   /* 1.4.0 */
        else if (a->card == CARD_FILES) draw_files(a);
        else if (a->card == CARD_DETAILS) draw_details(a);   /* 1.5.0 */
        else draw_about(a);
    }
    draw_bar(a, ia * bark);
    g_ui_k = 1.0f;
    draw_letter(a);
    draw_dl_bar(a);                  /* 1.4.2 */
    draw_toast(a);
}

/* the cover rows and the game's title / info, shifted by xoff (a tab slide) at sa */
static void draw_flow_rows(App *a, const UiMetrics *mm, float intro, float ia, float xoff, float sa)
{
    UiMetrics m = *mm;
    float flow_dx = (a->panel == PANEL_FLOW ? -W() * 0.15f * ease_in_out(a->panel_anim * (1.0f - ease_in_out(a->about_t))) : 0.0f) + xoff;
    float pgame = (a->panel == PANEL_GAME || a->panel == PANEL_DISC) ? ease_in_out(a->panel_anim) : 0.0f;
    float uk = g_ui_k;
    ia *= sa;
    /* cover rows (tab switch: old slides out, new slides in) */
    if (a->tab_anim < 1.0f && a->tab_prev != a->tab) {
        float e = ease_out_cubic(a->tab_anim), dist = W() * 0.45f;
        /* 1.1: with the drawer open (PS3 Games Only switches tabs from it)
         * both rows keep the drawer's shift: they jumped to the middle */
        draw_flow_row(a, a->tab_prev, -(float)a->tab_dir * e * dist + flow_dx, (1.0f - e) * ia);
        draw_flow_row(a, a->tab, (float)a->tab_dir * (1.0f - e) * dist + flow_dx, e * ia);
    } else {
        /* after the loading screens the selected case appears where the name stood */
        float rx = (a->reveal_start > -999.0f ? 0.0f : (1.0f - intro) * W() * 0.12f) + flow_dx;
        const TabView *v = &a->view[a->tab];
        /* 0.8.7: gliding fast, a light motion blur: the row twice, a quarter
         * of a frame's travel behind and ahead, so a TV doesn't show two
         * sharp rows a step apart (the eye sees one smooth smear) */
        float e = ease_in_out(v->flat), d = v->scroll.v * (1.0f / 60.0f) * e;
        /* 1.6.8: not in Tilted / Carousel: there the row never goes flat, and
         * three copies of a wall-to-wall shelf cost three shelves a frame
         * (All in One Flow: ~28 ms of CPU, 30 fps while gliding) */
        if (e > 0.02f && sf_absf(d) > 0.01f && a->settings.flow_style < FLOW_STYLE_TILTED) {
            /* 1.0: three copies over the whole frame's travel (-1/3, 0, +1/3),
             * each weighing the same (1, then 1/2, then 1/3 over what's
             * there): the cases' thin plastic edges smear like the covers do
             * (two copies half a step apart left them as two sharp lines) */
            g_scroll_bias = 0.0f;
            draw_flow_row(a, a->tab, rx, ia);
            g_scroll_bias = -d / 3.0f;
            draw_flow_row(a, a->tab, rx, ia * 0.5f * e);
            g_scroll_bias = d / 3.0f;
            draw_flow_row(a, a->tab, rx, ia * (1.0f / 3.0f) * e);
            g_scroll_bias = 0.0f;
        } else {
            draw_flow_row(a, a->tab, rx, ia);
        }
    }
    {   /* display mode / Game Settings: the title and info fade out; Flow Settings: they move with the row */
        float fade = (1.0f - sf_maxf(ease_in_out(a->display_t), pgame)) * (1.0f - ease_in_out(a->view[a->tab].flat)) * uk;
        g_info_dx = flow_dx;
        if (fade > 0.0f) draw_info(a, ia * fade, &m);
        g_info_dx = 0.0f;
    }
}

void ui_draw(App *a)
{
    UiMetrics m;
    float intro, ia;
    int animated = 1;
    static int s_wait;      /* a colour chosen on the Stage waits for its scene */
    int before = g_accent;
    g_live_tex = -1;                 /* 0.9.6: no copy of this frame yet */
    g_ctl = a->ctl_map;              /* 1.4.0 */
    if (a->mode == MODE_LOADING) ui_set_color(a->settings.ui_color);
    else ui_follow_color(a->settings.ui_color, a->time);
    g_ui_time = a->time;
    /* 0.8.7: on the Stage the new colour's scene takes a few frames to make;
     * the UI (shapes, outlines, buttons) waits for it, then everything
     * crossfades together (it used to change first). Only a change made on
     * the Stage waits: one already fading when the Stage comes goes on. */
    /* 0.9.7: the Stage only again (the other backgrounds' cards don't show its glass) */
    if (g_accent != before) s_wait = a->mode != MODE_LOADING && a->settings.background == BG_STAGE;
    if (s_wait && a->settings.background == BG_STAGE && g_src_base && g_stage_baked && !g_stage_xfade_off &&
        g_baked_tint != stage_tint())
        g_accent_t0 = a->time;
    else
        s_wait = 0;
    set_glow(a->time);
    backdrop_update(a);                  /* 1.6.3 */
    /* composite the Stage during loading, so the cover flow doesn't start with a hitch */
    if (a->mode == MODE_LOADING && a->settings_ready && a->settings.background == BG_STAGE && g_src_base &&
        (!g_stage_baked || g_baked_tint != stage_tint()))
        stage_bake(stage_tint());
    /* 0.7.5: on another background, Stage is made ready in small steps, so
     * choosing it later doesn't stall a frame */
    else if (a->mode != MODE_LOADING && a->settings_ready && a->settings.background != BG_STAGE && g_src_base &&
             a->intro >= 1.0f && (!g_stage_baked || g_baked_tint != stage_tint() || g_job_phase >= 0))
        stage_job(stage_tint(), 0);
    layout_use_case_images(a->settings.cases);
    {   /* Stage: on its floor; others: centred. 0.8.7: the cases move between the two with the background's crossfade */
        static float k_from = -1.0f, k_to = -1.0f;
        static double k_t0 = -100.0;
        /* 1.4.2: Game Library > Flow Style can keep them on the floor or flat whatever the background */
        float to = a->settings.flow_style == FLOW_STYLE_FLOOR ? 1.0f : a->settings.flow_style >= FLOW_STYLE_FLAT ? 0.0f :
                   a->settings.background == BG_STAGE ? 1.0f : 0.0f, f;
        if (k_to < 0.0f || a->mode == MODE_LOADING) { k_from = k_to = to; k_t0 = -100.0; }
        if (to != k_to) { k_from = layout_floor_k(); k_to = to; k_t0 = a->time; }
        f = clamp01((float)((a->time - k_t0) / BG_FADE_TIME));
        layout_set_floor_k(sf_lerp(k_from, k_to, ease_in_out(f)));
    }
    {   /* 1.2: All in One Flow: the cases at their real sizes; they grow / shrink into it */
        static float r_from = -1.0f, r_to = -1.0f;
        static double r_t0 = -100.0;
        float to = a->tab >= TAB_ALL ? 1.0f : 0.0f, f;   /* 1.5.0: Favorites and Search too */
        if (r_to < 0.0f || a->mode == MODE_LOADING) { r_from = r_to = to; r_t0 = -100.0; }
        if (to != r_to) { r_from = layout_relative_k(); r_to = to; r_t0 = a->time; }
        f = clamp01((float)((a->time - r_t0) / 0.45f));
        layout_set_relative_k(sf_lerp(r_from, r_to, ease_in_out(f)));
    }
    layout_ui(d_screen(), &m);
    g_intro_shapes = g_intro_parts = 1.0f;
    if (a->mode != MODE_LOADING) {
        /* 0.8.5: a new background fades in over the one it replaces */
        static int shown = -1, from = -1;
        static double t0 = -100.0;
        int now = a->settings.background;
        float f;
        if (shown < 0) shown = now;
        if (now != shown) {
            from = (shown == BG_CUSTOM && now == BG_CUSTOM) ? -1 : shown;
            shown = now;
            t0 = a->time;
        }
        f = (float)((a->time - t0) / BG_FADE_TIME);
        if (from >= 0 && f < 1.0f && f >= 0.0f && !(from == BG_CUSTOM && g_bg_tex < 0)) {
            f = f * f * (3.0f - 2.0f * f);
            draw_background_as(a, 1.0f, animated, from);
            draw_background_as(a, f, animated, now);
            g_bgfade_from = from; g_bgfade_f = f;
        } else {
            from = -1;
            draw_background(a, 1.0f, animated);
            g_bgfade_from = -1; g_bgfade_f = 1.0f;
        }
    }

    if (a->mode == MODE_LOADING) {
        int style = loading_style(a);
        /* Rescan Library (0.7.1): the cover flow fades out over the same
         * background while the name fades in */
        float rf = a->rescan ? ease_in_out(clamp01((a->load_t - RESCAN_OUT_TIME * 0.6f) / 0.5f)) : 1.0f;
        g_title_black = style == 3 || style == -1;
        if (style == 3) {
            float rt;
            if (a->reveal_start <= -999.0f) a->reveal_start = sf_maxf(a->load_t, ENTRANCE_START);
            rt = a->load_t - a->reveal_start;
            draw_title_black(a, rt);
        } else if (style == 1) {
            float rt;
            /* 1.1: like the other backgrounds' entrance (0.8.1), it starts at
             * ENTRANCE_START: at 0.5 s most of it played while the TV was
             * still black after the video mode switch (it ends at 4.9 s) */
            if (a->reveal_start <= -999.0f) a->reveal_start = a->rescan ? -100.0f : sf_maxf(a->load_t, ENTRANCE_START);
            rt = a->load_t - a->reveal_start;
            g_intro_shapes = ease_in_out(clamp01((rt - 1.6f) / 1.6f));
            g_intro_parts = ease_in_out(clamp01((rt - 1.2f) / 1.6f));
            draw_background_as(a, 1.0f, 1, BG_STAGE);
            g_intro_shapes = g_intro_parts = 1.0f;
            stage_reveal_overlay(rt);
            draw_loading_stage(a, rf, rt);
        } else if (style == 2) {
            float rt, fade;
            int bg = a->settings.background == BG_STAGE ? BG_ANIMATED : a->settings.background;
            /* 0.8.1: many TVs stay black for 2-3 s after the PS3 switches video
             * mode, so the animation starts at ENTRANCE_START (it ends well within LOAD_MIN_TIME) */
            if (a->reveal_start <= -999.0f) a->reveal_start = a->rescan ? -100.0f : sf_maxf(a->load_t, ENTRANCE_START);
            rt = a->load_t - a->reveal_start;
            draw_background_as(a, 1.0f, animated, bg);
            fade = 1.0f - ease_in_out(clamp01(rt / 1.2f));      /* the background fades in from black */
            if (fade > 0.0f) d_rect(0, 0, W(), H(), sf_col_alpha(0x000000FFu, fade));
            draw_loading_entrance(a, rf, rt);
        } else {
            d_rect(0, 0, W(), H(), 0x000000FFu);
        }
        if (a->rescan && a->load_t < RESCAN_OUT_TIME)
            draw_flow_ui(a, &m, 1.0f, 1.0f - ease_in_out(a->load_t / RESCAN_OUT_TIME));
    } else {
        intro = ease_out_cubic(a->intro);
        ia = ease_in_out(sf_clampf(a->intro * 1.4f - 0.25f, 0.0f, 1.0f));   /* UI fades in as the loading screen fades out */
        draw_flow_ui(a, &m, intro, ia);
        if (a->intro < 1.0f && g_title_black) {
            /* 1.5.0: the circle opens from the name; the name grows a little and fades */
            float na = 1.0f - ease_in_out(clamp01(a->intro / 0.55f));
            title_iris(a, a->intro);
            if (na > 0.0f) draw_wordmark(a, H() * TITLE_Y, WORDMARK_EM * H() * (1.0f + 0.12f * ease_out_cubic(a->intro)), na);
        } else if (a->intro < 1.0f) {
            /* the loading screen (with its own background) cross-fades out on top */
            float la = 1.0f - ease_in_out(sf_clampf(a->intro * 1.25f, 0.0f, 1.0f));
            if (la > 0.0f && a->reveal_start > -999.0f && a->settings.background == BG_STAGE &&
                (g_stage_tex >= 0 || g_src_base)) {
                /* Stage reveal: same scene underneath, only the name fades */
                draw_loading_stage(a, la, 100.0f);
            } else if (la > 0.0f && a->reveal_start > -999.0f) {
                /* the name fades; the cases take their place */
                draw_loading_entrance(a, la, 100.0f);
            } else if (la > 0.0f) {
                draw_background_as(a, la, 1, BG_ANIMATED);
                draw_loading(a, la);
            }
        }
    }
    if (a->exit_fade > 0.0f) d_rect(0, 0, W(), H(), sf_col_alpha(TH_FADE, ease_in_out(a->exit_fade)));
    if (a->sleep_t > 0.0f) d_rect(0, 0, W(), H(), sf_col_alpha(0x000000FFu, SLEEP_DIM * ease_in_out(a->sleep_t)));
}

/* Stage helper (0.9.9: was stage.c) */
void stage_highlight(const unsigned char *v, int n, unsigned char *out)
{
    int i;
    for (i = 0; i < n; i++) {
        int x = (int)v[i] - 150;
        if (x <= 0) { out[i] = 0; continue; }
        /* (x / 105)^2, so only the hottest cores turn white */
        x = x * x * 255 / (105 * 105);
        out[i] = (unsigned char)(x > 255 ? 255 : x);
    }
}

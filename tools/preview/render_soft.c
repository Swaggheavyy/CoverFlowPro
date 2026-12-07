/* render_soft.c - software implementation of render.h for host previews.
 * Rasterizes per-vertex-colored triangles and textured quads (bilinear),
 * non-AA pixel-center sampling like the RSX, straight alpha blending. */
#include "render_soft.h"
#include "../../src/core/render.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int w, h; unsigned char *rgba; } SoftTex;

static float *g_fb;               /* RGB float */
static int g_pw, g_ph;
static float g_sx = 1.0f, g_sy = 1.0f;
static SoftTex g_tex[TEX_COUNT_ALL];
static uint16_t g_cover_mem[R_COVER_SLOTS][R_COVER_SLOT_BYTES / 2];
static uint16_t g_spine_mem[R_COVER_SLOTS][R_SPINE_SLOT_BYTES / 2];   /* 1.5.4 */

typedef struct { float x, y, u, v, c[4], q; } SV;   /* 1.5.7: q = 1 / w (perspective) */
static SV g_v[4];
static int g_nv, g_mode, g_curtex;  /* mode 0 tris, 1 quads */
long g_soft_vertex_count;
long g_soft_pixel_count;
#ifdef SF_FILL_PROFILE
#include <execinfo.h>
#define FP_MAX 512
void *g_fp_site[FP_MAX][3]; long g_fp_px[FP_MAX]; int g_fp_n; static int g_fp_cur = -1;
static void fp_begin(void)
{
    void *bt[6]; int n = backtrace(bt, 6), i;
    void *k0 = n > 2 ? bt[2] : 0, *k1 = n > 3 ? bt[3] : 0, *k2 = n > 4 ? bt[4] : 0;
    for (i = 0; i < g_fp_n; i++) if (g_fp_site[i][0] == k0 && g_fp_site[i][1] == k1 && g_fp_site[i][2] == k2) { g_fp_cur = i; return; }
    if (g_fp_n < FP_MAX) { g_fp_site[g_fp_n][0] = k0; g_fp_site[g_fp_n][1] = k1; g_fp_site[g_fp_n][2] = k2; g_fp_px[g_fp_n] = 0; g_fp_cur = g_fp_n++; }
}
#define FP_BEGIN() fp_begin()
#define FP_PIX() do { if (g_fp_cur >= 0) g_fp_px[g_fp_cur]++; } while (0)
#else
#define FP_BEGIN() ((void)0)
#define FP_PIX() ((void)0)
#endif   /* pixels covered (what the GPU fills, blended or not) */

int soft_init(int pw, int ph, float logical_w, float logical_h)
{
    free(g_fb);
    g_fb = (float *)calloc((size_t)pw * (size_t)ph * 3u, sizeof(float));
    if (!g_fb) return -1;
    g_pw = pw; g_ph = ph;
    g_sx = (float)pw / logical_w;
    g_sy = (float)ph / logical_h;
    return 0;
}

void soft_shutdown(void)
{
    int i;
    free(g_fb); g_fb = NULL;
    for (i = 0; i < TEX_COUNT_ALL; i++) { free(g_tex[i].rgba); g_tex[i].rgba = NULL; }
}

int soft_write_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    int i, n = g_pw * g_ph;
    if (!f) return -1;
    fprintf(f, "P6\n%d %d\n255\n", g_pw, g_ph);
    for (i = 0; i < n * 3; i++) {
        float v = g_fb[i];
        int b = (int)(v * 255.0f + 0.5f);
        if (b < 0) b = 0;
        if (b > 255) b = 255;
        fputc(b, f);
    }
    fclose(f);
    return 0;
}

static void unpack(uint32_t c, float out[4])
{
    out[0] = (float)((c >> 24) & 255) / 255.0f;
    out[1] = (float)((c >> 16) & 255) / 255.0f;
    out[2] = (float)((c >> 8) & 255) / 255.0f;
    out[3] = (float)(c & 255) / 255.0f;
}

static void sample(const SoftTex *t, float u, float v, float out[4])
{
    float x = u * (float)t->w - 0.5f, y = v * (float)t->h - 0.5f;
    int x0 = (int)floorf(x), y0 = (int)floorf(y), k;
    float fx = x - (float)x0, fy = y - (float)y0;
    int xs[2] = { x0, x0 + 1 }, ys[2] = { y0, y0 + 1 };
    float acc[4] = { 0, 0, 0, 0 };
    for (k = 0; k < 4; k++) {
        int xi = xs[k & 1], yi = ys[k >> 1], c;
        float wgt = ((k & 1) ? fx : 1.0f - fx) * ((k >> 1) ? fy : 1.0f - fy);
        const unsigned char *p;
        if (xi < 0) xi = 0;
        if (xi >= t->w) xi = t->w - 1;
        if (yi < 0) yi = 0;
        if (yi >= t->h) yi = t->h - 1;
        p = t->rgba + ((size_t)yi * (size_t)t->w + (size_t)xi) * 4u;
        for (c = 0; c < 4; c++) acc[c] += wgt * (float)p[c] / 255.0f;
    }
    memcpy(out, acc, sizeof(acc));
}

static float edge(float ax, float ay, float bx, float by, float px, float py)
{
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

/* Tie-break for pixels exactly on an edge: antisymmetric in edge direction,
 * so an edge shared by two triangles is owned by exactly one (like the GPU's
 * top-left rule). Avoids double-blended seams in translucent fans. */
static int owns(float w, float dx, float dy)
{
    if (w > 0.0f) return 1;
    if (w < 0.0f) return 0;
    return dy > 0.0f || (dy == 0.0f && dx < 0.0f);
}

static void raster(const SV *a, const SV *b, const SV *c, int textured)
{
    float minx = fminf(a->x, fminf(b->x, c->x)), maxx = fmaxf(a->x, fmaxf(b->x, c->x));
    float miny = fminf(a->y, fminf(b->y, c->y)), maxy = fmaxf(a->y, fmaxf(b->y, c->y));
    float area = edge(a->x, a->y, b->x, b->y, c->x, c->y);
    int x0, x1, y0, y1, x, y;
    const SoftTex *t = textured ? &g_tex[g_curtex] : NULL;
    if (fabsf(area) < 1e-8f) return;
    if (area < 0.0f) { const SV *tmp = b; b = c; c = tmp; area = -area; }
    if (textured && (!t->rgba)) return;
    x0 = (int)floorf(minx); x1 = (int)ceilf(maxx);
    y0 = (int)floorf(miny); y1 = (int)ceilf(maxy);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_pw - 1) x1 = g_pw - 1;
    if (y1 > g_ph - 1) y1 = g_ph - 1;
    for (y = y0; y <= y1; y++) {
        for (x = x0; x <= x1; x++) {
            float px = (float)x + 0.5f, py = (float)y + 0.5f;
            float e0 = edge(b->x, b->y, c->x, c->y, px, py);
            float e1 = edge(c->x, c->y, a->x, a->y, px, py);
            float e2 = edge(a->x, a->y, b->x, b->y, px, py);
            float w0 = e0 / area, w1 = e1 / area, w2 = e2 / area;
            float col[4], al;
            float *d;
            int k;
            if (!owns(e0, c->x - b->x, c->y - b->y) || !owns(e1, a->x - c->x, a->y - c->y) ||
                !owns(e2, b->x - a->x, b->y - a->y)) continue;
            g_soft_pixel_count++; FP_PIX();
            {   /* 1.5.7: perspective-correct, like the RSX (q = 1 / w) */
                float qa = a->q * w0, qb = b->q * w1, qc = c->q * w2, qs = qa + qb + qc;
                if (qs > 0.0f) { w0 = qa / qs; w1 = qb / qs; w2 = qc / qs; }
            }
            for (k = 0; k < 4; k++) col[k] = a->c[k] * w0 + b->c[k] * w1 + c->c[k] * w2;
            if (t) {
                float tc[4];
                sample(t, a->u * w0 + b->u * w1 + c->u * w2, a->v * w0 + b->v * w1 + c->v * w2, tc);
                for (k = 0; k < 4; k++) col[k] *= tc[k];
            }
            al = col[3];
            if (al <= 0.0f) continue;
            if (al > 1.0f) al = 1.0f;
            d = g_fb + ((size_t)y * (size_t)g_pw + (size_t)x) * 3u;
            for (k = 0; k < 3; k++) d[k] = col[k] * al + d[k] * (1.0f - al);
        }
    }
}

static int g_strip;
void r_tris_begin(void) { g_mode = 0; g_nv = 0; g_strip = 0; FP_BEGIN(); }
void r_strip_begin(void) { g_mode = 0; g_nv = 0; g_strip = 1; FP_BEGIN(); }
void r_vtx(float x, float y, uint32_t rgba)
{
    SV *v = &g_v[g_nv++];
    g_soft_vertex_count++;
    v->x = x * g_sx; v->y = y * g_sy; v->u = v->v = 0.0f; v->q = 1.0f;
    unpack(rgba, v->c);
    if (g_strip) {
        if (g_nv == 3) { raster(&g_v[0], &g_v[1], &g_v[2], 0); g_v[0] = g_v[1]; g_v[1] = g_v[2]; g_nv = 2; }
        return;
    }
    if (g_nv == 3) { raster(&g_v[0], &g_v[1], &g_v[2], 0); g_nv = 0; }
}
void r_tris_end(void) { g_nv = 0; }

void r_quads_begin(int tex) { FP_BEGIN(); g_mode = 1; g_nv = 0; g_curtex = (tex >= 0 && tex < TEX_COUNT_ALL) ? tex : 0; }
void r_qvtx(float x, float y, float u, float v, uint32_t rgba) { r_qvtx_w(x, y, u, v, rgba, 1.0f); }
void r_qvtx_w(float x, float y, float u, float v, uint32_t rgba, float w)
{
    SV *p = &g_v[g_nv++];
    g_soft_vertex_count++;
    p->x = x * g_sx; p->y = y * g_sy; p->u = u; p->v = v; p->q = w > 0.0f ? 1.0f / w : 1.0f;
    unpack(rgba, p->c);
    if (g_nv == 4) {
        raster(&g_v[0], &g_v[1], &g_v[2], 1);
        raster(&g_v[0], &g_v[2], &g_v[3], 1);
        g_nv = 0;
    }
}
void r_quads_end(void) { g_nv = 0; }

int r_texture_upload_alpha(int tex, int w, int h, const unsigned char *alpha)
{
    size_t i, n = (size_t)w * (size_t)h;
    SoftTex *t;
    if (tex < 0 || tex >= TEX_COUNT_FIXED) return -1;
    t = &g_tex[tex];
    free(t->rgba);
    t->rgba = (unsigned char *)malloc(n * 4u);
    if (!t->rgba) return -1;
    t->w = w; t->h = h;
    for (i = 0; i < n; i++) {
        t->rgba[i * 4 + 0] = t->rgba[i * 4 + 1] = t->rgba[i * 4 + 2] = 255;
        t->rgba[i * 4 + 3] = alpha[i];
    }
    return 0;
}

int r_texture_upload_rgba(int tex, int w, int h, const unsigned char *rgba)
{
    size_t n = (size_t)w * (size_t)h * 4u;
    SoftTex *t;
    if (tex < 0 || tex >= TEX_COUNT_FIXED) return -1;
    t = &g_tex[tex];
    free(t->rgba);
    t->rgba = (unsigned char *)malloc(n);
    if (!t->rgba) return -1;
    memcpy(t->rgba, rgba, n);
    t->w = w; t->h = h;
    return 0;
}

uint16_t *r_cover_pixels(int slot)
{
    if (slot < 0 || slot >= R_COVER_SLOTS) return NULL;
    return g_cover_mem[slot];
}

/* A1R5G5B5 -> RGBA copy (the preview has no 16-bit textures) */
void r_cover_define(int slot, int w, int h)
{
    SoftTex *t;
    int i, n = w * h;
    if (slot < 0 || slot >= R_COVER_SLOTS || w <= 0 || h <= 0 || w * h * 2 > R_COVER_SLOT_BYTES) return;
    t = &g_tex[TEX_COVER0 + slot];
    free(t->rgba);
    t->rgba = (unsigned char *)malloc((size_t)n * 4u);
    if (!t->rgba) return;
    t->w = w; t->h = h;
    for (i = 0; i < n; i++) {
        uint16_t p = g_cover_mem[slot][i];
        int r = (p >> 10) & 31, g = (p >> 5) & 31, b = p & 31;
        t->rgba[i * 4 + 0] = (unsigned char)((r << 3) | (r >> 2));
        t->rgba[i * 4 + 1] = (unsigned char)((g << 3) | (g >> 2));
        t->rgba[i * 4 + 2] = (unsigned char)((b << 3) | (b >> 2));
        t->rgba[i * 4 + 3] = (p & 0x8000) ? 255 : 0;
    }
}

uint16_t *r_spine_pixels(int slot)
{
    if (slot < 0 || slot >= R_COVER_SLOTS) return NULL;
    return g_spine_mem[slot];
}

void r_spine_define(int slot, int w, int h)
{
    SoftTex *t;
    int i, n = w * h;
    if (slot < 0 || slot >= R_COVER_SLOTS || w <= 0 || h <= 0 || w * h * 2 > R_SPINE_SLOT_BYTES) return;
    t = &g_tex[TEX_SPINE0 + slot];
    free(t->rgba);
    t->rgba = (unsigned char *)malloc((size_t)n * 4u);
    if (!t->rgba) return;
    t->w = w; t->h = h;
    for (i = 0; i < n; i++) {
        uint16_t p = g_spine_mem[slot][i];
        int r = (p >> 10) & 31, g = (p >> 5) & 31, b = p & 31;
        t->rgba[i * 4 + 0] = (unsigned char)((r << 3) | (r >> 2));
        t->rgba[i * 4 + 1] = (unsigned char)((g << 3) | (g >> 2));
        t->rgba[i * 4 + 2] = (unsigned char)((b << 3) | (b >> 2));
        t->rgba[i * 4 + 3] = (p & 0x8000) ? 255 : 0;
    }
}

int r_texture_update_rgba(int tex, int w, int h, const unsigned char *rgba) { return r_texture_upload_rgba(tex, w, h, rgba); }
int r_texture_update_rgba_rows(int tex, int w, int h, int y0, int y1, const unsigned char *rgba)
{
    (void)y1;
    if (y0 > 0) return 0;              /* the whole picture on the first call */
    return r_texture_upload_rgba(tex, w, h, rgba) == 0 ? 1 : -1;
}
void r_set_blend(int on) { (void)on; }   /* opaque layers look the same either way */

/* 0.9.6: what the RSX's scaled blits make: the frame shrunk by 2, three
 * times (2x2 averages), then two [1 2 1] passes */
int r_snapshot(int slot)
{
    int w = g_pw / 8, h = g_ph / 8, x, y, c, pass, tex = TEX_LIVE0 + slot;
    unsigned char *out, *tmp;
    if (slot < 0 || slot > 1 || w < 4 || h < 4) return -1;
    out = (unsigned char *)malloc((size_t)w * h * 4u);
    tmp = (unsigned char *)malloc((size_t)w * h * 4u);
    if (!out || !tmp) { free(out); free(tmp); return -1; }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            float s[3] = { 0, 0, 0 };
            int dx, dy;
            for (dy = 0; dy < 8; dy++)
                for (dx = 0; dx < 8; dx++) {
                    const float *p = g_fb + ((size_t)(y * 8 + dy) * g_pw + (size_t)(x * 8 + dx)) * 3u;
                    s[0] += p[0]; s[1] += p[1]; s[2] += p[2];
                }
            for (c = 0; c < 3; c++) {
                float v = s[c] / 64.0f * 255.0f;
                out[((size_t)y * w + x) * 4 + c] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5f);
            }
            out[((size_t)y * w + x) * 4 + 3] = 255;
        }
    for (pass = 0; pass < 16; pass++) {    /* x and y [1 2 1], 8 times (1.4.1: FROST_PASSES on the PS3; was twice) */
        int horiz = !(pass & 1);
        memcpy(tmp, out, (size_t)w * h * 4u);
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++)
                for (c = 0; c < 3; c++) {
                    int xa = horiz ? (x > 0 ? x - 1 : 0) : x, xb = horiz ? (x < w - 1 ? x + 1 : x) : x;
                    int ya = horiz ? y : (y > 0 ? y - 1 : 0), yb = horiz ? y : (y < h - 1 ? y + 1 : y);
                    int v = tmp[((size_t)ya * w + xa) * 4 + c] + 2 * tmp[((size_t)y * w + x) * 4 + c] + tmp[((size_t)yb * w + xb) * 4 + c];
                    out[((size_t)y * w + x) * 4 + c] = (unsigned char)((v + 2) / 4);
                }
    }
    {   /* r_texture_upload_rgba refuses ids past TEX_COUNT_FIXED; these are inside */
        int r = r_texture_upload_rgba(tex, w, h, out);
        free(out); free(tmp);
        return r == 0 ? tex : -1;
    }
}

/* 1.3.0: the Web tab's pictures */
int r_web_upload(int tex, int w, int h, const unsigned char *rgba)
{
    size_t n = (size_t)w * (size_t)h * 4u;
    SoftTex *t;
    if (tex < TEX_WEB0 || tex >= TEX_COUNT_ALL || w <= 0 || h <= 0) return -1;
    t = &g_tex[tex];
    free(t->rgba);
    t->rgba = (unsigned char *)malloc(n);
    if (!t->rgba) return -1;
    memcpy(t->rgba, rgba, n);
    t->w = w; t->h = h;
    return 0;
}

#include <string.h>
/* null_render.c - render.h backend that only counts calls (unit tests). */
#include "render.h"

long g_null_vertices, g_null_batches;

void r_tris_begin(void) { g_null_batches++; }
void r_strip_begin(void) { g_null_batches++; }
void r_vtx(float x, float y, uint32_t rgba) { (void)x; (void)y; (void)rgba; g_null_vertices++; }
void r_tris_end(void) { }
static int g_null_stage_mask;   /* which Stage composites were drawn (bit 0: TEX_STAGE, bit 1: TEX_STAGE_B) */
int g_null_tex_used[TEX_COUNT_ALL];
void r_quads_begin(int tex)
{
    if (tex >= 0 && tex < TEX_COUNT_ALL) g_null_tex_used[tex]++;   /* 0.9.5: which textures a frame drew */
    g_null_batches++;
    if (tex == TEX_STAGE) g_null_stage_mask |= 1;
    if (tex == TEX_STAGE_B) g_null_stage_mask |= 2;
}
int g_null_bound_mask_stage(void) { int m = g_null_stage_mask; g_null_stage_mask = 0; return m; }
void r_qvtx(float x, float y, float u, float v, uint32_t rgba) { (void)x; (void)y; (void)u; (void)v; (void)rgba; g_null_vertices++; }
int g_null_wverts;   /* 1.5.7: vertices given a depth */
void r_qvtx_w(float x, float y, float u, float v, uint32_t rgba, float w) { (void)w; if (w != 1.0f) g_null_wverts++; r_qvtx(x, y, u, v, rgba); }
void r_quads_end(void) { }
int r_texture_upload_alpha(int tex, int w, int h, const unsigned char *alpha) { (void)tex; (void)w; (void)h; (void)alpha; return 0; }
int r_texture_upload_rgba(int tex, int w, int h, const unsigned char *rgba) { (void)tex; (void)w; (void)h; (void)rgba; return 0; }

static uint16_t g_null_cover[R_COVER_SLOTS][R_COVER_SLOT_BYTES / 2];
int g_null_cover_defined[R_COVER_SLOTS];
uint16_t *r_cover_pixels(int slot) { return (slot >= 0 && slot < R_COVER_SLOTS) ? g_null_cover[slot] : 0; }
void r_cover_define(int slot, int w, int h) { if (slot >= 0 && slot < R_COVER_SLOTS && w > 0 && h > 0) g_null_cover_defined[slot]++; }
static uint16_t g_null_spine[R_COVER_SLOTS][R_SPINE_SLOT_BYTES / 2];
int g_null_spine_defined[R_COVER_SLOTS];
uint16_t *r_spine_pixels(int slot) { return (slot >= 0 && slot < R_COVER_SLOTS) ? g_null_spine[slot] : 0; }
void r_spine_define(int slot, int w, int h) { if (slot >= 0 && slot < R_COVER_SLOTS && w > 0 && h > 0) g_null_spine_defined[slot]++; }
int g_null_blend_off;
int g_null_updates, g_null_update_tex, g_null_update_w, g_null_update_h;
unsigned char g_null_update_px[4];
int r_texture_update_rgba(int tex, int w, int h, const unsigned char *rgba)
{
    g_null_updates++; g_null_update_tex = tex; g_null_update_w = w; g_null_update_h = h;
    memcpy(g_null_update_px, rgba, 4);
    return 0;
}
int g_null_row_updates;
int r_texture_update_rgba_rows(int tex, int w, int h, int y0, int y1, const unsigned char *rgba)
{
    g_null_row_updates++;
    if (y1 >= h) return r_texture_update_rgba(tex, w, h, rgba) == 0 ? 0 : -1;   /* counted as one update when it ends */
    (void)y0;
    return 0;
}
void r_set_blend(int on) { if (!on) g_null_blend_off++; }
int g_null_snapshots, g_null_snapshot_fail;   /* 0.9.6 */
int r_snapshot(int slot)
{
    if (g_null_snapshot_fail || slot < 0 || slot > 1) return -1;
    g_null_snapshots++;
    return TEX_LIVE0 + slot;
}
int g_null_web_uploads;   /* 1.3.0 */
int r_web_upload(int tex, int w, int h, const unsigned char *rgba)
{
    (void)rgba;
    if (tex < TEX_WEB0 || tex >= TEX_COUNT_ALL || w <= 0 || h <= 0) return -1;
    if (tex >= TEX_BGT0 && (w > R_BGT_SLOT_W || h > R_BGT_SLOT_H)) return -1;
    g_null_web_uploads++;
    return 0;
}

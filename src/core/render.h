/* render.h - minimal primitive backend. Implemented by:
 *   src/ps3/render_tiny3d.c        (Tiny3D on PS3)
 *   tools/preview/render_soft.c    (software rasterizer for host PNG previews)
 * All coordinates are LOGICAL screen units (see Screen in layout.h).
 * Colors are 0xRRGGBBAA. */
#ifndef SF_RENDER_H
#define SF_RENDER_H

#include <stdint.h>

enum {
    TEX_FONT_MAIN = 0, TEX_FONT_BIG = 1, TEX_ICONS = 2,
    TEX_TAB_PS1 = 3, TEX_TAB_PS2 = 4, TEX_TAB_PS3 = 5,   /* optional user tab images */
    TEX_BLOB = 6,   /* generated: soft radial falloff (glows, background shapes) */
    TEX_DISC = 7,   /* generated: anti-aliased disc (9-slice rounded rectangles) */
    TEX_SLOT8 = 8,  /* free */
    TEX_CASE_PS1 = 9, TEX_CASE_PS2 = 10, TEX_CASE_PS3 = 11,   /* optional case images (the user's) */
    TEX_BG_IMAGE = 12,   /* the user's background picture (one at a time, 1280x720) */
    TEX_STAGE = 13, TEX_STAGE_SHAPES = 14,   /* built-in Stage background (brightness) + its floating shapes */
    TEX_STAGE_HI = 15,                        /* Stage's white-hot cores */
    TEX_STAGE_FX = 16,                        /* Stage's ribbons, flare and stars (brightness) */
    TEX_STAGE_RIB = 17,                       /* Stage's light ribbons */
    TEX_STAGE_GLOW = 18,                      /* Stage's glow halos */
    TEX_STAGE_B = 19, TEX_STAGE_RIB_B = 20,   /* 0.8.5: the Stage composites in the new colour while they crossfade */
    TEX_STAGE_BLUR = 21,                      /* 0.8.5: a small, blurred copy of the Stage (frosted panels) */
    TEX_BG_BLUR = 22,                         /* 0.8.5: a small, blurred copy of the user's picture */
    TEX_STAGE_BLUR_B = 23,                    /* 0.9.5: the blurred copy in the new colour, while they crossfade */
    TEX_LIVE0 = 24, TEX_LIVE1 = 25,           /* 0.9.6: r_snapshot: what is on screen, small and blurred */
    TEX_PKGI = 26,                            /* 1.3.0: PKGi's icon (the PKGi tab) */
    /* 1.5.0: the 9-slice disc in more sizes (TEX_DISC is the 128 one) and a
     * thin ring for glass rims, so a corner is drawn from a texture about its
     * own size on screen (sharp edges at every size) */
    TEX_DISC32 = 27, TEX_DISC64 = 28, TEX_DISC256 = 29,
    TEX_RING32 = 30, TEX_RING64 = 31, TEX_RING128 = 32, TEX_RING256 = 33,
    TEX_SPINES = 34,                          /* 1.5.1: the 3D cases' sides (spines.c) */
    TEX_DS3 = 35,                             /* 1.5.1: the Controls page's DualShock 3 (ds3.c) */
    TEX_COUNT_FIXED = 36
};

/* Cover art: R_COVER_SLOTS textures TEX_COVER0 + slot, one per cover cache
 * slot, each R_COVER_SLOT_BYTES of A1R5G5B5 pixels (16-bit, top bit = opaque,
 * native byte order) allocated once by the backend. The cover worker thread
 * writes a slot's pixels only while that slot is not being drawn. */
#define R_COVER_SLOTS       64
#define R_COVER_MAX_W       512     /* 1.3.0: was 384x448 (HD covers) */
#define R_COVER_MAX_H       640
#define R_COVER_SLOT_BYTES  (R_COVER_MAX_W * R_COVER_MAX_H * 2)
#define TEX_COVER0          TEX_COUNT_FIXED
/* 1.3.0: the Web tab's pictures: R_WEB_SLOTS small ones (thumbnails, a page's
 * pictures) and one big one (the picture viewer), 32-bit, filled with
 * r_web_upload on the main thread */
#define R_WEB_SLOTS         24
#define R_WEB_SLOT_W        384
#define R_WEB_SLOT_H        384
#define R_WEB_VIEW_W        1280
#define R_WEB_VIEW_H        720
#define TEX_WEB0            (TEX_COVER0 + R_COVER_SLOTS)
#define TEX_WEB_VIEW        (TEX_WEB0 + R_WEB_SLOTS)
/* 1.4.0: the Background carousel's thumbnails (bgthumb.c), also filled with
 * r_web_upload (32-bit, main thread) */
#define R_BGT_SLOTS         16
#define R_BGT_SLOT_W        192
#define R_BGT_SLOT_H        108
#define TEX_BGT0            (TEX_WEB_VIEW + 1)
/* 1.5.4: a game's own spine (cut from its full cover scan) beside its cover:
 * one per cover slot (TEX_SPINE0 + slot), 16-bit like the covers */
#define R_SPINE_W           64
#define R_SPINE_H           768
#define R_SPINE_SLOT_BYTES  (R_SPINE_W * R_SPINE_H * 2)
#define TEX_SPINE0          (TEX_BGT0 + R_BGT_SLOTS)
#define TEX_COUNT_ALL       (TEX_SPINE0 + R_COVER_SLOTS)

/* Untextured, per-vertex colored triangles. Emit vertices in groups of 3. */
void r_tris_begin(void);
void r_vtx(float x, float y, uint32_t rgba);
void r_tris_end(void);
/* 0.9.1: a triangle strip (vertices with r_vtx, closed with r_tris_end): each
 * vertex after the second makes a triangle with the two before it */
void r_strip_begin(void);

/* Textured quads (texture is white RGB + alpha; vertex color modulates).
 * Emit vertices in groups of 4: TL, TR, BR, BL. */
void r_quads_begin(int tex);
void r_qvtx(float x, float y, float u, float v, uint32_t rgba);
/* 1.5.7: the same with the vertex's depth w (1 / its perspective scale, any
 * common factor): the texture follows the true perspective across the
 * polygon, not the screen's straight lines (a turned case's cover bent where
 * the quad's two triangles met). w = 1: r_qvtx */
void r_qvtx_w(float x, float y, float u, float v, uint32_t rgba, float w);
void r_quads_end(void);

/* Upload an alpha-only atlas as a white texture into texture slot `tex`.
 * Returns 0 on success. */
int r_texture_upload_alpha(int tex, int w, int h, const unsigned char *alpha);
/* Upload an RGBA (byte order R,G,B,A) image into texture slot `tex`. */
int r_texture_upload_rgba(int tex, int w, int h, const unsigned char *rgba);
/* Replace a texture's pixels (in place when the size is the same; used when
 * the Stage composite is redone for another UI color). */
int r_texture_update_rgba(int tex, int w, int h, const unsigned char *rgba);
/* 0.8.9: rows y0..y1 of the same w x h picture (rgba is all of it), so a big
 * update can be spread over frames. 0 = done, 1 = it had to make the texture
 * and wrote the whole picture, -1 = no memory. */
int r_texture_update_rgba_rows(int tex, int w, int h, int y0, int y1, const unsigned char *rgba);
/* Blending on (default) / off for the next batches: an opaque full-screen
 * layer drawn without blending costs the RSX much less. */
void r_set_blend(int on);
/* 0.9.6: frosted glass. Copies what has been drawn so far this frame into
 * texture TEX_LIVE0 + slot (slot 0 or 1), shrunk and blurred, covering the
 * whole screen (u = x / width, v = y / height). Returns that texture, or -1
 * when the backend can't (the caller draws its old frost instead). */
int r_snapshot(int slot);

/* 1.3.0: RGBA (R,G,B,A bytes) into TEX_WEB0 + n (w, h up to R_WEB_SLOT_W/H) or
 * TEX_WEB_VIEW (up to R_WEB_VIEW_W/H). 0 = done. */
int r_web_upload(int tex, int w, int h, const unsigned char *rgba);

/* Pixel memory of cover slot `slot` (R_COVER_SLOT_BYTES), NULL if the backend
 * has none. Width*2 must be a multiple of 64 bytes (RSX pitch). */
uint16_t *r_cover_pixels(int slot);
/* Main thread: texture TEX_COVER0 + slot now holds a w x h image. */
void r_cover_define(int slot, int w, int h);
/* 1.5.4: the same for the slot's spine (R_SPINE_SLOT_BYTES, TEX_SPINE0 + slot);
 * NULL when the backend has no memory for spines */
uint16_t *r_spine_pixels(int slot);
void r_spine_define(int slot, int w, int h);

#endif

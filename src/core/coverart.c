/* coverart.c - find, decode, fit, cache and stream cover art (coverart.h). */
#include "coverart.h"
#include "layout.h"
#include "log.h"
#include "render.h"
#include "title.h"
#include "util.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef char sf_static_slots[(R_COVER_SLOTS >= CC_MAX_SLOTS) ? 1 : -1];

#define MM_STD   "/dev_hdd0/game/BLES80608/USRDIR"      /* multiMAN */
#define MM_STL   "/dev_hdd0/tmp/game_repo/main"          /* stealthMAN */
#define MM_SSTL  "/dev_hdd0/game/NPEA00374/USRDIR"      /* multiMAN SingStar stealth */
#define WMTMP    "/dev_hdd0/tmp/wmtmp"

enum {
    F_RETRO_STD, F_RETRO_STL, F_RETRO_SSTL,
    F_COV_STD, F_COV_STL, F_COV_SSTL, F_COV_GAMES, F_COV_GAMEZ,
    F_WMTMP_COV, F_WMTMP, F_SF_DL, F_COUNT
};

static const char *const k_folders[F_COUNT] = {
    MM_STD "/covers_retro/psx", MM_STL "/covers_retro/psx", MM_SSTL "/covers_retro/psx",
    MM_STD "/covers", MM_STL "/covers", MM_SSTL "/covers",
    "/dev_hdd0/GAMES/covers", "/dev_hdd0/GAMEZ/covers",
    WMTMP "/covers", WMTMP, COVER_DL_DIR,
};

static const char *const k_exts[] = { ".JPG", ".PNG", ".jpg", ".png" };
static const char *const k_plat_dir[PLAT_COUNT] = { "ps1", "ps2", "ps3" };

#define CVR_HEADER 16
#define CVR_VERSION 6     /* 4: release year in the header (fix 10); 5: more years (fix 29); 6: HD slots (1.3.0) */

int cover_folder_count(void) { return F_COUNT; }
const char *cover_folder(int i) { return (i >= 0 && i < F_COUNT) ? k_folders[i] : ""; }

/* ------------------------------------------------------------------ */
/* Geometry                                                            */

void cover_tex_size(int plat, int *w, int *h)
{
    switch (plat) {
    case PLAT_PS1: *w = 512; *h = 512; break;   /* square jewel case (1.3.0: HD, was 384) */
    case PLAT_PS2: *w = 448; *h = 628; break;   /* tall DVD case (1.3.0: was 320x448) */
    default:       *w = 512; *h = 600; break;   /* Blu-ray case (1.3.0: was 384x448) */
    }
}

float cover_art_aspect(int plat)
{
    return layout_window_aspect(plat);
}

/* ------------------------------------------------------------------ */
/* Candidates                                                          */

static int strip_one_ext(char *s)
{
    static const char *const exts[] = { ".iso", ".bin", ".cue", ".img", ".mdf", ".enc", ".dec", ".chd", ".pbp" };
    size_t n = strlen(s), k = n;
    int i;
    {   /* webMAN's NTFS pointer files: "Name.ntfs[PS3ISO]" (cover: Name.PNG next to it) */
        char *t = strstr(s, ".ntfs[");
        if (t && n > 0 && s[n - 1] == ']' && t > s) { *t = '\0'; return 1; }
    }
    while (k > 0 && sf_isdigit(s[k - 1])) k--;
    if (k < n && k > 0 && s[k - 1] == '.') {          /* ".iso.0" split part */
        char *dot = s + k - 1;
        *dot = '\0';
        for (i = 0; i < SF_ARRAY_LEN(exts); i++) if (sf_ends_with_i(s, exts[i])) return 1;
        *dot = '.';
        return 0;
    }
    for (i = 0; i < SF_ARRAY_LEN(exts); i++) {
        size_t le = strlen(exts[i]);
        if (n > le && sf_ends_with_i(s, exts[i])) { s[n - le] = '\0'; return 1; }
    }
    return 0;
}

static int add(CoverCand *out, int n, int max, const char *a, const char *b, const char *c)
{
    char tmp[COVER_PATH_MAX];
    if (n >= max) return n;
    sf_strlcpy(tmp, a, sizeof(tmp));
    if (b) sf_strlcat(tmp, b, sizeof(tmp));
    if (c) sf_strlcat(tmp, c, sizeof(tmp));
    if (strlen(tmp) + 5 >= COVER_PATH_MAX) return n;    /* room for ".JPG" */
    sf_strlcpy(out[n].base, tmp, COVER_PATH_MAX);
    return n + 1;
}

int cover_candidates(int plat, const char *game_path, int is_dir, const char *id,
                     const unsigned char *dir_ok, CoverCand *out, int max)
{
    char stem[COVER_PATH_MAX], name[COVER_PATH_MAX], folder[COVER_PATH_MAX];
    const char *slash;
    int n = 0, i;
#define OK(f) (!dir_ok || dir_ok[f])
    if (!game_path || !game_path[0]) return 0;
    slash = strrchr(game_path, '/');
    sf_strlcpy(name, slash ? slash + 1 : game_path, sizeof(name));
    sf_strlcpy(folder, game_path, sizeof(folder));
    if (slash) folder[slash - game_path] = '\0'; else folder[0] = '\0';
    while (strip_one_ext(name)) { }

    /* an NTFS game (webMAN's pointer file in wmtmp): the "<name>.PNG" beside it
     * is mostly the game's ICON0 (a small wide XMB icon), so real covers by
     * title ID come first */
    if (strstr(game_path, ".ntfs[") && id && id[0]) {
        for (i = F_COV_STD; i <= F_WMTMP_COV; i++)
            if (OK(i)) n = add(out, n, max, k_folders[i], "/", id);
        n = add(out, n, max, COVER_DL_DIR, "/", id);
        if (plat == PLAT_PS1) {
            char rid[24];
            snprintf(rid, sizeof(rid), "%.4s_%.3s.%.2s_COV", id, id + 4, id + 7);
            for (i = F_RETRO_STD; i <= F_RETRO_SSTL; i++)
                if (OK(i)) n = add(out, n, max, k_folders[i], "/", rid);
        }
    }
    if (!is_dir) {
        sf_strlcpy(stem, game_path, sizeof(stem));
        while (strip_one_ext(stem)) { }
        n = add(out, n, max, stem, NULL, NULL);                       /* 1. next to the game */
    }
    /* 1.3.0: downloaded covers (HD since 1.3.0) before webMAN's temp pictures,
     * which are mostly the games' small wide XMB icons */
    if (id && id[0] && !strstr(game_path, ".ntfs[")) n = add(out, n, max, COVER_DL_DIR, "/", id);
    if (OK(F_WMTMP)) n = add(out, n, max, WMTMP "/", name, NULL);     /* 2. webMAN temp */
    if (id && id[0] && !strstr(game_path, ".ntfs[")) {
        /* 1.2: downloaded covers before the packs: Download Missing Covers
         * also replaces multiMAN's small (192x276, some tinted) retro covers */
        if (plat == PLAT_PS1 || plat == PLAT_PS2) {                   /* 3. retro packs */
            char rid[24];
            snprintf(rid, sizeof(rid), "%.4s_%.3s.%.2s_COV", id, id + 4, id + 7);
            for (i = F_RETRO_STD; i <= F_RETRO_SSTL; i++)
                if (OK(i)) n = add(out, n, max, k_folders[i], "/", rid);
        }
        for (i = F_COV_STD; i <= F_WMTMP_COV; i++)                    /* 4.-5. by ID */
            if (OK(i)) n = add(out, n, max, k_folders[i], "/", id);
        if (!is_dir && folder[0]) n = add(out, n, max, folder, "/", id);   /* 6. game folder */
    }
#undef OK
    return n;
}

void cover_cache_stem(const char *cache_dir, int plat, const char *game_path, uint64_t size, char *out, size_t cap)
{
    uint64_t h = 1469598103934665603ULL;
    const unsigned char *p;
    int i;
    for (p = (const unsigned char *)game_path; *p; p++) { h ^= *p; h *= 1099511628211ULL; }
    for (i = 0; i < 8; i++) { h ^= (size >> (i * 8)) & 0xFF; h *= 1099511628211ULL; }
    if (plat < 0 || plat >= PLAT_COUNT) plat = PLAT_PS3;
    snprintf(out, cap, "%s/%s/%08x%08x", cache_dir ? cache_dir : "", k_plat_dir[plat],
             (unsigned)(h >> 32), (unsigned)(h & 0xFFFFFFFFu));
}

/* ------------------------------------------------------------------ */
/* Image processing                                                    */

#define BG_R 20.0f
#define BG_G 20.0f
#define BG_B 22.0f

static const unsigned char k_bayer[4][4] = {
    {  0,  8,  2, 10 }, { 12,  4, 14,  6 }, {  3, 11,  1,  9 }, { 15,  7, 13,  5 }
};

typedef struct { int i0, n; float w[64]; } Taps;   /* kernel taps for one output sample */

/* Tent filter: radius = max(1, scale) source pixels (smooth when shrinking,
 * bilinear when enlarging). Taps outside [0, len) are clamped (crop mode)
 * or marked with negative index -1 (fit mode: backdrop). */
static void make_taps(float c, float scale, Taps *t)
{
    float r = scale > 1.0f ? scale : 1.0f, sum = 0.0f;
    int i, a, b;
    if (r > 31.0f) r = 31.0f;
    a = (int)ceilf(c - r);
    b = (int)floorf(c + r);
    if (b - a + 1 > 64) b = a + 63;
    t->i0 = a;
    t->n = b - a + 1;
    for (i = 0; i < t->n; i++) {
        float d = sf_absf((float)(a + i) - c) / r, w = 1.0f - d;
        if (w < 0.0f) w = 0.0f;
        t->w[i] = w;
        sum += w;
    }
    if (sum <= 0.0f) { t->n = 1; t->i0 = (int)floorf(c + 0.5f); t->w[0] = 1.0f; return; }
    for (i = 0; i < t->n; i++) t->w[i] /= sum;
}

void cover_process(const uint8_t *rgba, int w, int h, float aspect, uint16_t *dst, int tw, int th)
{
    float cx, cy, cw, ch, sx, sy, src_aspect, ratio;
    int fit, x, y, row0, row1, nrows;
    float *tmp;
    if (!rgba || w <= 0 || h <= 0 || tw <= 0 || th <= 0) return;
    src_aspect = (float)w / (float)h;
    ratio = src_aspect > aspect ? src_aspect / aspect : aspect / src_aspect;
    /* never cut anything off: a cover close to the case shape is stretched
     * slightly to fill it (as ManaGunZ does); something very different (a
     * wide banner) is shown whole on the dark backdrop */
    fit = ratio > COVER_STRETCH_MAX;
    if (!fit) { cw = (float)w; ch = (float)h; }
    else if (src_aspect > aspect) { cw = (float)w; ch = cw / aspect; }
    else { ch = (float)h; cw = ch * aspect; }
    cx = ((float)w - cw) * 0.5f;
    cy = ((float)h - ch) * 0.5f;
    sx = cw / (float)tw;
    sy = ch / (float)th;

    /* source rows the vertical filter can touch */
    {
        float ry = sy > 1.0f ? sy : 1.0f;
        row0 = (int)floorf(cy - ry - 1.0f);
        row1 = (int)ceilf(cy + ch + ry + 1.0f);
        if (row0 < 0) row0 = 0;
        if (row1 > h) row1 = h;
    }
    nrows = row1 - row0;
    if (nrows <= 0) return;
    tmp = (float *)malloc((size_t)nrows * (size_t)tw * 3u * sizeof(float));
    if (!tmp) {
        for (x = 0; x < tw * th; x++) dst[x] = 0x8000u | (2u << 10) | (2u << 5) | 2u;
        return;
    }
    /* horizontal pass: composite over the backdrop, filter to tw columns */
    for (x = 0; x < tw; x++) {
        Taps t;
        int k;
        make_taps(cx + ((float)x + 0.5f) * sx - 0.5f, sx, &t);
        for (y = row0; y < row1; y++) {
            const uint8_t *row = rgba + (size_t)y * (size_t)w * 4u;
            float r = 0.0f, g = 0.0f, b = 0.0f;
            float *o = tmp + ((size_t)(y - row0) * (size_t)tw + (size_t)x) * 3u;
            for (k = 0; k < t.n; k++) {
                int i = t.i0 + k;
                float wt = t.w[k];
                if (i < 0 || i >= w) {
                    if (fit) { r += wt * BG_R; g += wt * BG_G; b += wt * BG_B; continue; }
                    i = i < 0 ? 0 : w - 1;
                }
                {
                    const uint8_t *p = row + (size_t)i * 4u;
                    float a = (float)p[3] / 255.0f;
                    r += wt * ((float)p[0] * a + BG_R * (1.0f - a));
                    g += wt * ((float)p[1] * a + BG_G * (1.0f - a));
                    b += wt * ((float)p[2] * a + BG_B * (1.0f - a));
                }
            }
            o[0] = r; o[1] = g; o[2] = b;
        }
    }
    /* vertical pass + dither to A1R5G5B5 */
    for (y = 0; y < th; y++) {
        Taps t;
        make_taps(cy + ((float)y + 0.5f) * sy - 0.5f, sy, &t);
        for (x = 0; x < tw; x++) {
            float c[3] = { 0.0f, 0.0f, 0.0f };
            int k, ch_i, q[3];
            float d = ((float)k_bayer[y & 3][x & 3] + 0.5f) / 16.0f;   /* ordered dither, mean 0.5 */
            for (k = 0; k < t.n; k++) {
                int i = t.i0 + k;
                const float *p;
                if (i < 0 || i >= h) {
                    if (fit) { c[0] += t.w[k] * BG_R; c[1] += t.w[k] * BG_G; c[2] += t.w[k] * BG_B; continue; }
                    i = i < 0 ? 0 : h - 1;
                }
                if (i < row0) i = row0;
                if (i >= row1) i = row1 - 1;
                p = tmp + ((size_t)(i - row0) * (size_t)tw + (size_t)x) * 3u;
                c[0] += t.w[k] * p[0]; c[1] += t.w[k] * p[1]; c[2] += t.w[k] * p[2];
            }
            for (ch_i = 0; ch_i < 3; ch_i++) {
                int v = (int)floorf(c[ch_i] * (31.0f / 255.0f) + d);
                q[ch_i] = v < 0 ? 0 : (v > 31 ? 31 : v);
            }
            dst[(size_t)y * (size_t)tw + (size_t)x] = (uint16_t)(0x8000u | ((unsigned)q[0] << 10) | ((unsigned)q[1] << 5) | (unsigned)q[2]);
        }
    }
    free(tmp);
}

/* ------------------------------------------------------------------ */
/* Loader: main thread side                                            */

static void lock(CoverLoader *L)
{
    int spins = 0;
    while (__sync_lock_test_and_set(&L->lock, 1)) {
        if (++spins > 2000) { spins = 0; if (L->io.sleep_ms) L->io.sleep_ms(L->io.ctx, 0); }
    }
}

static void unlock(CoverLoader *L) { __sync_lock_release(&L->lock); }

void cover_loader_init(CoverLoader *L, const CoverIO *io)
{
    memset(L, 0, sizeof(*L));
    L->io = *io;
    L->focus_tab = -1;
}

void cover_request(CoverLoader *L, int slot, int plat, int tab, int index, const char *path,
                   int is_dir, uint64_t size, const char *id)
{
    cover_request_kind(L, slot, plat, plat, tab, index, path, is_dir, size, id);
}

void cover_request_kind(CoverLoader *L, int slot, int plat, int kind, int tab, int index, const char *path,
                        int is_dir, uint64_t size, const char *id)
{
    CoverJob *j;
    if (slot < 0 || slot >= CC_MAX_SLOTS) return;
    lock(L);
    j = &L->job[slot];
    j->plat = plat;
    j->kind = kind >= 0 && kind < PLAT_COUNT ? kind : plat;
    j->tab = tab;
    j->index = index;
    j->is_dir = is_dir;
    j->size = size;
    sf_strlcpy(j->path, path ? path : "", sizeof(j->path));
    sf_strlcpy(j->id, id ? id : "", sizeof(j->id));
    j->req_gen++;
    unlock(L);
}

uint32_t cover_edge_color(const uint16_t *px, int w, int h)
{
    unsigned r = 0, g = 0, b = 0, n = 0;
    int x, y, xe = w * 6 / 100;
    if (!px || w <= 0 || h <= 0) return 0;
    if (xe < 1) xe = 1;
    for (y = 0; y < h; y += 3)
        for (x = 0; x < xe; x++) {
            uint16_t p = px[(size_t)y * (size_t)w + (size_t)x];
            if (!(p & 0x8000u)) continue;               /* see-through */
            r += (p >> 10) & 31u; g += (p >> 5) & 31u; b += p & 31u; n++;
        }
    if (!n) return 0;
    r = r * 255u / (31u * n); g = g * 255u / (31u * n); b = b * 255u / (31u * n);
    return (r << 24) | (g << 16) | (b << 8) | 0xFFu;
}

void cover_cancel_all(CoverLoader *L)
{
    int i;
    lock(L);
    for (i = 0; i < CC_MAX_SLOTS; i++) L->job[i].done_gen = L->job[i].req_gen;
    unlock(L);
}

void cover_set_focus(CoverLoader *L, int tab, int index)
{
    L->focus_tab = tab;
    L->focus_index = index;
}

void cover_poll(CoverLoader *L, CoverCache *cc)
{
    int i;
    lock(L);
    for (i = 0; i < cc->budget && i < CC_MAX_SLOTS; i++) {
        CoverJob *j = &L->job[i];
        if (cc->slot[i].state != CC_LOADING || j->done_gen != j->req_gen) continue;
        if (L->on_result) L->on_result(L->on_result_user, j->tab, j->index, j->done_year);
        if (j->done_ok && L->on_spine && j->done_spine) L->on_spine(L->on_result_user, j->tab, j->index, j->done_spine);   /* 1.5.3 */
        if (j->done_ok) {
            r_cover_define(i, j->w, j->h);
            cc_mark(cc, i, TEX_COVER0 + i);
            if (j->done_spine_tex) {                       /* 1.5.4: its own printed spine */
                r_spine_define(i, R_SPINE_W, R_SPINE_H);
                cc->slot[i].spine_tex = TEX_SPINE0 + i;
            }
        } else {
            cc_mark(cc, i, -1);
        }
    }
    unlock(L);
}

void cover_wipe_cache(CoverLoader *L) { L->wipe = 1; }

void cover_loader_stop(CoverLoader *L)
{
    int waited = 0;
    L->quit = 1;
    while (L->running && waited < 2000) {
        if (L->io.sleep_ms) L->io.sleep_ms(L->io.ctx, 10);
        waited += 10;
    }
    if (!L->running) {          /* never free under a still-running worker */
        free(L->scratch);
        L->scratch = NULL;
    }
}

/* ------------------------------------------------------------------ */
/* Worker                                                              */

static void probe(CoverLoader *L)
{
    int i;
    for (i = 0; i < F_COUNT; i++) L->dir_ok[i] = L->io.is_dir ? (unsigned char)(L->io.is_dir(L->io.ctx, k_folders[i]) != 0) : 1;
    L->probed = 1;
    {
        int n = 0;
        for (i = 0; i < F_COUNT; i++) if (L->dir_ok[i]) n++;
        log_printf("covers: %d of %d cover folders found", n, F_COUNT);
        for (i = 0; i < F_COUNT; i++) if (L->dir_ok[i]) log_printf("covers:   %s", k_folders[i]);
    }
}

static void wipe(CoverLoader *L)
{
    int p, removed = 0;
    FsEntry *ent;
    if (!L->io.cache_dir || !L->io.list || !L->io.remove) return;
    ent = (FsEntry *)malloc(sizeof(FsEntry) * 256);
    if (!ent) return;
    for (p = 0; p < PLAT_COUNT; p++) {
        char dir[COVER_PATH_MAX], f[COVER_PATH_MAX + FS_NAME_MAX + 2];
        int rounds;
        snprintf(dir, sizeof(dir), "%s/%s", L->io.cache_dir, k_plat_dir[p]);
        for (rounds = 0; rounds < 64; rounds++) {   /* 256 per listing, up to 16k files */
            int n = L->io.list(L->io.ctx, dir, ent, 256), i, got = 0;
            if (n <= 0) break;
            for (i = 0; i < n; i++) {
                if (ent[i].is_dir || ent[i].name[0] == '.') continue;
                /* 0.9.3: only the "no cover" markers: made covers are kept (a rescan
                 * deleted them all, and covers whose source folder is gone were lost) */
                if (!sf_ends_with_i(ent[i].name, ".none")) continue;
                snprintf(f, sizeof(f), "%s/%s", dir, ent[i].name);
                if (L->io.remove(L->io.ctx, f) == 0) { removed++; got++; }
            }
            if (!got) break;
        }
    }
    free(ent);
    log_printf("covers: looking again for games without a cover (%d markers cleared)", removed);
}

static int read_cache(CoverLoader *L, const char *cvr, int tw, int th, int *year)
{
    unsigned char h[CVR_HEADER];
    uint16_t bom;
    uint32_t n = (uint32_t)tw * (uint32_t)th * 2u;
    if (!L->io.read_at || L->io.read_at(L->io.ctx, cvr, 0, h, CVR_HEADER) != CVR_HEADER) return 0;
    memcpy(&bom, h + 10, 2);
    if (memcmp(h, "SFCV", 4) != 0 || h[4] != CVR_VERSION || bom != 0xFEFF) return 0;
    if (((h[6] << 8) | h[7]) != tw || ((h[8] << 8) | h[9]) != th) return 0;
    *year = 0;                     /* years in older caches are not shown */
    return L->io.read_at(L->io.ctx, cvr, CVR_HEADER, L->scratch, n) == (int)n;
}

static void write_cache(CoverLoader *L, const char *cvr, int plat, int tw, int th, int year)
{
    unsigned char h[CVR_HEADER];
    uint16_t bom = 0xFEFF;
    memset(h, 0, sizeof(h));
    memcpy(h, "SFCV", 4);
    h[4] = CVR_VERSION;
    h[5] = (unsigned char)plat;
    h[6] = (unsigned char)(tw >> 8); h[7] = (unsigned char)tw;
    h[8] = (unsigned char)(th >> 8); h[9] = (unsigned char)th;
    memcpy(h + 10, &bom, 2);
    h[12] = (unsigned char)(year >> 8); h[13] = (unsigned char)year;
    if (L->io.write_file(L->io.ctx, cvr, h, CVR_HEADER, L->scratch, (uint32_t)tw * (uint32_t)th * 2u) != 0)
        log_printf("covers: could not write %s", cvr);
}

static void ensure_cache_dirs(CoverLoader *L, int plat)
{
    char d[COVER_PATH_MAX];
    if (!L->io.mkdir || !L->io.cache_dir) return;
    L->io.mkdir(L->io.ctx, L->io.cache_dir);
    snprintf(d, sizeof(d), "%s/%s", L->io.cache_dir, k_plat_dir[plat]);
    L->io.mkdir(L->io.ctx, d);
}

/* PNG: refuse oversized images from the header, before the decoder
 * allocates width*height*4 bytes for them. 1 = fine to decode. */
static int png_size_ok(CoverLoader *L, const char *path)
{
    unsigned char h[24];
    uint32_t w, hh;
    if (!sf_ends_with_i(path, ".png") || !L->io.read_at) return 1;
    if (L->io.read_at(L->io.ctx, path, 0, h, 24) != 24) return 1;     /* let the decoder report it */
    if (memcmp(h, "\x89PNG\r\n\x1a\n", 8) != 0 || memcmp(h + 12, "IHDR", 4) != 0) return 1;
    w = ((uint32_t)h[16] << 24) | ((uint32_t)h[17] << 16) | ((uint32_t)h[18] << 8) | h[19];
    hh = ((uint32_t)h[20] << 24) | ((uint32_t)h[21] << 16) | ((uint32_t)h[22] << 8) | h[23];
    if (w > COVER_SRC_MAX_DIM || hh > COVER_SRC_MAX_DIM) {
        log_printf("covers: %s is %ux%u, skipped (max %d)", path, (unsigned)w, (unsigned)hh, COVER_SRC_MAX_DIM);
        return 0;
    }
    return 1;
}

/* Returns 1 with pixels in L->scratch. *src describes where they came from. */
/* 1.2.4: an installed game (/dev_hdd0/game/<ID>) with no cover anywhere shows
 * its own XMB icon (ICON0.PNG, wide: drawn whole on the backdrop) instead of
 * a blank case. Never cached as a cover, so Download Missing Covers still
 * looks for a real one. 1 = drawn into L->scratch. */
static int load_icon0(CoverLoader *L, const CoverJob *j, int tw, int th, char *src, size_t src_cap)
{
    char f[COVER_PATH_MAX + 16];
    uint8_t *rgba = NULL;
    int w = 0, h = 0, ok = 0;
    if (!j->is_dir || strncmp(j->path, "/dev_hdd0/game/", 15) != 0 || !L->scratch) return 0;
    snprintf(f, sizeof(f), "%s/ICON0.PNG", j->path);
    if (!L->io.is_file || !L->io.is_file(L->io.ctx, f)) return 0;
    if (!png_size_ok(L, f)) return 0;
    if (!L->io.decode || L->io.decode(L->io.ctx, f, &w, &h, &rgba) != 0 || !rgba) { free(rgba); return 0; }
    if (w > 0 && h > 0 && w <= COVER_SRC_MAX_DIM && h <= COVER_SRC_MAX_DIM) {
        cover_process(rgba, w, h, cover_art_aspect(j->plat), (uint16_t *)L->scratch, tw, th);
        snprintf(src, src_cap, "%s (%dx%d, its icon: no cover found)", f, w, h);
        ok = 1;
    }
    free(rgba);
    return ok;
}

/* 1.4.1: Download Missing Covers saved a cover for this ID */
static int dl_cover_exists(const CoverIO *io, const char *id)
{
    static const char *const ext[] = { ".jpg", ".png" };
    char f[COVER_PATH_MAX];
    int e;
    if (!io->is_file || !id || !id[0]) return 0;
    for (e = 0; e < 2; e++) {
        snprintf(f, sizeof(f), "%s/%s%s", COVER_DL_DIR, id, ext[e]);
        if (io->is_file(io->ctx, f)) return 1;
    }
    return 0;
}

static int load_job(CoverLoader *L, const CoverJob *j, int tw, int th, char *src, size_t src_cap, int *year)
{
    char stem[COVER_PATH_MAX], f[COVER_PATH_MAX + 16], id[16];
    CoverCand *cand;
    int nc, c, e, ok = 0;
    int cache = L->io.cache_dir && L->io.write_file;

    if (cache) {
        cover_cache_stem(L->io.cache_dir, j->plat, j->path, j->size, stem, sizeof(stem));
        snprintf(f, sizeof(f), "%s.cvr", stem);
        if (read_cache(L, f, tw, th, year)) { sf_strlcpy(src, "cache", src_cap); L->n_cache++; return 1; }
        snprintf(f, sizeof(f), "%s.none", stem);
        if (L->io.is_file && L->io.is_file(L->io.ctx, f) && dl_cover_exists(&L->io, j->id)) {
            /* 1.4.1: a cover downloaded after this marker was made (the marker
             * can be written while the download runs): look again */
            if (L->io.remove) L->io.remove(L->io.ctx, f);
        } else if (L->io.is_file && L->io.is_file(L->io.ctx, f)) {
            /* the marker keeps the year: [version, year hi, year lo]; an older marker is looked up again */
            unsigned char y[3];
            if (L->io.read_at && L->io.read_at(L->io.ctx, f, 0, y, 3) == 3 && y[0] == CVR_VERSION) {
                *year = 0;
                if (load_icon0(L, j, tw, th, src, src_cap)) return 1;    /* 1.2.4 */
                sf_strlcpy(src, "none (cached)", src_cap);
                return 0;
            }
        }
    }
    if (!L->probed) probe(L);

    sf_strlcpy(id, j->id, sizeof(id));
    if (!id[0]) discid_read(j->kind, j->path, j->is_dir, L->io.read_at, L->io.ctx, id, sizeof(id));
    *year = 0;                     /* no release-year source for now (the cache keeps the field) */

    cand = (CoverCand *)malloc(sizeof(CoverCand) * COVER_MAX_CANDS);
    if (!cand) return 0;
    nc = cover_candidates(j->kind, j->path, j->is_dir, id, L->dir_ok, cand, COVER_MAX_CANDS);
    if (j->kind != j->plat && id[0] && nc > 0) {    /* 1.4.2: its box art as the console it's shown as */
        memmove(&cand[1], &cand[0], sizeof(CoverCand) * (size_t)(nc < COVER_MAX_CANDS ? nc : COVER_MAX_CANDS - 1));
        snprintf(cand[0].base, sizeof(cand[0].base), "%s/%s_%s", COVER_DL_DIR, id, k_plat_dir[j->plat < 0 || j->plat >= PLAT_COUNT ? PLAT_PS3 : j->plat]);
        if (nc < COVER_MAX_CANDS) nc++;
    }
    for (c = 0; c < nc && !ok; c++) {
        for (e = 0; e < SF_ARRAY_LEN(k_exts) && !ok; e++) {
            uint8_t *rgba = NULL;
            int w = 0, h = 0;
            snprintf(f, sizeof(f), "%s%s", cand[c].base, k_exts[e]);
            if (!L->io.is_file || !L->io.is_file(L->io.ctx, f)) continue;
            if (!png_size_ok(L, f)) break;
            if (!L->io.decode || L->io.decode(L->io.ctx, f, &w, &h, &rgba) != 0 || !rgba) {
                log_printf("covers: could not decode %s", f);
                free(rgba);
                break;          /* other extensions of this name are unlikely to differ */
            }
            if (w > 0 && h > 0 && w <= COVER_SRC_MAX_DIM && h <= COVER_SRC_MAX_DIM) {
                cover_process(rgba, w, h, cover_art_aspect(j->plat), (uint16_t *)L->scratch, tw, th);
                snprintf(src, src_cap, "%s (%dx%d)", f, w, h);
                ok = 1;
            } else {
                log_printf("covers: %s is %dx%d, skipped (max %d)", f, w, h, COVER_SRC_MAX_DIM);
            }
            free(rgba);
        }
    }
    free(cand);
    if (ok) L->n_art++; else L->n_none++;
    if (!ok) snprintf(src, src_cap, "none (id %s)", id[0] ? id : "unknown");
    if (cache) {
        ensure_cache_dirs(L, j->plat);
        if (ok) {
            snprintf(f, sizeof(f), "%s.cvr", stem);
            write_cache(L, f, j->plat, tw, th, *year);
        } else {
            unsigned char y[3];
            y[0] = CVR_VERSION; y[1] = (unsigned char)(*year >> 8); y[2] = (unsigned char)*year;
            snprintf(f, sizeof(f), "%s.none", stem);
            L->io.write_file(L->io.ctx, f, y, 3, "", 0);   /* the marker keeps the year */
        }
    }
    if (!ok && load_icon0(L, j, tw, th, src, src_cap)) return 1;   /* 1.2.4: its icon, not cached */
    return ok;
}

int cover_worker_step(CoverLoader *L)
{
    CoverJob j;
    int i, best = -1, gen, ok = 0, tw, th, year, spine = 0;
    long best_score = 0;
    char src[COVER_PATH_MAX + 32];
    uint16_t *dst;

    if (L->wipe) {
        L->wipe = 0;
        wipe(L);
        L->probed = 0;      /* a cover pack may have been added too */
        return 1;
    }
    if (!L->scratch) {
        L->scratch = (uint8_t *)malloc(R_COVER_SLOT_BYTES);
        if (!L->scratch) return 0;
    }
    lock(L);
    for (i = 0; i < CC_MAX_SLOTS; i++) {
        const CoverJob *c = &L->job[i];
        long score;
        if (c->req_gen == c->done_gen) continue;
        score = (c->tab == L->focus_tab ? 0L : 1000000L) + (long)(c->index > L->focus_index ? c->index - L->focus_index : L->focus_index - c->index);
        if (best < 0 || score < best_score) { best = i; best_score = score; }
    }
    if (best < 0) { unlock(L); return 0; }
    j = L->job[best];
    gen = j.req_gen;
    unlock(L);

    cover_tex_size(j.plat, &tw, &th);
    src[0] = '\0';
    year = 0;
    ok = load_job(L, &j, tw, th, src, sizeof(src), &year);
    dst = L->io.pixels ? L->io.pixels(best) : NULL;
    if (ok && !dst) ok = 0;
    if (ok) memcpy(dst, L->scratch, (size_t)tw * (size_t)th * 2u);
    {   /* 1.5.4: a PS3 game's own spine (cut from its cover scan) beside its cover */
        uint16_t *sd = ok && j.plat == PLAT_PS3 && L->io.spine_pixels && L->io.read_at ? L->io.spine_pixels(best) : NULL;
        spine = 0;
        if (sd) {
            char sf[COVER_PATH_MAX];
            if (!j.id[0]) discid_read(PLAT_PS3, j.path, j.is_dir, L->io.read_at, L->io.ctx, j.id, sizeof(j.id));
            if (j.id[0]) {
                snprintf(sf, sizeof(sf), "%s/%s" COVER_SPINE_EXT, COVER_DL_DIR, j.id);
                spine = cover_spine_read(&L->io, sf, sd, R_SPINE_W, R_SPINE_H);
            }
        }
    }

    if (L->n_logged < COVER_LOG_LINES) {
        L->n_logged++;
        log_printf("covers: %s %s <- %s", k_plat_dir[j.plat < 0 || j.plat >= PLAT_COUNT ? PLAT_PS3 : j.plat], j.path, src);
        if (L->n_logged == COVER_LOG_LINES) log_printf("covers: (further covers not logged)");
    }

    lock(L);
    if (L->job[best].req_gen == gen) {
        L->job[best].w = tw;
        L->job[best].h = th;
        L->job[best].done_ok = ok;
        L->job[best].done_year = year;
        L->job[best].done_spine = ok ? cover_edge_color((const uint16_t *)L->scratch, tw, th) : 0u;   /* 1.5.3: from main memory */
        L->job[best].done_spine_tex = spine;
        L->job[best].done_gen = gen;
    }
    unlock(L);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Download Missing Covers (0.9.2)                                     */

static int id_ok(const char *id)
{
    int i;
    if (!id || strlen(id) < 8) return 0;
    for (i = 0; id[i]; i++) if (!sf_isalpha(id[i]) && !sf_isdigit(id[i])) return 0;
    return 1;
}

int cover_dl_urls(int plat, const char *id, char out[][COVER_URL_MAX], int max)
{
    int n = 0, r, psn = plat == PLAT_PS3 && sf_toupper(id ? id[0] : 0) == 'N';
    if (!id_ok(id) || max <= 0) return 0;
#define ADD(...) do { if (n < max) snprintf(out[n++], COVER_URL_MAX, __VA_ARGS__); } while (0)
    if (plat == PLAT_PS3) {
        /* 1.3.0: the biggest pictures first. GameTDB's coverHQ is 928x1080 and
         * coverM 350x408; webMAN's set (aldostools/resources, also PSN titles)
         * and ManaGunZ's server are 260x300; GameTDB's plain "cover" 160x184.
         * Region folders: the ID's third letter (BLUS, BLES, BLJM, BCKS, BLAS). */
        const char *regs[4];
        int nr = 0;
        char c = (char)sf_toupper(id[2]);
        /* 1.3.0: English covers first, the game's own region after them */
        if (c == 'E') { regs[nr++] = "EN"; regs[nr++] = "US"; }
        else if (c == 'J') { regs[nr++] = "US"; regs[nr++] = "EN"; regs[nr++] = "JA"; }
        else if (c == 'K') { regs[nr++] = "US"; regs[nr++] = "EN"; regs[nr++] = "KO"; }
        else if (c == 'A' || c == 'H') { regs[nr++] = "US"; regs[nr++] = "EN"; regs[nr++] = "ZH"; }
        else { regs[nr++] = "US"; regs[nr++] = "EN"; }
        for (r = 0; r < nr; r++) ADD("http://art.gametdb.com/ps3/coverHQ/%s/%s.jpg", regs[r], id);
        ADD("http://art.gametdb.com/ps3/coverM/%s/%s.jpg", regs[0], id);
        if (psn) ADD(COVER_DL_WMM_FMT, id);
        ADD("http://gamecovers.free.fr/download.php?file=%s.jpg", id);
        if (!psn) ADD(COVER_DL_WMM_FMT, id);
        ADD("http://art.gametdb.com/ps3/cover/%s/%s.jpg", regs[0], id);
    } else if (plat == PLAT_PS1 || plat == PLAT_PS2) {
        char serial[16], pre[5], cnf[16];
        const char *sys = plat == PLAT_PS2 ? "ps2" : "ps1", *repo = plat == PLAT_PS2 ? "ps2-covers" : "psx-covers";
        int i;
        snprintf(serial, sizeof(serial), "%.4s-%s", id, id + 4);              /* SLUS20914 -> SLUS-20914 */
        for (i = 0; serial[i]; i++) serial[i] = (char)sf_toupper(serial[i]);
        snprintf(pre, sizeof(pre), "%.4s", serial);
        snprintf(cnf, sizeof(cnf), "%.4s_%.3s.%.2s", id, id + 4, id + 7);    /* SYSTEM.CNF style (ManaGunZ) */
        for (i = 0; cnf[i]; i++) cnf[i] = (char)sf_toupper(cnf[i]);
        /* 1.3.0: xlenore's sets first (PS2 512x736, PS1 500x500), then RPDB
         * (its HTTPS address first: plain HTTP redirects there), then ManaGunZ's */
        ADD("https://raw.githubusercontent.com/xlenore/%s/main/covers/default/%s.jpg", repo, serial);
        ADD("https://rpdbs3.gerbilsoft.com/%s/cover/%s/%s.jpg", sys, pre, serial);
        ADD("http://gamecovers.free.fr/download.php?file=%s.jpg", cnf);
        ADD("http://rpdb.gerbilsoft.com/%s/cover/%s/%s.jpg", sys, pre, serial);
    }
#undef ADD
    return n;
}

/* 1.3.0: width and height of a JPEG or PNG from its first bytes; 1 = known */
int cover_image_dims(const uint8_t *b, uint32_t len, int *w, int *h)
{
    uint32_t i;
    *w = *h = 0;
    if (len >= 24 && b[0] == 0x89 && b[1] == 0x50 && b[2] == 0x4E && b[3] == 0x47) {
        *w = (int)(((uint32_t)b[16] << 24) | ((uint32_t)b[17] << 16) | ((uint32_t)b[18] << 8) | b[19]);
        *h = (int)(((uint32_t)b[20] << 24) | ((uint32_t)b[21] << 16) | ((uint32_t)b[22] << 8) | b[23]);
        return *w > 0 && *h > 0;
    }
    if (len < 4 || b[0] != 0xFF || b[1] != 0xD8) return 0;
    i = 2;
    while (i + 9 < len) {
        uint8_t m;
        uint32_t seg;
        if (b[i] != 0xFF) { i++; continue; }
        m = b[i + 1];
        if (m == 0xFF) { i++; continue; }
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }
        seg = ((uint32_t)b[i + 2] << 8) | b[i + 3];
        /* SOF0..SOF15 except DHT (C4), JPG (C8) and DAC (CC) */
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            *h = ((int)b[i + 5] << 8) | b[i + 6];
            *w = ((int)b[i + 7] << 8) | b[i + 8];
            return *w > 0 && *h > 0;
        }
        if (m == 0xDA || m == 0xD9 || seg < 2) return 0;      /* image data before any size */
        i += 2 + seg;
    }
    return 0;
}

/* 1.3.0: a JPEG the PS3's decoder can't read: CMYK / YCCK (4 colour
 * channels, Adobe's print files; some GameTDB covers are). 1 = can't. */
int cover_image_cmyk(const uint8_t *b, uint32_t len)
{
    uint32_t i = 2;
    if (len < 4 || b[0] != 0xFF || b[1] != 0xD8) return 0;
    while (i + 9 < len) {
        uint8_t m;
        uint32_t seg;
        if (b[i] != 0xFF) { i++; continue; }
        m = b[i + 1];
        if (m == 0xFF) { i++; continue; }
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }
        seg = ((uint32_t)b[i + 2] << 8) | b[i + 3];
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) return b[i + 9] == 4;
        if (m == 0xDA || m == 0xD9 || seg < 2) return 0;
        i += 2 + seg;
    }
    return 0;
}

/* 1.2: is a candidate one of multiMAN's retro packs (covers_retro/psx)? */
static int is_retro_pack(const char *base)
{
    return strstr(base, "/covers_retro/psx/") != NULL;
}

/* plat: looked up as; shape: the console whose case its made cover is for */
static int art_kind(const CoverIO *io, int plat, int shape, const char *path, int is_dir, uint64_t size, const char *id)
{
    char f[COVER_PATH_MAX + 16];
    CoverCand *cand;
    int nc, c, e, kind = COVER_ART_NONE;
    if (!io || !io->is_file) return COVER_ART_NONE;
    cand = (CoverCand *)malloc(sizeof(CoverCand) * COVER_MAX_CANDS);
    if (!cand) return COVER_ART_GOOD;                 /* can't tell: leave it alone */
    nc = cover_candidates(plat, path, is_dir, id, NULL, cand, COVER_MAX_CANDS);
    for (c = 0; c < nc && kind != COVER_ART_GOOD; c++)
        for (e = 0; e < SF_ARRAY_LEN(k_exts); e++) {
            snprintf(f, sizeof(f), "%s%s", cand[c].base, k_exts[e]);
            if (io->is_file(io->ctx, f)) { kind = is_retro_pack(cand[c].base) ? COVER_ART_PACK : COVER_ART_GOOD; break; }
        }
    free(cand);
    if (kind == COVER_ART_NONE && io->cache_dir) {    /* a cover made earlier from a file that's gone (0.9.3) */
        char stem[COVER_PATH_MAX];
        cover_cache_stem(io->cache_dir, shape, path, size, stem, sizeof(stem));
        snprintf(f, sizeof(f), "%s.cvr", stem);
        if (io->is_file(io->ctx, f)) kind = COVER_ART_GOOD;
    }
    return kind;
}

int cover_art_kind(const CoverIO *io, int plat, const char *path, int is_dir, uint64_t size, const char *id)
{
    return art_kind(io, plat, plat, path, is_dir, size, id);
}

int cover_has_art(const CoverIO *io, int plat, const char *path, int is_dir, uint64_t size, const char *id)
{
    char f[COVER_PATH_MAX + 16];
    CoverCand *cand;
    int nc, c, e, found = 0;
    if (!io || !io->is_file) return 0;
    if (io->cache_dir) {                    /* a cover already made for this game */
        char stem[COVER_PATH_MAX];
        cover_cache_stem(io->cache_dir, plat, path, size, stem, sizeof(stem));
        snprintf(f, sizeof(f), "%s.cvr", stem);
        if (io->is_file(io->ctx, f)) return 1;
    }
    cand = (CoverCand *)malloc(sizeof(CoverCand) * COVER_MAX_CANDS);
    if (!cand) return 0;
    nc = cover_candidates(plat, path, is_dir, id, NULL, cand, COVER_MAX_CANDS);
    for (c = 0; c < nc && !found; c++)
        for (e = 0; e < SF_ARRAY_LEN(k_exts) && !found; e++) {
            snprintf(f, sizeof(f), "%s%s", cand[c].base, k_exts[e]);
            if (io->is_file(io->ctx, f)) found = 1;
        }
    free(cand);
    return found;
}

/* 1.3.0: a picture file's size, walking a JPEG's segments with small reads
 * (Adobe files carry 600 KB of colour profile before it). *cmyk: a JPEG the
 * PS3's decoder can't read. 1 = found */
static int file_dims(const CoverIO *io, const char *f, int *w, int *h, int *cmyk)
{
    uint8_t hd[32];
    uint64_t off = 2;
    int n, steps;
    *w = *h = 0; *cmyk = 0;
    n = io->read_at(io->ctx, f, 0, hd, 24);
    if (n < 4) return 0;
    if (hd[0] != 0xFF || hd[1] != 0xD8) return cover_image_dims(hd, (uint32_t)n, w, h);   /* a PNG */
    for (steps = 0; steps < 200 && off < 64u * 1024u * 1024u; steps++) {
        uint8_t m;
        uint32_t seg;
        n = io->read_at(io->ctx, f, off, hd, 12);
        if (n < 4) return 0;
        if (hd[0] != 0xFF) return 0;
        m = hd[1];
        if (m == 0xFF) { off++; continue; }
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { off += 2; continue; }
        seg = ((uint32_t)hd[2] << 8) | hd[3];
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            if (n < 10) return 0;
            *h = ((int)hd[5] << 8) | hd[6];
            *w = ((int)hd[7] << 8) | hd[8];
            *cmyk = hd[9] == 4;
            return *w > 0 && *h > 0;
        }
        if (m == 0xDA || m == 0xD9 || seg < 2) return 0;
        off += 2u + seg;
    }
    return 0;
}

/* 1.3.0: the size of the picture the cover would be made from (the first
 * candidate that exists, as the loader picks it). 0 = none found / unknown.
 * A picture the PS3 can't decode counts as height 0 (it is replaced). */
static int cover_art_dims(const CoverIO *io, int plat, const char *path, int is_dir, const char *id, int *w, int *h)
{
    char f[COVER_PATH_MAX + 16];
    CoverCand *cand;
    int nc, c, e, ok = 0, found = 0, cmyk = 0;
    *w = *h = 0;
    if (!io || !io->is_file || !io->read_at) return 0;
    cand = (CoverCand *)malloc(sizeof(CoverCand) * COVER_MAX_CANDS);
    if (!cand) return 0;
    nc = cover_candidates(plat, path, is_dir, id, NULL, cand, COVER_MAX_CANDS);
    for (c = 0; c < nc && !found; c++)
        for (e = 0; e < SF_ARRAY_LEN(k_exts); e++) {
            snprintf(f, sizeof(f), "%s%s", cand[c].base, k_exts[e]);
            if (!io->is_file(io->ctx, f)) continue;
            ok = file_dims(io, f, w, h, &cmyk);
            if (ok && cmyk) *h = 0;
            if (ok && *w > *h + *h / 6) *h = 0;      /* wider than tall: not a box cover (XMB icon, screenshot) */
            found = 1;                                /* only the one the loader uses */
            break;
        }
    free(cand);
    return ok;
}

static int is_image(const uint8_t *b, uint32_t len, int *png)
{
    if (len >= 4 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) { *png = 0; return 1; }
    if (len >= 8 && memcmp(b, "\x89PNG\r\n\x1a\n", 8) == 0) { *png = 1; return 1; }
    return 0;
}

/* 1.2.6: the same-title lookup --------------------------------------- */

static void norm_core(const char *in, char *out, size_t cap, int keep_brackets)
{
    size_t o = 0;
    int depth_sq = 0, depth_rd = 0;
    out[0] = '\0';
    for (; *in; in++) {
        unsigned char c = (unsigned char)*in;
        if (c == '[') { depth_sq++; continue; }
        if (c == ']') { if (depth_sq) depth_sq--; continue; }
        if (c == '(') { depth_rd++; continue; }
        if (c == ')') { if (depth_rd) depth_rd--; continue; }
        if (((depth_sq || depth_rd) && !keep_brackets) || c >= 0x80) continue;
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) continue;
        if (o + 1 < cap) out[o++] = (char)c;
    }
    out[o] = '\0';
}

/* 1.3.0: words on the end of a store title that aren't part of the game's
 * name ("... Digital", "... PSN Game", "... Free To Play", "... 1.10") */
static void strip_title_noise(char *t)
{
    static const char *const tails[] = { " digital edition", " digital", " psn game", " psn", " free to play",
                                         " full game", " trial", " (digital)" };
    int again = 1;
    while (again) {
        size_t n = strlen(t), k;
        again = 0;
        while (n > 0 && (t[n - 1] == ' ' || t[n - 1] == '-' || t[n - 1] == ':')) t[--n] = '\0';
        for (k = 0; k < sizeof(tails) / sizeof(tails[0]); k++) {
            size_t m = strlen(tails[k]);
            if (n > m + 2 && sf_strnicmp(t + n - m, tails[k], m) == 0) { t[n - m] = '\0'; again = 1; break; }
        }
        if (!again) {   /* a version: " 1.10", " v1.02" */
            size_t e = n, d;
            while (e > 0 && sf_isdigit(t[e - 1])) e--;
            if (e < n && e > 1 && t[e - 1] == '.') {
                d = e - 1;
                while (d > 0 && sf_isdigit(t[d - 1])) d--;
                if (d < e - 1 && d > 0 && (t[d - 1] == 'v' || t[d - 1] == 'V')) d--;
                if (d < e - 1 && d > 0 && t[d - 1] == ' ') { t[d - 1] = '\0'; again = 1; }
            }
        }
    }
}

void cover_title_norm(const char *in, char *out, size_t cap)
{
    char t[256];
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!in) return;
    sf_strlcpy(t, in, sizeof(t));
    strip_title_noise(t);
    norm_core(t, out, cap, 0);
    if (!out[0]) norm_core(t, out, cap, 1);     /* "[PROTOTYPE 2]": all of it in brackets */
}

/* a [tag] that makes the line another kind of thing (or another console) */
static int title_tag_excluded(const char *t, size_t n)
{
    static const char *const bad[] = { "ps4", "psone", "ps one", "psp", "ps2", "vita", "demo", "trial",
                                       "theme", "avatar", "dlc", "add-on", "beta", "video", "app" };
    char low[160];
    size_t i, k, m = 0;
    const char *br = NULL;
    for (i = 0; i < n; i++) if (t[i] == '[') { br = t + i; break; }
    if (!br) return 0;
    for (i = (size_t)(br - t); i < n && m + 1 < sizeof(low); i++) low[m++] = (char)sf_tolower((unsigned char)t[i]);
    low[m] = '\0';
    for (k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) if (strstr(low, bad[k])) return 1;
    return 0;
}

/* 1.3.0: which release's cover to prefer: the game's own region family
 * first when it is European or American, else American, then European, then
 * the rest (Asian / Japanese / Korean covers aren't in English) */
static int region_rank(const char *alt, const char *own)
{
    char r = alt[2], o = own && strlen(own) == 9 ? own[2] : 'U';
    if (o != 'E') o = 'U';
    if (r == o) return 0;
    if (r == 'U' || r == 'E') return 1;
    return 2;
}

int cover_title_alts(const char *list, size_t len, const char *id, const char *title, char out[][16], int max)
{
    char want[160], got[160], line_t[256], all[24][16];
    int n = 0, pass, cap = 24;
    if (!list || !title || max <= 0) return 0;
    cover_title_norm(title, want, sizeof(want));
    if (strlen(want) < 3) return 0;                   /* too short (or not Latin script) to match safely (1.5.8: 3 is
                                                       * enough for an exact match: "SSX") */
    for (pass = 0; pass < 2 && n < cap; pass++) {      /* disc IDs, then PSN ones */
        size_t i = 0;
        while (i < len && n < cap) {
            size_t e = i, tl;
            while (e < len && list[e] != '\n') e++;
            if (e - i >= 11 && list[i + 9] == ' ') {
                const char *lid = list + i, *t = list + i + 10;
                int ok = 1, k, dup = 0;
                for (k = 0; k < 9 && ok; k++)
                    ok = k < 4 ? (lid[k] >= 'A' && lid[k] <= 'Z') : (lid[k] >= '0' && lid[k] <= '9');
                ok = ok && (pass == 0 ? lid[0] == 'B' : (lid[0] == 'N' && lid[1] == 'P'));
                if (ok && id && strncmp(lid, id, 9) == 0 && strlen(id) == 9) ok = 0;
                tl = e - (i + 10);
                if (tl && t[tl - 1] == '\r') tl--;
                if (ok && !title_tag_excluded(t, tl)) {
                    if (tl >= sizeof(line_t)) tl = sizeof(line_t) - 1;
                    memcpy(line_t, t, tl); line_t[tl] = '\0';
                    cover_title_norm(line_t, got, sizeof(got));
                    if (strcmp(got, want) == 0) {
                        for (k = 0; k < n; k++) if (strncmp(all[k], lid, 9) == 0) dup = 1;
                        if (!dup) { memcpy(all[n], lid, 9); all[n][9] = '\0'; n++; }
                    }
                }
            }
            i = e + 1;
        }
    }
    {   /* English releases first (stable: discs before PSN within a rank) */
        int rank, k, m = 0;
        for (rank = 0; rank < 3 && m < max; rank++)
            for (k = 0; k < n && m < max; k++)
                if (region_rank(all[k], id) == rank) sf_strlcpy(out[m++], all[k], 16);
        return m;
    }
}

/* the title list: from the file, else downloaded once per run (and saved) */
static void titles_load(CoverDl *d, uint8_t *buf)
{
    const CoverIO *io = d->io;
    int st, hops;
    uint32_t len = 0;
    char url[COVER_URL_MAX], loc[COVER_URL_MAX];
    if (d->titles_tried) return;
    d->titles_tried = 1;
    if (io->read_at && io->is_file && io->is_file(io->ctx, COVER_DL_TITLES_FILE)) {
        char *t = (char *)malloc(COVER_DL_TITLES_MAX + 1);
        int n = t ? io->read_at(io->ctx, COVER_DL_TITLES_FILE, 0, t, COVER_DL_TITLES_MAX) : -1;
        if (n > 1000) { t[n] = '\0'; d->titles = t; d->titles_len = (uint32_t)n; log_printf("covers: title list loaded (%d bytes)", n); return; }
        free(t);
    }
    sf_strlcpy(url, COVER_DL_TITLES_URL, sizeof(url));
    for (hops = 0; hops < 3; hops++) {
        loc[0] = '\0';
        st = d->http(d->http_ctx, url, buf, COVER_DL_MAX_BYTES, &len, loc, sizeof(loc));
        if ((st == 301 || st == 302 || st == 303 || st == 307 || st == 308) && loc[0]) { sf_strlcpy(url, loc, sizeof(url)); continue; }
        break;
    }
    if (st == COVER_HTTP_TLS) { d->tls_needed = 1; return; }
    if (st != 200 || len < 1000 || !(buf[0] >= 'A' && buf[0] <= 'Z')) {
        log_printf("covers: title list not available (%s: %d)", url, st);
        return;
    }
    d->titles = (char *)malloc(len + 1);
    if (!d->titles) return;
    memcpy(d->titles, buf, len);
    d->titles[len] = '\0';
    d->titles_len = len;
    if (io->write_file) io->write_file(io->ctx, COVER_DL_TITLES_FILE, buf, len, "", 0);
    log_printf("covers: title list downloaded (%u bytes)", (unsigned)len);
}

/* try the URLs in turn; 1 = a picture was saved as the item's cover */
static int dl_try_urls(CoverDl *d, CoverDlItem *it, char (*urls)[COVER_URL_MAX], int nu, uint8_t *buf,
                       int *neterr, int *offline, int *logged_tls, int *odd, int min_h)
{
    const CoverIO *io = d->io;
    int u;
    for (u = 0; u < nu && !d->cancel; u++) {
        char url[COVER_URL_MAX], loc[COVER_URL_MAX];
        uint32_t len = 0;
        int st = 0, hops, png = 0;
        sf_strlcpy(url, urls[u], sizeof(url));
        for (hops = 0; hops < 3; hops++) {
            loc[0] = '\0';
            st = d->http(d->http_ctx, url, buf, COVER_DL_MAX_BYTES, &len, loc, sizeof(loc));
            if ((st == 301 || st == 302 || st == 303 || st == 307 || st == 308) && loc[0]) { sf_strlcpy(url, loc, sizeof(url)); continue; }
            break;
        }
        if (st == COVER_HTTP_TLS) {
            d->tls_needed = 1;
            if (!*logged_tls) { *logged_tls = 1; log_printf("covers: %s needs HTTPS, which this build can't do", url); }
            continue;
        }
        if (st != COVER_HTTP_DNS) *offline = 0;
        if (st < 0) { *neterr = 1; log_printf("covers: %s: %s", url, st == COVER_HTTP_DNS ? "name not found (no internet?)" : st == COVER_HTTP_BIG ? "too big" : "no connection"); continue; }
        if (st == 200 && len > 64 && is_image(buf, len, &png)) {
            char f[COVER_PATH_MAX], other[COVER_PATH_MAX];
            int iw = 0, ih = 0;
            cover_image_dims(buf, len, &iw, &ih);
            if (iw > ih + ih / 6) {                        /* 1.3.0: wider than tall: a screenshot / banner, not a box */
                log_printf("covers: %s is %dx%d: not a box cover", url, iw, ih);
                continue;
            }
            if (cover_image_cmyk(buf, len)) {              /* 1.3.0: the PS3 can't decode it: the next source */
                log_printf("covers: %s is a CMYK JPEG (%dx%d), the PS3 can't show it", url, iw, ih);
                continue;
            }
            if (min_h > 0 && ih < min_h) {                 /* 1.3.0: not bigger than the one it has */
                log_printf("covers: %s is %dx%d, no better than the cover %s has", url, iw, ih, it->id);
                continue;
            }
            snprintf(f, sizeof(f), "%s/%s.%s", COVER_DL_DIR, d->save_as ? d->save_as : it->id, png ? "png" : "jpg");
            snprintf(other, sizeof(other), "%s/%s.%s", COVER_DL_DIR, d->save_as ? d->save_as : it->id, png ? "jpg" : "png");
            if (io->write_file && io->write_file(io->ctx, f, buf, len, "", 0) == 0) {
                if (io->remove && io->is_file && io->is_file(io->ctx, other)) io->remove(io->ctx, other);   /* the old one */
                log_printf("covers: downloaded %s <- %s (%dx%d, %u bytes)", f, url, iw, ih, (unsigned)len);
                return 1;
            }
            log_printf("covers: could not write %s", f);
        } else if (st != 404 && (*odd)++ < 5) {          /* a few, not one per game */
            log_printf("covers: %s: HTTP %d%s", url, st, st == 200 ? " (not an image)" : "");
        }
    }
    return 0;
}

/* 1.4.1: the console whose case a download's cover is made for */
#define SHAPE(it) ((it)->shape > 0 && (it)->shape <= PLAT_COUNT ? (it)->shape - 1 : (it)->plat)

/* ---- 1.4.2: covers of the console a game is shown as ---------------- */

static int name_is_extra(const char *raw)
{
    static const char *const bad[] = { "demo", "trial", "taikenban", "beta", "prototype", "kiosk", "sampler" };
    char low[256];
    size_t i, k;
    for (i = 0; raw[i] && i + 1 < sizeof(low); i++) low[i] = (char)sf_tolower((unsigned char)raw[i]);
    low[i] = '\0';
    for (k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) if (strstr(low, bad[k])) return 1;
    return 0;
}

/* a serial's region family: 'E' Europe (SCES, SLES, SCED...), 'U' America, else 'J' */
static char serial_region(const char *s) { return s[2] == 'E' || s[2] == 'U' ? s[2] : 'J'; }

static void add_serial(char out[][16], int *n, int max, const char *s, size_t len)
{
    char id[16];
    size_t i, o = 0;
    int k;
    for (i = 0; i < len && o + 1 < sizeof(id); i++) if (s[i] != '-' && s[i] != '_' && s[i] != '.') id[o++] = (char)sf_toupper((unsigned char)s[i]);
    id[o] = '\0';
    if (o != 9 || *n >= max) return;
    for (k = 0; k < *n; k++) if (strcmp(out[k], id) == 0) return;
    sf_strlcpy(out[(*n)++], id, 16);
}

int cover_console_ids(int plat, const char *list, size_t len, const char *title, char region, char out[][16], int max)
{
    char want[160], (*found)[16];
    const char *p = list, *end = list + len;
    int nf = 0, n = 0, pass, i;
    const int cap = 32;
    if (!list || !title || max <= 0) return 0;
    cover_title_norm(title, want, sizeof(want));
    if (!want[0]) return 0;
    found = (char (*)[16])malloc(sizeof(*found) * (size_t)cap);
    if (!found) return 0;
    if (plat == PLAT_PS2) {
        /* PCSX2's GameIndex.yaml: "SCES-50916:" then "  name: \"Ratchet & Clank\"" */
        const char *serial = NULL;
        while (p < end) {
            const char *e = memchr(p, '\n', (size_t)(end - p));
            size_t ln = e ? (size_t)(e - p) : (size_t)(end - p);
            if (ln >= 11 && p[4] == '-' && p[10] == ':' && p[0] >= 'A' && p[0] <= 'Z') serial = p;
            else if (serial && ln > 9 && memcmp(p, "  name: \"", 9) == 0) {
                char raw[256], nm[160];
                size_t k = 0, q = 9;
                while (q < ln && p[q] != '"' && k + 1 < sizeof(raw)) raw[k++] = p[q++];
                raw[k] = '\0';
                cover_title_norm(raw, nm, sizeof(nm));
                if (strcmp(nm, want) == 0 && !name_is_extra(raw)) add_serial(found, &nf, cap, serial, 10);
                serial = NULL;                       /* only the first name of an entry */
            }
            p = e ? e + 1 : end;
        }
    } else if (plat == PLAT_PS1) {
        /* xlenore's gamedb.json: { "name": "Crash Bandicoot (USA)", "codes": [ "SCUS-94900" ] } */
        while (p < end) {
            const char *nmk = strstr(p, "\"name\": \""), *q, *codes, *close, *next;
            char raw[256], nm[160];
            size_t k = 0;
            if (!nmk || nmk >= end) break;
            q = nmk + 9;
            while (q < end && *q != '"' && k + 1 < sizeof(raw)) { if (*q == '\\' && q + 1 < end) q++; raw[k++] = *q++; }
            raw[k] = '\0';
            next = strstr(q, "\"name\": \"");
            codes = strstr(q, "\"codes\"");
            p = next ? next : end;
            if (!codes || (next && codes > next)) continue;
            cover_title_norm(raw, nm, sizeof(nm));
            if (strcmp(nm, want) != 0 || name_is_extra(raw)) continue;
            close = strchr(codes, ']');
            for (q = strchr(codes, '['); q && close && q < close; ) {
                const char *s0 = strchr(q, '"'), *s1;
                if (!s0 || s0 > close) break;
                s1 = strchr(s0 + 1, '"');
                if (!s1 || s1 > close) break;
                add_serial(found, &nf, cap, s0 + 1, (size_t)(s1 - s0 - 1));
                q = s1 + 1;
            }
        }
    }
    /* its region first, then American, European, the rest */
    for (pass = 0; pass < 4; pass++)
        for (i = 0; i < nf && n < max; i++) {
            char r = serial_region(found[i]);
            int take = pass == 0 ? r == region : pass == 1 ? (r == 'U' && region != 'U') : pass == 2 ? (r == 'E' && region != 'E') :
                       (r != 'U' && r != 'E' && r != region);
            if (take) sf_strlcpy(out[n++], found[i], 16);
        }
    free(found);
    return n;
}

/* the console's name list: the kept copy, else downloaded (and kept) */
static void clist_load(CoverDl *d, int plat)
{
    const CoverIO *io = d->io;
    const char *file = plat == PLAT_PS2 ? COVER_PS2_INDEX_FILE : COVER_PS1_INDEX_FILE;
    char url[COVER_URL_MAX], loc[COVER_URL_MAX];
    uint8_t *b;
    uint32_t len = 0;
    int st = 0, hops, n;
    if (plat != PLAT_PS1 && plat != PLAT_PS2) return;
    if (d->clist_tried[plat]) return;
    d->clist_tried[plat] = 1;
    b = (uint8_t *)malloc(COVER_INDEX_MAX + 1);
    if (!b) return;
    n = io->read_at && io->is_file && io->is_file(io->ctx, file) ? io->read_at(io->ctx, file, 0, b, COVER_INDEX_MAX) : -1;
    if (n > 1000) {
        b[n] = 0; d->clist[plat] = (char *)b; d->clist_len[plat] = (uint32_t)n;
        log_printf("covers: %s list loaded (%d bytes)", plat == PLAT_PS2 ? "PS2" : "PS1", n);
        return;
    }
    sf_strlcpy(url, plat == PLAT_PS2 ? COVER_PS2_INDEX_URL : COVER_PS1_INDEX_URL, sizeof(url));
    for (hops = 0; hops < 3; hops++) {
        loc[0] = '\0';
        st = d->http(d->http_ctx, url, b, COVER_INDEX_MAX, &len, loc, sizeof(loc));
        if ((st == 301 || st == 302 || st == 303 || st == 307 || st == 308) && loc[0]) { sf_strlcpy(url, loc, sizeof(url)); continue; }
        break;
    }
    if (st == COVER_HTTP_TLS) d->tls_needed = 1;
    if (st != 200 || len < 1000) { log_printf("covers: %s list not available (%s: %d)", plat == PLAT_PS2 ? "PS2" : "PS1", url, st); free(b); return; }
    b[len] = 0;
    d->clist[plat] = (char *)b;
    d->clist_len[plat] = len;
    if (io->write_file) io->write_file(io->ctx, file, b, len, "", 0);
    log_printf("covers: %s list downloaded (%u bytes)", plat == PLAT_PS2 ? "PS2" : "PS1", (unsigned)len);
}

/* COVER_DL_DIR/<ID>_<ps1|ps2>.jpg/.png is there */
static int console_art_exists(const CoverIO *io, const char *id, int plat)
{
    char f[COVER_PATH_MAX];
    if (!io->is_file || !id[0]) return 0;
    snprintf(f, sizeof(f), "%s/%s_%s.jpg", COVER_DL_DIR, id, k_plat_dir[plat]);
    if (io->is_file(io->ctx, f)) return 1;
    snprintf(f, sizeof(f), "%s/%s_%s.png", COVER_DL_DIR, id, k_plat_dir[plat]);
    return io->is_file(io->ctx, f);
}

/* 1 = its console's cover downloaded */
static int console_art_fetch(CoverDl *d, CoverDlItem *it, char (*urls)[COVER_URL_MAX], uint8_t *buf,
                             int *neterr, int *offline, int *logged_tls, int *odd)
{
    int shape = SHAPE(it), ns, s, got = 0;
    char serials[4][16], save[40];
    clist_load(d, shape);
    if (!d->clist[shape] || !it->title[0]) return 0;
    ns = cover_console_ids(shape, d->clist[shape], d->clist_len[shape], it->title, (char)sf_toupper((unsigned char)it->id[2]), serials, 4);
    if (ns == 0) { log_printf("covers: \"%s\" isn't in the %s list", it->title, shape == PLAT_PS2 ? "PS2" : "PS1"); return 0; }
    snprintf(save, sizeof(save), "%s_%s", it->id, k_plat_dir[shape]);
    d->save_as = save;
    for (s = 0; s < ns && !got && !*neterr && !d->cancel; s++) {
        int nu = cover_dl_urls(shape, serials[s], urls, COVER_DL_URLS);
        got = dl_try_urls(d, it, urls, nu > 2 ? 2 : nu, buf, neterr, offline, logged_tls, odd, 0);
        if (got) log_printf("covers: %s \"%s\" shown as %s: the cover of %s", it->id, it->title, k_plat_dir[shape], serials[s]);
    }
    d->save_as = NULL;
    return got;
}

/* 1.4.1: COVER_DL_DIR/<ID>.miss: looked for, not found anywhere */
static int miss_marked(const CoverIO *io, const char *id)
{
    char f[COVER_PATH_MAX];
    if (!io->is_file || !id[0]) return 0;
    snprintf(f, sizeof(f), "%s/%s" COVER_MISS_EXT, COVER_DL_DIR, id);
    return io->is_file(io->ctx, f);
}

static void miss_mark(const CoverIO *io, const char *id, int on)
{
    char f[COVER_PATH_MAX];
    if (!id[0]) return;
    snprintf(f, sizeof(f), "%s/%s" COVER_MISS_EXT, COVER_DL_DIR, id);
    if (on) { if (io->write_file && !miss_marked(io, id)) io->write_file(io->ctx, f, "", 0, "", 0); }
    else if (io->remove && miss_marked(io, id)) io->remove(io->ctx, f);
}

/* ---- 1.5.4: the PS3 games' own spines ---------------------------------- */

/* how much the picture changes from column x-1 to column x (rows sampled) */
static float col_change(const uint8_t *rgba, int w, int h, int x)
{
    int y, n = 0;
    float s = 0.0f;
    if (x <= 0 || x >= w) return 0.0f;
    for (y = h / 20; y < h - h / 20; y += 3) {
        const uint8_t *p = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4u, *q = p - 4;
        s += (float)(abs((int)p[0] - (int)q[0]) + abs((int)p[1] - (int)q[1]) + abs((int)p[2] - (int)q[2]));
        n++;
    }
    return n ? s / (float)n : 0.0f;
}

int cover_spine_cut(const uint8_t *rgba, int w, int h, uint16_t *out, int sw, int sh)
{
    /* the spine is as wide as the case is thick: 7 to 14% of the height */
    int c2 = w, hs0 = h * 35 / 1000, hs1 = h * 70 / 1000, hs, best_hs = -1, L, R, x, y, d;
    float best = 0.0f, *chg;
    if (!rgba || !out || w <= 0 || h <= 0 || sw <= 0 || sh <= 0 || w * 10 < h * 14) return -1;
    if (hs0 < 2) hs0 = 2;
    chg = (float *)malloc((size_t)w * sizeof(float));
    if (!chg) return -1;
    for (x = 0; x < w; x++) chg[x] = (x >= c2 / 2 - hs1 - 4 && x <= c2 / 2 + hs1 + 4) ? col_change(rgba, w, h, x) : 0.0f;
#define CHG3(x) sf_maxf(chg[(x) - 1], sf_maxf(chg[x], chg[(x) + 1]))
    for (hs = hs0; hs <= hs1; hs++) {                     /* the two edges the same way from the middle */
        int l = (w - 2 * hs) / 2, r = l + 2 * hs;
        float sc;
        if (l < 2 || r > w - 3) continue;
        sc = CHG3(l) + CHG3(r);
        if (sc > best) { best = sc; best_hs = hs; }
    }
    if (best_hs < 0 || best < 30.0f) best_hs = h * 45 / 1000;   /* no clear edges: the usual width */
    L = (w - 2 * best_hs) / 2; R = L + 2 * best_hs;
    for (d = -2; d <= 2; d++) {                           /* each edge exactly (scans aren't always quite even) */
        if (L + d > 1 && chg[L + d] > chg[L]) L += d;
    }
    { int R0 = R; for (d = -2; d <= 2; d++) if (R0 + d < w - 1 && chg[R0 + d] > chg[R]) R = R0 + d; }
#undef CHG3
    free(chg);
    {   /* just inside its folds */
        int in = w / 1000 + 1;
        L += in; R -= in;
        if (R - L < 2) { L -= in; R += in; }
    }
    for (y = 0; y < sh; y++) {
        int sy0 = y * h / sh, sy1 = (y + 1) * h / sh;
        if (sy1 <= sy0) sy1 = sy0 + 1;
        for (x = 0; x < sw; x++) {
            int sx0 = L + x * (R - L) / sw, sx1 = L + (x + 1) * (R - L) / sw, xx, yy, n = 0;
            unsigned r = 0, g = 0, b = 0;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            for (yy = sy0; yy < sy1 && yy < h; yy++)
                for (xx = sx0; xx < sx1 && xx < w; xx++) {
                    const uint8_t *p = rgba + ((size_t)yy * (size_t)w + (size_t)xx) * 4u;
                    r += p[0]; g += p[1]; b += p[2]; n++;
                }
            if (!n) n = 1;
            out[(size_t)y * (size_t)sw + (size_t)x] = (uint16_t)(0x8000u | ((r / n) >> 3) << 10 | ((g / n) >> 3) << 5 | ((b / n) >> 3));
        }
    }
    return 0;
}

int cover_spine_write(const CoverIO *io, const char *path, const uint16_t *px, int sw, int sh)
{
    uint8_t head[8];
    if (!io || !io->write_file || !px || sw <= 0 || sh <= 0) return -1;
    head[0] = 'S'; head[1] = 'P'; head[2] = 'N'; head[3] = '2';
    head[4] = (uint8_t)(sw >> 8); head[5] = (uint8_t)sw; head[6] = (uint8_t)(sh >> 8); head[7] = (uint8_t)sh;
    return io->write_file(io->ctx, path, head, 8, px, (uint32_t)sw * (uint32_t)sh * 2u) == 0 ? 0 : -1;
}

int cover_spine_read(const CoverIO *io, const char *path, uint16_t *out, int sw, int sh)
{
    uint8_t head[8];
    uint32_t n = (uint32_t)sw * (uint32_t)sh * 2u;
    if (!io || !io->read_at || !out || sw <= 0 || sh <= 0) return 0;
    if (io->read_at(io->ctx, path, 0, head, 8) != 8 || memcmp(head, "SPN2", 4) != 0) return 0;
    if (((int)head[4] << 8 | head[5]) != sw || ((int)head[6] << 8 | head[7]) != sh) return 0;
    return io->read_at(io->ctx, path, 8, out, n) == (int)n;
}

/* a .spine file of this version is there */
static int spine_file_ok(const CoverIO *io, const char *path)
{
    uint8_t head[4];
    return io->read_at && io->read_at(io->ctx, path, 0, head, 4) == 4 && memcmp(head, "SPN2", 4) == 0;
}

/* one scan: download, cut, keep. 1 = got it, 0 = not there, -1 = no network */
static int spine_try(CoverDl *d, CoverDlItem *it, const char *kind, const char *reg, const char *id, uint8_t *buf, const char *f)
{
    const CoverIO *io = d->io;
    char url[COVER_URL_MAX], loc[COVER_URL_MAX], tmp[COVER_PATH_MAX];
    uint32_t len = 0;
    int st = 0, hops, png = 0, iw = 0, ih = 0, w = 0, h = 0;
    uint8_t *rgba = NULL;
    uint16_t *px;
    snprintf(url, sizeof(url), COVER_SPINE_URL, kind, reg, id);
    for (hops = 0; hops < 3; hops++) {
        loc[0] = '\0';
        st = d->http(d->http_ctx, url, buf, COVER_DL_MAX_BYTES, &len, loc, sizeof(loc));
        if ((st == 301 || st == 302 || st == 303 || st == 307 || st == 308) && loc[0]) { sf_strlcpy(url, loc, sizeof(url)); continue; }
        break;
    }
    if (st < 0) return -1;
    if (st != 200 || len < 1000 || !is_image(buf, len, &png) || png) return 0;
    cover_image_dims(buf, len, &iw, &ih);
    if (iw * 10 < ih * 14 || cover_image_cmyk(buf, len)) return 0;   /* not a full scan, or the PS3 can't read it */
    snprintf(tmp, sizeof(tmp), "%s/%s.full.jpg", COVER_DL_DIR, id);
    if (io->write_file(io->ctx, tmp, buf, len, "", 0) != 0) return 0;
    if (io->decode(io->ctx, tmp, &w, &h, &rgba) != 0 || !rgba) { if (io->remove) io->remove(io->ctx, tmp); return 0; }
    if (io->remove) io->remove(io->ctx, tmp);
    px = (uint16_t *)malloc((size_t)R_SPINE_W * R_SPINE_H * 2u);
    if (px && cover_spine_cut(rgba, w, h, px, R_SPINE_W, R_SPINE_H) == 0 && cover_spine_write(io, f, px, R_SPINE_W, R_SPINE_H) == 0) {
        free(px); free(rgba);
        log_printf("covers: %s \"%s\": spine from %s (%dx%d)", it->id, it->title, url, w, h);
        return 1;
    }
    free(px); free(rgba);
    return 0;
}

/* the names a game may have in the title list: its own; "AC ..." as
 * "Assassin's Creed ..."; without "Digital" / "Free To Play" at the end */
static int title_variants(const char *t, char out[][128], int max)
{
    static const char *const tails[] = { " Digital Edition", " Digital", " Free To Play", " Free-to-Play" };
    int n = 0, i;
    if (!t[0] || max <= 0) return 0;
    sf_strlcpy(out[n++], t, 128);
    if (n < max && sf_strnicmp(t, "AC ", 3) == 0) snprintf(out[n++], 128, "Assassin's Creed %s", t + 3);
    for (i = 0; i < (int)(sizeof(tails) / sizeof(tails[0])) && n < max; i++) {
        size_t lt = strlen(t), ls = strlen(tails[i]);
        if (lt > ls + 2 && sf_strnicmp(t + lt - ls, tails[i], ls) == 0) {
            sf_strlcpy(out[n], t, 128);
            out[n][lt - ls] = '\0';
            n++;
        }
    }
    return n;
}

/* a PS3 game's spine: GameTDB's full cover scan of its own disc ID, else of
 * the disc releases of the same name (PSN games have no box): the HQ scan in
 * the ID's own region, then in others (1.5.8: a scan is often only in the
 * German or the French set), then the small scan. Cut (centred) and kept as
 * <ID>.spine. 1 = got one */
static int spine_fetch(CoverDl *d, CoverDlItem *it, uint8_t *buf)
{
    static const char *const more[] = { "DE", "FR", "ES", "IT", "AU", "NL" };
    const CoverIO *io = d->io;
    char f[COVER_PATH_MAX], none[COVER_PATH_MAX], ids[8][16], names[4][128];
    int nid = 0, i, j, r, got = 0, nn;
    if (it->plat != PLAT_PS3 || SHAPE(it) != PLAT_PS3 || !id_ok(it->id) || !io->decode || !io->write_file || !io->is_file) return 0;
    snprintf(f, sizeof(f), "%s/%s" COVER_SPINE_EXT, COVER_DL_DIR, it->id);
    snprintf(none, sizeof(none), "%s/%s" COVER_NOSPINE_EXT, COVER_DL_DIR, it->id);
    if (spine_file_ok(io, f)) return 0;                                 /* has it */
    if (d->only_missing && io->is_file(io->ctx, none)) return 0;       /* looked for before */
    if (sf_toupper(it->id[0]) == 'B') sf_strlcpy(ids[nid++], it->id, sizeof(ids[0]));   /* a disc: its own scan first */
    nn = title_variants(it->title, names, 4);
    if (nn > 0) titles_load(d, buf);
    for (j = 0; j < nn && d->titles && nid < 8; j++) {
        char alts[COVER_TITLE_ALTS][16];
        int na = cover_title_alts(d->titles, d->titles_len, it->id, names[j], alts, COVER_TITLE_ALTS), a, k, dup;
        for (a = 0; a < na && nid < 8; a++) {
            if (sf_toupper(alts[a][0]) != 'B') continue;
            for (k = 0, dup = 0; k < nid; k++) if (strcmp(ids[k], alts[a]) == 0) dup = 1;
            if (!dup) sf_strlcpy(ids[nid++], alts[a], sizeof(ids[0]));
        }
    }
    for (i = 0; i < nid && !got && !d->cancel; i++) {          /* its own regions' HQ scans */
        char c3 = (char)sf_toupper(ids[i][2]);
        const char *own[2];
        own[0] = c3 == 'E' ? "EN" : "US"; own[1] = c3 == 'E' ? "US" : "EN";
        for (r = 0; r < 2 && !got; r++) {
            int t = spine_try(d, it, "coverfullHQ", own[r], ids[i], buf, f);
            if (t < 0) return 0;                                         /* no network now: not marked */
            got = t;
        }
    }
    for (i = 0; i < nid && i < 4 && !got && !d->cancel; i++)   /* the other regions' */
        for (r = 0; r < (int)(sizeof(more) / sizeof(more[0])) && !got; r++) {
            int t = spine_try(d, it, "coverfullHQ", more[r], ids[i], buf, f);
            if (t < 0) return 0;
            got = t;
        }
    for (i = 0; i < nid && i < 4 && !got && !d->cancel; i++)   /* the small scans */
        for (r = 0; r < 3 && !got; r++) {
            static const char *const sm[3] = { "US", "EN", "DE" };
            int t = spine_try(d, it, "coverfull", sm[r], ids[i], buf, f);
            if (t < 0) return 0;
            got = t;
        }
    if (got) {
        if (io->remove) io->remove(io->ctx, none);
        return 1;
    }
    if (!d->cancel) io->write_file(io->ctx, none, "", 0, "", 0);
    log_printf("covers: %s \"%s\": no full cover scan for its spine (%d IDs looked at): its cover's edge instead", it->id, it->title, nid);
    return 0;
}

void cover_dl_run(CoverDl *d)
{
    const CoverIO *io = d->io;
    uint8_t *buf = (uint8_t *)malloc(COVER_DL_MAX_BYTES);
    int i, streak = 0, logged_tls = 0, odd = 0;
    char (*urls)[COVER_URL_MAX] = (char (*)[COVER_URL_MAX])malloc((size_t)COVER_DL_URLS * COVER_URL_MAX);
    if (!buf || !urls || !io || !d->http) {
        sf_strlcpy(d->note, "Not enough memory to download", sizeof(d->note));
        free(buf); free(urls);
        __sync_synchronize();
        d->finished = 1;
        return;
    }
    if (io->mkdir) io->mkdir(io->ctx, COVER_DL_DIR);
    log_printf("covers: downloading missing covers (%d games to check)", d->n);
    for (i = 0; i < d->n && !d->cancel; i++) {
        CoverDlItem *it = &d->item[i];
        int nu, got = 0, neterr = 0, offline = 1, min_h = 0;   /* offline: every attempt failed to find its server */
        if (!it->id[0]) discid_read(it->plat, it->path, it->is_dir, io->read_at, io->ctx, it->id, sizeof(it->id));
        if (!id_ok(it->id)) { it->state = DL_NOID; d->n_noid++; goto next; }
        if (SHAPE(it) != it->plat && SHAPE(it) != PLAT_PS3) {   /* 1.4.2: shown as another console */
            if (console_art_exists(io, it->id, SHAPE(it))) { it->state = DL_HAVE; d->n_have++; goto next; }
            it->replacing = 1;                     /* the cover made from its own art goes */
            if (console_art_fetch(d, it, urls, buf, &neterr, &offline, &logged_tls, &odd)) { d->n_console++; got = 1; goto done; }
            it->replacing = 0;
            if (neterr || d->cancel) goto done;
        }
        {   /* 1.2: a cover only from multiMAN's retro packs is looked for online too */
            int kind = art_kind(io, it->plat, SHAPE(it), it->path, it->is_dir, it->size, it->id), hw, hh;
            min_h = 0;
            if (d->only_missing) {                 /* 1.4.1: the start-up check: new games only */
                if (kind != COVER_ART_NONE) { it->state = DL_HAVE; d->n_have++; goto next; }
                if (miss_marked(io, it->id)) { it->state = DL_MISSING; d->n_missing++; goto next; }
            }
            if (kind == COVER_ART_GOOD) {
                /* 1.3.0: a small picture (webMAN's 320x176 XMB icons, 260x300 covers,
                 * GameTDB's 160x184 ones) is looked for again in HD; only a taller
                 * one replaces it */
                if (!cover_art_dims(io, it->plat, it->path, it->is_dir, it->id, &hw, &hh) || hh >= COVER_HD_MIN_H) {
                    it->state = DL_HAVE; d->n_have++; goto next;
                }
                min_h = hh + hh / 3;
                if (hh == 0) log_printf("covers: %s has a cover the PS3 can't show (CMYK) or a wide picture (%dx%d), looking for a box cover", it->id, hw, hh);
                else log_printf("covers: %s has a small cover (%dx%d), looking for a bigger one", it->id, hw, hh);
            }
            it->replacing = kind != COVER_ART_NONE;
        }
        nu = cover_dl_urls(it->plat, it->id, urls, COVER_DL_URLS);
        got = dl_try_urls(d, it, urls, nu, buf, &neterr, &offline, &logged_tls, &odd, min_h);
        if (!got && !neterr && !d->cancel && it->plat == PLAT_PS3 && it->title[0]) {
            /* 1.2.6: the same game under its other IDs */
            char alts[COVER_TITLE_ALTS][16];
            int na, a;
            titles_load(d, buf);
            na = d->titles ? cover_title_alts(d->titles, d->titles_len, it->id, it->title, alts, COVER_TITLE_ALTS) : 0;
            /* 1.3.0: every release's HQ picture first (GameTDB coverHQ: a miss
             * is a quick 404; the US release often has it when Europe's
             * doesn't), then the smaller ones of the first four */
            int pass2;
            for (pass2 = 0; pass2 < 2 && !got; pass2++)
                for (a = 0; a < na && !got && !neterr && !d->cancel; a++) {
                    int nu2 = cover_dl_urls(PLAT_PS3, alts[a], urls, COVER_DL_URLS), hq = 0, u;
                    for (u = 0; u < nu2; u++) if (strstr(urls[u], "/coverHQ/")) hq = u + 1;
                    if (pass2 == 0) got = dl_try_urls(d, it, urls, hq, buf, &neterr, &offline, &logged_tls, &odd, min_h);
                    else if (a < 4) got = dl_try_urls(d, it, urls + hq, nu2 - hq > 3 ? 3 : nu2 - hq, buf, &neterr, &offline, &logged_tls, &odd, min_h);
                    if (got) { d->n_by_title++; log_printf("covers: %s \"%s\": the cover of %s (same title)", it->id, it->title, alts[a]); }
                }
        }
    done:
        if (got) {
            d->n_got++; streak = 0;
            if (it->replacing) d->n_replaced++;
            miss_mark(io, it->id, 0);
            if (io->cache_dir && io->remove) {             /* forget "this game has no cover" */
                char stem[COVER_PATH_MAX], f[COVER_PATH_MAX + 8];
                cover_cache_stem(io->cache_dir, SHAPE(it), it->path, it->size, stem, sizeof(stem));
                snprintf(f, sizeof(f), "%s.none", stem);
                io->remove(io->ctx, f);
                if (it->replacing) {                       /* 1.2: and the cover made from the pack */
                    snprintf(f, sizeof(f), "%s.cvr", stem);
                    io->remove(io->ctx, f);
                }
            }
            it->state = DL_GOT;                            /* after the old cover is gone */
        } else if (neterr) {
            it->state = DL_ERROR; d->n_error++;
            /* 0.9.3: give up early only when nothing can be reached at all (no
             * internet); a site failing (one console's covers) doesn't stop the rest */
            if (offline) streak++; else streak = 0;
            if (streak >= 3 && d->n_got == 0) {
                sf_strlcpy(d->note, "Couldn't reach the cover sites. Is the PS3 online?", sizeof(d->note));
                i++;
                __sync_synchronize();
                d->pos = i;
                break;
            }
        } else if (it->replacing) {
            it->state = DL_HAVE; d->n_have++; streak = 0;  /* 1.2: keeps its pack cover */
        } else {
            it->state = DL_MISSING; d->n_missing++; streak = 0;
            if (!d->cancel) miss_mark(io, it->id, 1);      /* 1.4.1: the start-up check skips it */
        }
    next:
        /* 1.5.4: a PS3 game's own spine, from its full cover scan */
        if (!d->cancel && it->state != DL_ERROR && it->state != DL_NOID && spine_fetch(d, it, buf)) { it->spine_got = 1; d->n_spines++; }
        __sync_synchronize();
        d->pos = i + 1;
    }
    /* once more: a cover thread may have marked a game "none" meanwhile */
    if (io->cache_dir && io->remove)
        for (i = 0; i < d->pos; i++) {
            char stem[COVER_PATH_MAX], f[COVER_PATH_MAX + 8];
            if (d->item[i].state != DL_GOT) continue;
            cover_cache_stem(io->cache_dir, SHAPE(&d->item[i]), d->item[i].path, d->item[i].size, stem, sizeof(stem));
            snprintf(f, sizeof(f), "%s.none", stem);
            io->remove(io->ctx, f);
        }
    free(d->titles); d->titles = NULL; d->titles_len = 0;
    for (i = 0; i < PLAT_COUNT; i++) { free(d->clist[i]); d->clist[i] = NULL; d->clist_len[i] = 0; }
    if (d->n_spines) log_printf("covers: %d PS3 spines cut from full cover scans", d->n_spines);
    log_printf("covers: download done: %d added (%d of them replacing small covers, %d through the same title), %d not found online, %d already had one, %d with no title ID, %d failed%s%s",
               d->n_got, d->n_replaced, d->n_by_title, d->n_missing, d->n_have, d->n_noid, d->n_error, d->tls_needed ? " (some sources need HTTPS)" : "",
               d->cancel ? " (stopped)" : "");
    free(buf); free(urls);
    __sync_synchronize();
    d->finished = 1;
}

void cover_worker_main(void *arg)
{
    CoverLoader *L = (CoverLoader *)arg;
    L->running = 1;
    while (!L->quit) {
        if (!cover_worker_step(L) && L->io.sleep_ms) L->io.sleep_ms(L->io.ctx, 5);
    }
    log_printf("covers: worker stopped (%d from cache, %d from art, %d without a cover)", L->n_cache, L->n_art, L->n_none);
    L->running = 0;
}

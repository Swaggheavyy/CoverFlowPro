/* preview.c - host tool: runs the real core (app + layout + ui) against the
 * software rasterizer and writes PPM frames (converted to PNG by
 * the preview rule in Makefile.host). Simulates the PS3 mapping: Tiny3D's 848x512 virtual space
 * stretched to 1280x720 / 1920x1080, exactly like the console build. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "render_soft.h"
#include "../../src/core/app.h"
#include "../../src/core/log.h"
#include "../../src/core/title.h"
#include "../../src/core/ui.h"
#include "../../src/core/render.h"
#include "../../src/core/util.h"
#include "../../src/core/stage.h"
#include "../../src/core/bgthumb.h"
#include "../../src/core/spines.h"
#include <math.h>

static Library g_lib;
static App g_app;
static unsigned char g_scratch[UI_SCRATCH_BYTES];
static const char *g_outdir = "preview";
static const float DT = 1.0f / 60.0f;

/* ---- 1.3.0: the Web tab, with saved pages instead of the internet ------
 * SF_PREVIEW_WEB = a folder with ddg_html.html, bing_img.html, wh.json and
 * wiki.html (real answers). Pictures are drawn gradients. */
static const char *g_web_dir;
static char g_osk_text[128];
static int g_osk_state;

static int file_into(const char *name, uint8_t *buf, uint32_t cap, uint32_t *len)
{
    char path[512];
    FILE *f;
    size_t n;
    snprintf(path, sizeof(path), "%s/%s", g_web_dir ? g_web_dir : ".", name);
    f = fopen(path, "rb");
    if (!f) return 404;
    n = fread(buf, 1, cap - 1, f);
    fclose(f);
    *len = (uint32_t)n;
    return 200;
}

static int pv_get(const char *url, const char *headers, uint8_t *buf, uint32_t cap, uint32_t *len,
                  char *final_url, size_t fu_cap, char *ctype, size_t ct_cap)
{
    (void)headers;
    *len = 0;
    if (final_url && fu_cap) snprintf(final_url, fu_cap, "%s", url);
    if (ctype && ct_cap) snprintf(ctype, ct_cap, "text/html");
    if (strstr(url, "duckduckgo.com/html")) return file_into("ddg_html.html", buf, cap, len);
    if (strstr(url, "bing.com/images")) return file_into("bing_img.html", buf, cap, len);
    if (strstr(url, "commons.wikimedia.org")) return file_into("commons.json", buf, cap, len);
    if (strstr(url, "api.openverse.org")) return file_into("openverse.json", buf, cap, len);
    if (strstr(url, "wallhaven.cc/api")) return file_into("wh.json", buf, cap, len);
    if (strstr(url, "bing.net/th") || strstr(url, ".jpg") || strstr(url, ".png") || strstr(url, ".jpeg")) {
        static const uint8_t jpg[] = { 0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 'J', 'F', 0xFF, 0xC0, 0x00, 0x11, 0x08,
                                       0x08, 0x70, 0x0F, 0x00, 0x03, 0, 0, 0, 0 };     /* 3840x2160 */
        memcpy(buf, jpg, sizeof(jpg));
        *len = sizeof(jpg);
        if (ctype && ct_cap) snprintf(ctype, ct_cap, "image/jpeg");
        return 200;
    }
    return file_into("wiki.html", buf, cap, len);
}

static int pv_web_decode(const char *path, int max_w, int max_h, int *w, int *h, uint8_t **rgba)
{
    int x, y, ww = max_w, hh = max_h * 9 / 16 < max_h ? (max_w * 9 / 16 < max_h ? max_w * 9 / 16 : max_h) : max_h;
    unsigned seed = 0;
    const char *c;
    uint8_t *p;
    for (c = path; *c; c++) seed = seed * 31u + (unsigned char)*c;
    p = (uint8_t *)malloc((size_t)ww * hh * 4u);
    if (!p) return -1;
    for (y = 0; y < hh; y++)
        for (x = 0; x < ww; x++) {
            uint8_t *q = p + ((size_t)y * ww + x) * 4u;
            float fx = (float)x / ww, fy = (float)y / hh;
            q[0] = (uint8_t)(40 + 120 * fy + (seed & 63));
            q[1] = (uint8_t)(70 + 100 * (1.0f - fy) * fx + ((seed >> 6) & 63));
            q[2] = (uint8_t)(110 + 120 * (1.0f - fx));
            q[3] = 255;
        }
    *w = ww; *h = hh; *rgba = p;
    return 0;
}

static int pv_write(const char *path, const void *data, uint32_t len) { (void)path; (void)data; (void)len; return 0; }
static int pv_read(const char *path, uint8_t *buf, uint32_t cap)
{
    static const uint8_t jpg[] = { 0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 'J', 'F', 0xFF, 0xC0, 0x00, 0x11, 0x08,
                                   0x08, 0x70, 0x0F, 0x00, 0x03, 0, 0, 0, 0 };
    /* 1.4.1: Saved Sites */
    static const char sites[] = "# Cover Flow Pro: Saved Sites\n"
        "http://ps3.example.com\tHOMEBREW MENU\n"
        "https://www.psdevwiki.com/ps3/\tPS3 Developer wiki\n"
        "https://github.com/aldostools/webMAN-MOD\twebMAN MOD\n";
    if (strcmp(path, "/pv/sites.txt") == 0) {
        if (cap < sizeof(sites)) return -1;
        memcpy(buf, sites, sizeof(sites) - 1);
        return (int)sizeof(sites) - 1;
    }
    if (cap < sizeof(jpg)) return -1;
    memcpy(buf, jpg, sizeof(jpg));
    return (int)sizeof(jpg);
}
static int pv_osk_open(const char *title, const char *initial) { (void)title; (void)initial; g_osk_state = 1; return 0; }
static int pv_osk_poll(char *out, size_t cap)
{
    if (g_osk_state != 1) return -1;
    g_osk_state = 0;
    snprintf(out, cap, "%s", g_osk_text);
    return 1;
}
static WebHost g_pv_web;

static int fake_list(void *ctx, const char *dir, FsEntry *out, int max)
{
    /* no game folders -> the demo library. 1.4.0: a few pretend drives and
     * files for the File Manager, and background pictures for the carousel */
    static const struct { const char *dir, *name; int is_dir; uint64_t size; } k[] = {
        { "/", "dev_hdd0", 1, 0 }, { "/", "dev_usb000", 1, 0 }, { "/", "dev_bdvd", 1, 0 }, { "/", "app_home", 1, 0 },
        { "/dev_hdd0", "game", 1, 0 }, { "/dev_hdd0", "packages", 1, 0 }, { "/dev_hdd0", "PS3ISO", 1, 0 },
        { "/dev_hdd0", "tmp", 1, 0 }, { "/dev_hdd0", "music", 1, 0 }, { "/dev_hdd0", "vsh", 1, 0 },
        { "/dev_hdd0/packages", "Cover Flow Pro 1.4.0.pkg", 0, 1512000 }, { "/dev_hdd0/packages", "Retro Arcade Pack.pkg", 0, 734003200 },
        { "/dev_hdd0/packages", "wallpaper.jpg", 0, 2457600 }, { "/dev_hdd0/packages", "notes.txt", 0, 812 },
        { "/dev_hdd0/packages", "theme song.mp3", 0, 4194304 }, { "/dev_hdd0/packages", "Game Backup.iso", 0, 7516192768ull },
        { "/pvbg", "Aurora Lake.jpg", 0, 900000 }, { "/pvbg", "City Night.jpg", 0, 900000 }, { "/pvbg", "Desert Dunes.png", 0, 900000 },
        { "/pvbg", "Forest Path.jpg", 0, 900000 },
        { "/pvbg", "Y2K - Liquid Chrome.jpg", 0, 125000 }, { "/pvbg", "Aero - Bubbles.jpg", 0, 200000 },   /* 1.6.0: the themes' */
        { "/pvbg", "Y2K - Cyber Grid.jpg", 0, 1 }, { "/pvbg", "Y2K - Holo Bubbles.jpg", 0, 1 }, { "/pvbg", "Y2K - Tech Rings.jpg", 0, 1 },
        { "/pvbg", "Aero - Sky Meadow.jpg", 0, 1 }, { "/pvbg", "Aero - Aurora.jpg", 0, 1 }, { "/pvbg", "Aero - Glass Waves.jpg", 0, 1 },
    };
    int n = 0, i;
    (void)ctx;
    for (i = 0; i < (int)(sizeof(k) / sizeof(k[0])) && n < max; i++) {
        if (strcmp(k[i].dir, dir) != 0) continue;
        memset(&out[n], 0, sizeof(out[n]));
        snprintf(out[n].name, sizeof(out[n].name), "%s", k[i].name);
        out[n].is_dir = k[i].is_dir;
        out[n].size = k[i].size;
        n++;
    }
    return n > 0 ? n : -1;
}

/* 1.4.0: a made-up landscape per picture (the carousel's thumbnails, the background) */
static void pv_paint(const char *path, int w, int h, unsigned char *rgba)
{
    unsigned hsh = 2166136261u;
    const char *c;
    int x, y;
    float sky0[3], sky1[3], hill[3];
    for (c = path; *c; c++) hsh = (hsh ^ (unsigned char)*c) * 16777619u;
    sky0[0] = (float)(hsh & 255); sky0[1] = (float)((hsh >> 8) & 255); sky0[2] = 120.0f + (float)((hsh >> 16) & 127);
    sky1[0] = 255.0f - sky0[0] * 0.5f; sky1[1] = 160.0f; sky1[2] = 200.0f - sky0[2] * 0.3f;
    hill[0] = 20.0f + (float)((hsh >> 4) & 63); hill[1] = 40.0f + (float)((hsh >> 12) & 95); hill[2] = 30.0f + (float)((hsh >> 20) & 63);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            unsigned char *p = rgba + ((size_t)y * w + x) * 4u;
            float fy = (float)y / (float)h, fx = (float)x / (float)w;
            float ridge = 0.62f + 0.08f * sinf(fx * 9.0f + (float)(hsh & 7)) + 0.04f * sinf(fx * 23.0f);
            float dx = fx - 0.70f, dy = fy - 0.30f, sun = (dx * dx * 3.2f + dy * dy) < 0.006f ? 1.0f : 0.0f;
            int k2;
            for (k2 = 0; k2 < 3; k2++) {
                float v = fy > ridge ? hill[k2] * (1.2f - fy * 0.4f) : sky0[k2] + (sky1[k2] - sky0[k2]) * fy;
                if (sun > 0.0f && fy <= ridge) v = 255.0f;
                p[k2] = (unsigned char)(v < 0.0f ? 0.0f : v > 255.0f ? 255.0f : v);
            }
            p[3] = 255;
        }
}

/* 1.6.0: a real picture if there's one ($SF_PREVIEW_THEMES/<name>.rgba,
 * 640 x 360, made from pkgfiles/USRDIR/themes), scaled to w x h */
static int pv_real(const char *path, int w, int h, unsigned char *rgba)
{
    static unsigned char src[640 * 360 * 4];
    const char *dir = getenv("SF_PREVIEW_THEMES"), *base = strrchr(path, '/');
    char fn[512], nm[256];
    FILE *f;
    int x, y;
    char *dot;
    if (!dir || !base) return 0;
    snprintf(nm, sizeof(nm), "%s", base + 1);
    dot = strrchr(nm, '.');
    if (dot) *dot = '\0';
    snprintf(fn, sizeof(fn), "%s/%s.rgba", dir, nm);
    f = fopen(fn, "rb");
    if (!f) return 0;
    if (fread(src, 1, sizeof(src), f) != sizeof(src)) { fclose(f); return 0; }
    fclose(f);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) memcpy(rgba + ((size_t)y * w + x) * 4u, src + ((size_t)(y * 360 / h) * 640 + (size_t)(x * 640 / w)) * 4u, 4);
    return 1;
}

static int pv_thumb(const char *path, int w, int h, unsigned char *rgba) { if (!pv_real(path, w, h, rgba)) pv_paint(path, w, h, rgba); return 0; }

static int pv_bg_load(const char *path)
{
    static unsigned char px[640 * 360 * 4];
    if (!pv_real(path, 640, 360, px)) pv_paint(path, 640, 360, px);
    {   /* 1.6.3: as the PS3 does (ps3_tabimg.c) */
        int x, y, n0 = 0, n1 = 0;
        double s0 = 0.0, s1 = 0.0;
        for (y = 0; y < 360; y += 2) {
            if (y >= 61 && y < 310) continue;
            for (x = 0; x < 640; x += 3) {
                const unsigned char *q = px + ((size_t)y * 640 + (size_t)x) * 4u;
                double l = (0.299 * q[0] + 0.587 * q[1] + 0.114 * q[2]) / 255.0;
                if (y < 61) { s0 += l; n0++; } else { s1 += l; n1++; }
            }
        }
        ui_set_background_luma((float)(s0 / n0), (float)(s1 / n1));
    }
    if (r_texture_upload_rgba(TEX_BG_IMAGE, 640, 360, px) != 0) return -1;
    ui_set_background_image(TEX_BG_IMAGE);
    return 0;
}

static void set_screen(int pw, int ph)
{
    Screen s;
    s.W = 848.0f; s.H = 512.0f;
    s.pa = ((float)pw / 848.0f) / ((float)ph / 512.0f);
    s.px = (float)ph / 512.0f;
    d_set_screen(&s);
    soft_init(pw, ph, s.W, s.H);
}

static void render(const char *name, int pw, int ph)
{
    char path[512];
    set_screen(pw, ph);
    g_soft_vertex_count = 0;
    g_soft_pixel_count = 0;
    ui_draw(&g_app);
    snprintf(path, sizeof(path), "%s/%s.ppm", g_outdir, name);
    if (soft_write_ppm(path) != 0) fprintf(stderr, "cannot write %s\n", path);
    printf("wrote %s (%ld vertices, fill %.2f screens)\n", path, g_soft_vertex_count, (double)g_soft_pixel_count / ((double)pw * (double)ph));
#ifdef SF_FILL_PROFILE
    {   /* where the fill went (build with -DSF_FILL_PROFILE -no-pie; resolve the addresses with addr2line) */
        extern void *g_fp_site[][3]; extern long g_fp_px[]; extern int g_fp_n;
        int i;
        for (i = 0; i < g_fp_n; i++) {
            double sc = (double)g_fp_px[i] / ((double)pw * (double)ph);
            if (sc >= 0.04) printf("  fill %.2f %p %p %p\n", sc, g_fp_site[i][0], g_fp_site[i][1], g_fp_site[i][2]);
            g_fp_px[i] = 0;
        }
    }
#endif
    set_screen(1280, 720);
}

static void step(uint32_t held, float secs)
{
    int n = (int)(secs / DT + 0.5f), i;
    for (i = 0; i < n; i++) { app_update(&g_app, held, DT); ui_update_targets(&g_app); }
}

static void press(uint32_t b) { app_update(&g_app, b, DT); ui_update_targets(&g_app); app_update(&g_app, 0, DT); ui_update_targets(&g_app); }

/* ---- synthetic cover art (original abstract designs, no real box art) ---- */
static int pv_is_file(void *ctx, const char *path)
{
    (void)ctx;
    /* "<game>.JPG" beside the game for 4 of every 5 games */
    return strstr(path, "/") == NULL && sf_ends_with_i(path, ".JPG") && (sf_hash(path) % 5u) != 0;
}

/* 1.5.4: a picture from a raw RGBA dump ("w h\n" then the pixels); NULL = none */
static uint8_t *pv_read_rgba(const char *fn, int *w, int *h)
{
    FILE *f = fopen(fn, "rb");
    uint8_t *px = NULL;
    *w = *h = 0;
    if (f && fscanf(f, "%d %d", w, h) == 2 && fgetc(f) == '\n' && *w > 0 && *h > 0) {
        px = (uint8_t *)malloc((size_t)*w * (size_t)*h * 4u);
        if (px && fread(px, 1, (size_t)*w * (size_t)*h * 4u, f) != (size_t)*w * (size_t)*h * 4u) { free(px); px = NULL; }
    }
    if (f) fclose(f);
    return px;
}

static int pv_decode(void *ctx, const char *path, int *w, int *h, uint8_t **rgba)
{
    uint32_t hs = sf_hash(path);
    float hue = (float)(hs & 0xFFFF) / 65535.0f, hue2 = hue + 0.18f + (float)((hs >> 16) & 255) / 900.0f;
    int x, y, W = 520, H = 740;
    (void)ctx;
    {
        /* shape like real covers of the game's platform */
        int t, i, plat = PLAT_PS2;
        size_t n = strlen(path) - 4;   /* without ".JPG" */
        for (t = 0; t < PLAT_COUNT; t++)
            for (i = 0; i < g_lib.tab[t].count; i++) {
                const char *gp = lib_path(&g_lib, &g_lib.tab[t].games[i]);
                if (strncmp(gp, path, n) == 0) plat = t;
            }
        if (plat == PLAT_PS1) { W = 600; H = 600; }
        else if (plat == PLAT_PS3) { W = 520; H = 605; }
        if (getenv("SF_PREVIEW_ART")) {   /* 1.5.4: a real cover for every game of a console (<dir>/ps3_front.rgba) */
            char fn[512];
            static const char *const pn[3] = { "ps1", "ps2", "ps3" };
            {   /* 1.6.5: the game's own cover, by its file name (<dir>/<ps1|ps2|ps3>/<name>.rgba) */
                const char *b = strrchr(path, '/');
                int bl;
                b = b ? b + 1 : path;
                if (strncmp(b, "demo:", 5) == 0) b += 5;   /* the demo library's games */
                bl = (int)strlen(b) - 4;
                if (getenv("SF_PREVIEW_LOG_COVERS")) fprintf(stderr, "cover\t%s\t%.*s\n", pn[plat], bl, b);
                snprintf(fn, sizeof(fn), "%s/%s/%.*s.rgba", getenv("SF_PREVIEW_ART"), pn[plat], bl, b);
                if ((*rgba = pv_read_rgba(fn, w, h)) != NULL) return 0;
            }
            snprintf(fn, sizeof(fn), "%s/%s_front_%u.rgba", getenv("SF_PREVIEW_ART"), pn[plat], (unsigned)(hs % 8u));
            if ((*rgba = pv_read_rgba(fn, w, h)) != NULL) return 0;   /* 1.5.8: several real covers */
            snprintf(fn, sizeof(fn), "%s/%s_front.rgba", getenv("SF_PREVIEW_ART"), pn[plat]);
            if ((*rgba = pv_read_rgba(fn, w, h)) != NULL) return 0;
        }
    }
    *rgba = (uint8_t *)malloc((size_t)W * H * 4);
    if (!*rgba) return -1;
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            float fy = (float)y / (float)H, fx = (float)x / (float)W;
            uint32_t c = sf_col_mix(sf_hsv(hue, 0.65f, 0.95f, 255), sf_hsv(hue2, 0.80f, 0.30f, 255), fy);
            float dx = fx - 0.62f, dy = fy - 0.38f;
            uint8_t *q = *rgba + ((size_t)y * W + x) * 4;
            if (dx * dx + dy * dy < 0.07f) c = sf_col_mix(c, sf_hsv(hue + 0.5f, 0.5f, 1.0f, 255), 0.55f);
            if (fabsf((fx + fy) - 1.15f) < 0.05f) c = sf_col_mix(c, 0xFFFFFFFFu, 0.7f);
            if (fy < 0.14f) c = sf_col_mix(c, 0x101010FFu, 0.75f);          /* banner strip */
            q[0] = (uint8_t)(c >> 24); q[1] = (uint8_t)(c >> 16); q[2] = (uint8_t)(c >> 8); q[3] = 255;
        }
    *w = W; *h = H;
    return 0;
}

static CoverLoader g_pv_loader;

static void pv_covers_on(int on)
{
    int t, i;
    for (t = 0; t < PLAT_COUNT; t++)
        for (i = 0; i < g_lib.tab[t].count; i++) {
            /* sample years for the preview (demo games have no title IDs) */
            g_lib.tab[t].games[i].year = on ? (uint16_t)(1996 + t * 4 + (int)(sf_hash(lib_title(&g_lib, &g_lib.tab[t].games[i])) % 7u)) : 0;
            if (on) g_lib.tab[t].games[i].flags &= (uint8_t)~GAME_DEMO;
            else g_lib.tab[t].games[i].flags |= GAME_DEMO;
        }
    g_app.host.covers = on ? &g_pv_loader : NULL;
    g_app.covers.load = NULL;
    cc_invalidate(&g_app.covers);
    if (on) {
        CoverIO io;
        memset(&io, 0, sizeof(io));
        io.is_file = pv_is_file;
        io.decode = pv_decode;
        io.pixels = r_cover_pixels;
        io.spine_pixels = r_spine_pixels;
        cover_loader_init(&g_pv_loader, &io);
        cc_init(&g_app.covers, CC_DEFAULT_BUDGET, NULL, NULL);
        g_app.covers.load = app_cover_loader();
        g_app.covers.user = &g_app;
    }
}

/* 1.5.4: the PS3 games' own spines (<SF_PREVIEW_ART>/ps3_spine.rgba, R_SPINE_W x
 * R_SPINE_H) into their cover slots' spine textures, as the cover worker does */
static void pv_spines(void)
{
    static uint8_t *sp;
    static int sw, sh, tried;
    int s;
    if (!tried) {
        char fn[512];
        tried = 1;
        if (getenv("SF_PREVIEW_ART")) {
            snprintf(fn, sizeof(fn), "%s/ps3_spine.rgba", getenv("SF_PREVIEW_ART"));
            sp = pv_read_rgba(fn, &sw, &sh);
        }
    }
    if (!sp || sw != R_SPINE_W || sh != R_SPINE_H) return;
    for (s = 0; s < CC_MAX_SLOTS; s++) {
        CcSlot *cs = &g_app.covers.slot[s];
        uint16_t *dst = r_spine_pixels(s);
        int i;
        if (cs->state != CC_READY || cs->tex < 0 || cs->tab < 0 || cs->index < 0 || !dst) continue;
        if (cs->index >= g_lib.tab[cs->tab].count || app_game_plat(cs->tab, &g_lib.tab[cs->tab].games[cs->index]) != PLAT_PS3) continue;
        for (i = 0; i < sw * sh; i++)
            dst[i] = (uint16_t)(0x8000u | ((uint16_t)(sp[i * 4] >> 3) << 10) | ((uint16_t)(sp[i * 4 + 1] >> 3) << 5) | (uint16_t)(sp[i * 4 + 2] >> 3));
        r_spine_define(s, sw, sh);
        cs->spine_tex = TEX_SPINE0 + s;
    }
}

/* 1.5.1: case images from raw RGBA dumps ("w h\n" then the pixels) in dir; 0 = none */
static int pv_load_cases(const char *dir)
{
    static const float geo[3][6] = { { 275, 250, 30, 5, 240, 240 }, { 270, 390, 0, 10, 260, 370 }, { 270, 340, 0, 30, 260, 300 } };
    int p, loaded = 0;
    for (p = 0; dir && p < 3; p++) {
        char fn[512];
        FILE *f;
        int w = 0, h = 0;
        snprintf(fn, sizeof(fn), "%s/ps%d.rgba", dir, p + 1);
        f = fopen(fn, "rb");
        if (f && fscanf(f, "%d %d", &w, &h) == 2 && fgetc(f) == '\n' && w > 0 && h > 0) {
            unsigned char *px = (unsigned char *)malloc((size_t)w * h * 4);
            if (px && fread(px, 1, (size_t)w * h * 4, f) == (size_t)w * h * 4 && (spines_round_case(px, w, h, p), 1) &&
                r_texture_upload_rgba(TEX_CASE_PS1 + p, w, h, px) == 0) {
                float wr = spines_case_aspect(p) * (float)h;   /* 1.5.4: as the PS3 build: the real case's shape */
                layout_set_case_image(p, wr, (float)h, geo[p][2] / geo[p][0] * wr, geo[p][3] / geo[p][1] * h,
                                      geo[p][4] / geo[p][0] * wr, geo[p][5] / geo[p][1] * h);
                ui_set_case_image(p, TEX_CASE_PS1 + p);
                loaded++;
            }
            free(px);
        }
        if (f) fclose(f);
    }
    return loaded;
}

/* frames with the worker keeping up (it is ~10x faster than real time here) */
static void step_covers(float secs)
{
    int n = (int)(secs / DT + 0.5f), i;
    for (i = 0; i < n; i++) {
        app_update(&g_app, 0, DT);
        ui_update_targets(&g_app);
        cover_worker_step(&g_pv_loader);
        cover_worker_step(&g_pv_loader);
    }
}

static int load_raw(const char *path, int tex, int *ow, int *oh)
{
    FILE *f = path ? fopen(path, "rb") : NULL;
    int w = 0, h = 0, ok = -1;
    if (f && fscanf(f, "%d %d", &w, &h) == 2 && fgetc(f) == '\n' && w > 0 && h > 0) {
        unsigned char *px = (unsigned char *)malloc((size_t)w * h * 4);
        if (px && fread(px, 1, (size_t)w * h * 4, f) == (size_t)w * h * 4 && r_texture_upload_rgba(tex, w, h, px) == 0) ok = 0;
        free(px);
    }
    if (f) fclose(f);
    if (ow) *ow = w;
    if (oh) *oh = h;
    return ok;
}

/* a brightness dump kept in memory (the Stage sources) */
static unsigned char *read_raw_gray(const char *path, int *ow, int *oh)
{
    FILE *f = path ? fopen(path, "rb") : NULL;
    unsigned char *px = NULL;
    int w = 0, h = 0;
    if (f && fscanf(f, "%d %d", &w, &h) == 2 && fgetc(f) == '\n' && w > 0 && h > 0) {
        px = (unsigned char *)malloc((size_t)w * h);
        if (px && fread(px, 1, (size_t)w * h, f) != (size_t)w * h) { free(px); px = NULL; }
    }
    if (f) fclose(f);
    *ow = w; *oh = h;
    return px;
}

/* raw dump of an alpha (brightness) image: "w h\n" + w*h bytes */
static int load_raw_alpha(const char *path, int tex, int hi_tex)
{
    FILE *f = path ? fopen(path, "rb") : NULL;
    int w = 0, h = 0, ok = -1;
    if (f && fscanf(f, "%d %d", &w, &h) == 2 && fgetc(f) == '\n' && w > 0 && h > 0) {
        unsigned char *px = (unsigned char *)malloc((size_t)w * h * 2);
        if (px && fread(px, 1, (size_t)w * h, f) == (size_t)w * h && r_texture_upload_alpha(tex, w, h, px) == 0) {
            stage_highlight(px, w * h, px + (size_t)w * h);
            if (r_texture_upload_alpha(hi_tex, w, h, px + (size_t)w * h) == 0) ui_set_stage_highlight(hi_tex);
            ok = 0;
        }
        free(px);
    }
    if (f) fclose(f);
    return ok;
}

static int find_title(int plat, const char *t)
{
    const GameList *gl = &g_lib.tab[plat];
    int i;
    for (i = 0; i < gl->count; i++) if (strcmp(lib_title(&g_lib, &gl->games[i]), t) == 0) return i;
    return 0;
}

int main(int argc, char **argv)
{
    g_app_demo_library = 1;   /* 1.3.0: these use the demo library */
    AppHost host;
    int guard = 0;
    if (argc > 1) g_outdir = argv[1];
    log_set_echo(0);
    set_screen(1280, 720);
    if (ui_upload_textures(g_scratch, sizeof(g_scratch)) != 0) { fprintf(stderr, "texture upload failed\n"); return 1; }
    memset(&host, 0, sizeof(host));
    host.fs_list = fake_list;
    host.bg_dir = "/pvbg";                 /* 1.4.0: the Background carousel's pictures */
    host.bg_thumb = pv_thumb;
    host.load_bg_image = pv_bg_load;
    g_web_dir = getenv("SF_PREVIEW_WEB");
    memset(&g_pv_web, 0, sizeof(g_pv_web));
    g_pv_web.get = pv_get; g_pv_web.decode = pv_web_decode; g_pv_web.write_file = pv_write; g_pv_web.read_file = pv_read;
    g_pv_web.osk_open = pv_osk_open; g_pv_web.osk_poll = pv_osk_poll;
    g_pv_web.dir = "/tmp"; g_pv_web.bg_dir = "/tmp";
    g_pv_web.sites_path = "/pv/sites.txt";        /* 1.4.1 */
    host.web = &g_pv_web;
    host.osk_open = pv_osk_open;           /* 1.5.0: Search */
    host.osk_poll = pv_osk_poll;
    app_init(&g_app, &g_lib, &host);
    if (getenv("SF_PREVIEW_ANIM")) {      /* 1.6.1: each theme picture, animated: three moments */
        static const char *const k[8] = { "Y2K - Liquid Chrome.jpg", "Y2K - Cyber Grid.jpg", "Y2K - Holo Bubbles.jpg", "Y2K - Tech Rings.jpg",
                                          "Aero - Sky Meadow.jpg", "Aero - Bubbles.jpg", "Aero - Aurora.jpg", "Aero - Glass Waves.jpg" };
        int i, f;
        char nm[64];
        step(0, LOAD_MIN_TIME + 2.0f);
        while (g_app.mode != MODE_FLOW && guard++ < 100000) step(0, DT);
        step(0, 4.0f);
        g_app.music_card_t = g_app.music_card_len;
        g_app.settings.hide_ui = 1;
        for (i = 0; i < 8; i++) {
            {   /* picked as the Background carousel picks: it loads once the carousel rests */
                int j;
                for (j = 0; j < g_app.nbg_files; j++)
                    if (strcmp(g_app.bg_files[j], k[i]) == 0) {
                        g_app.bg_pick = BG_NSTYLES + j; g_app.bg_pick_t = g_app.time - 10.0; g_app.bg_pend = 1;
                    }
            }
            step(0, 1.5f);
            for (f = 0; f < 3; f++) {
                snprintf(nm, sizeof(nm), "98_anim_%d_%d", i, f);
                render(nm, 960, 540);
                step(0, 1.6f);
            }
        }
        return 0;
    }
    if (getenv("SF_PREVIEW_160")) {       /* 1.6.0: the Theme, Sound Style and Music rows; the two themes */
        int k;
        step(0, LOAD_MIN_TIME + 2.0f);
        while (g_app.mode != MODE_FLOW && guard++ < 100000) step(0, DT);
        step(0, 4.0f);
        g_app.music_card_t = g_app.music_card_len;
        press(SFB_TRIANGLE); step(0, 0.6f);
        press(SFB_DOWN); press(SFB_CROSS); step(0, 0.6f);   /* Flow Settings > Flow Settings: Theme first */
        render("97a_settings_theme", 1280, 720);
        press(SFB_RIGHT);                                   /* Y2K */
        for (k = 0; k < 6; k++) { ui_draw(&g_app); step(0, 0.1f); }
        step(0, 1.5f);
        render("97b_theme_y2k_drawer", 1280, 720);
        for (k = 0; k < 9; k++) press(SFB_DOWN);
        step(0, 0.6f);
        render("97c_settings_sound", 1280, 720);
        press(SFB_CIRCLE); step(0, 0.3f); press(SFB_CIRCLE); step(0, 1.2f);
        g_app.music_card_t = g_app.music_card_len;
        render("97d_theme_y2k", 1280, 720);
        press(SFB_TRIANGLE); step(0, 0.6f);
        press(SFB_DOWN); press(SFB_CROSS); step(0, 0.6f);
        for (k = 0; k < 16 && g_app.row > 0; k++) press(SFB_UP);   /* not past the first row (the round buttons) */
        press(SFB_RIGHT);                                   /* Frutiger Aero */
        for (k = 0; k < 6; k++) { ui_draw(&g_app); step(0, 0.1f); }
        step(0, 1.0f);
        press(SFB_CIRCLE); step(0, 0.3f); press(SFB_CIRCLE); step(0, 1.2f);
        g_app.music_card_t = g_app.music_card_len;
        render("97e_theme_aero", 1280, 720);
        return 0;
    }
    if (getenv("SF_PREVIEW_INTRO_VIDEO")) {   /* 1.6.2: the intro at 30 frames a second, from its start (for a video with its sound) */
        int k;
        char nm[64];
        while (g_app.load_t < 2.0f && guard++ < 100000) { app_update(&g_app, 0, DT / 4.0f); ui_update_targets(&g_app); }
        ui_draw(&g_app);
        for (k = 0; k < 195; k++) {
            while (g_app.load_t < 2.0f + (float)k / 30.0f && g_app.mode == MODE_LOADING && guard++ < 100000) { app_update(&g_app, 0, 1.0f / 120.0f); ui_update_targets(&g_app); }
            if (g_app.mode != MODE_LOADING) { app_update(&g_app, 0, 1.0f / 30.0f); ui_update_targets(&g_app); }
            snprintf(nm, sizeof(nm), "vid_%03d", k);
            render(nm, 960, 540);
        }
        return 0;
    }
    if (getenv("SF_PREVIEW_INTRO")) {   /* 1.6.0: the title's code rain, frame by frame */
        static const float at[] = { 0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 3.6f, 4.3f };
        int k;
        char nm[64];
        while (g_app.load_t < 2.0f && guard++ < 100000) { app_update(&g_app, 0, DT / 4.0f); ui_update_targets(&g_app); }
        ui_draw(&g_app);                  /* the title starts when first drawn (on the PS3: every frame, from 2 s) */
        for (k = 0; k < (int)(sizeof(at) / sizeof(at[0])); k++) {
            while (g_app.load_t < 2.0f + at[k] && guard++ < 100000) { app_update(&g_app, 0, DT / 4.0f); ui_update_targets(&g_app); }
            snprintf(nm, sizeof(nm), "96_intro_%02d", k);
            render(nm, 1920, 1080);
        }
        return 0;
    }

    /* loading: stop while scanning so the status line shows a platform */
    while (g_app.load_step != LOAD_SCAN && guard++ < 100) app_update(&g_app, 0, DT);
    step(0, 0.30f);
    if (g_app.load_step == LOAD_SCAN || g_app.load_step == LOAD_READY) {
        /* status/progress as they'd read mid-scan */
        snprintf(g_app.load_status, sizeof(g_app.load_status), "Scanning PS2 games\xE2\x80\xA6");
        g_app.load_shown = 0.46f;
    }
    render("01_loading", 1280, 720);
    {   /* 1.3.0: the new name, once the entrance has played */
        App keep = g_app;
        step(0, 3.5f);
        render("01b_loading_name", 1280, 720);
        g_app = keep;
    }
    guard = 0;
    while (g_app.mode != MODE_FLOW && guard++ < 600) app_update(&g_app, 0, DT);
    step(0, INTRO_TIME * 0.45f);
    render("02_intro_crossfade", 1280, 720);
    step(0, 1.0f);

    app_select(&g_app, PLAT_PS2, find_title(PLAT_PS2, "Ape Escape - Pumped & Primed"), 0);
    step(0, 0.5f);
    render("03_flow_ps2", 1280, 720);
    if (getenv("SF_PREVIEW_README")) {    /* 1.2: README screenshots, on the Stage (SF_PREVIEW_STAGE dumps), with covers */
        const char *sdir = getenv("SF_PREVIEW_STAGE");
        char a1[512], a2[512], a3[512];
        int t, bw = 0, bh = 0, rw = 0, rh = 0, gw = 0, gh = 0, fw = 0, fh = 0;
        unsigned char *sb, *sr, *sg, *sf;
        if (!sdir) return 1;
        snprintf(a1, sizeof(a1), "%s/stage.rgba", sdir);
        snprintf(a2, sizeof(a2), "%s/shapes.rgba", sdir);
        if (load_raw_alpha(a1, TEX_STAGE, TEX_STAGE_HI) != 0 || load_raw(a2, TEX_STAGE_SHAPES, NULL, NULL) != 0) return 1;
        snprintf(a3, sizeof(a3), "%s/fx.rgba", sdir); sf = read_raw_gray(a3, &fw, &fh);
        if (sf && r_texture_upload_alpha(TEX_STAGE_FX, fw, fh, sf) == 0) ui_set_stage_fx(TEX_STAGE_FX);
        sb = read_raw_gray(a1, &bw, &bh);
        snprintf(a3, sizeof(a3), "%s/rib.rgba", sdir); sr = read_raw_gray(a3, &rw, &rh);
        snprintf(a3, sizeof(a3), "%s/glow.rgba", sdir); sg = read_raw_gray(a3, &gw, &gh);
        if (sr && r_texture_upload_alpha(TEX_STAGE_RIB, rw, rh, sr) == 0) ui_set_stage_ribbons(TEX_STAGE_RIB);
        if (sg && r_texture_upload_alpha(TEX_STAGE_GLOW, gw, gh, sg) == 0) ui_set_stage_glow(TEX_STAGE_GLOW);
        ui_set_stage(TEX_STAGE, TEX_STAGE_SHAPES);
        if (sb && sr && sg) ui_set_stage_sources(sb, bw, bh, sr, rw, rh, sg, gw, gh);
        g_app.settings.background = BG_STAGE;
        for (t = 0; t < PLAT_COUNT; t++) g_lib.tab[t].demo = 0;
        pv_covers_on(1);
        g_app.music_card_t = g_app.music_card_len;
        if (getenv("SF_PREVIEW_GALLERY")) {   /* 1.6.5: the README gallery, every shot with real covers (SF_PREVIEW_ART) */
            int k;
            app_select(&g_app, PLAT_PS2, find_title(PLAT_PS2, "Gran Turismo 4"), 0);
            g_app.tab = PLAT_PS2;
            step_covers(2.0f);
            render("gal_flow", 1920, 1080);
            press(SFB_SQUARE); step_covers(0.8f);                    /* Game Settings for this game */
            render("gal_game_settings", 1920, 1080);
            press(SFB_CIRCLE); step_covers(0.6f);
            press(SFB_TRIANGLE); step_covers(0.6f);
            press(SFB_DOWN); press(SFB_CROSS); step_covers(0.8f);    /* Flow Settings: Theme, Background, UI Color... */
            render("gal_flow_settings", 1920, 1080);
            for (k = 0; k < 16 && g_app.row > 0; k++) press(SFB_UP);
            press(SFB_RIGHT); press(SFB_RIGHT);                      /* Theme: Off > Y2K > Frutiger Aero */
            for (k = 0; k < 6; k++) { ui_draw(&g_app); step_covers(0.1f); }
            step_covers(1.0f);
            press(SFB_CIRCLE); step_covers(0.3f); press(SFB_CIRCLE); step_covers(1.2f);
            g_app.music_card_t = g_app.music_card_len;
            for (k = 0; k < 30; k++) { render("gal_warm", 320, 180); step_covers(0.05f); }
            render("gal_theme_aero", 1920, 1080);
            return 0;
        }
        app_select(&g_app, PLAT_PS2, find_title(PLAT_PS2, "Gran Turismo 4"), 0);
        g_app.tab = PLAT_PS2;
        step_covers(2.0f);
        render("readme_flow", 1920, 1080);
        press(SFB_R1); step_covers(1.5f);
        render("readme_ps3", 1920, 1080);
        press(SFB_L1); press(SFB_L1); step_covers(1.5f);
        render("readme_ps1", 1920, 1080);
        press(SFB_R1); step_covers(1.0f);
        press(SFB_TRIANGLE); step_covers(1.0f);
        render("readme_game_settings", 1920, 1080);
        press(SFB_CIRCLE); step_covers(0.6f);
        press(SFB_START); step_covers(1.0f);
        press(SFB_CROSS); step_covers(1.0f);
        render("readme_appearance", 1920, 1080);
        press(SFB_CIRCLE); step_covers(0.4f);
        press(SFB_CIRCLE); step_covers(0.8f);
        g_app.settings.ui_color = UI_COLOR_PURPLE; g_app.settings.background = BG_ANIMATED;
        for (t = 0; t < 40; t++) { render("readme_warm", 320, 180); step_covers(0.05f); }
        render("readme_drift_purple", 1920, 1080);
        g_app.settings.ui_color = UI_COLOR_BLUE; g_app.settings.background = BG_STAGE;
        for (t = 0; t < 40; t++) { render("readme_warm", 320, 180); step_covers(0.05f); }
        app_select(&g_app, PLAT_PS2, find_title(PLAT_PS2, "Ape Escape - Pumped & Primed"), 0);
        step_covers(0.5f);
        press(SFB_START); step_covers(0.6f);
        press(SFB_CROSS); step_covers(0.5f);                                     /* Game Library */
        press(SFB_DOWN); press(SFB_DOWN); press(SFB_RIGHT); step_covers(0.3f);   /* Consoles: All in One Flow */
        press(SFB_CIRCLE); press(SFB_CIRCLE); step_covers(0.5f);
        g_lib.tab[TAB_ALL].demo = 0;
        for (t = 0; t < g_lib.tab[TAB_ALL].count; t++) g_lib.tab[TAB_ALL].games[t].flags &= (uint8_t)~GAME_DEMO;
        cc_invalidate(&g_app.covers);
        for (t = 0; t < 40; t++) { render("readme_warm", 320, 180); step_covers(0.05f); }
        render("readme_allflow", 1920, 1080);
        return 0;
    }
    if (getenv("SF_PREVIEW_PS1SIZE")) {   /* 1.5.8: the PS1 cases at three sizes, in each flow style */
        static const float sc[3] = { 0.88f, 0.88f * 0.90f, 0.88f * 0.85f };
        static const char *const sn[3] = { "now", "minus10", "minus15" };
        static const int st[3] = { FLOW_STYLE_CAROUSEL, FLOW_STYLE_AUTO, FLOW_STYLE_TILTED };
        static const char *const stn[3] = { "carousel", "flow", "tilted" };
        int i, j;
        char nm[96];
        pv_covers_on(1);
        pv_load_cases(getenv("SF_PREVIEW_CASES"));
        g_app.settings.cases = 1;
        g_app.tab = g_app.tab_prev = PLAT_PS1;
        app_select(&g_app, PLAT_PS1, 6, 0);
        for (i = 0; i < 3; i++) {
            layout_set_ps1_scale(sc[i]);
            for (j = 0; j < 3; j++) {
                g_app.settings.flow_style = st[j];
                step_covers(1.2f);
                snprintf(nm, sizeof(nm), "95_ps1_%s_%s", stn[j], sn[i]);
                render(nm, 1920, 1080);
            }
        }
        layout_set_ps1_scale(LY_PS1_SCALE);
        return 0;
    }
    if (getenv("SF_PREVIEW_SHELF")) {     /* 1.6.7: Tilted, mid-library: the shelves wall to wall */
        pv_covers_on(1);
        pv_load_cases(getenv("SF_PREVIEW_CASES"));
        g_app.settings.cases = 1;
        step(0, LOAD_MIN_TIME + 2.0f);
        while (g_app.mode != MODE_FLOW && guard++ < 100000) step(0, DT);
        step(0, 2.0f);
        g_app.tab = g_app.tab_prev = PLAT_PS3;
        app_select(&g_app, PLAT_PS3, g_app.lib->tab[PLAT_PS3].count / 2, 0);
        g_app.settings.flow_style = FLOW_STYLE_TILTED;
        step_covers(3.0f);
        pv_spines();
        g_app.music_card_t = g_app.music_card_len;
        render("96_shelf_wall_to_wall", 1920, 1080);
        return 0;
    }
    if (getenv("SF_PREVIEW_TIPS")) {      /* 1.6.7: Sound Style at XMB (one arrow), then its tooltip */
        int k;
        step(0, LOAD_MIN_TIME + 2.0f);
        while (g_app.mode != MODE_FLOW && guard++ < 100000) step(0, DT);
        step(0, 2.0f);
        g_app.settings.sfx_style = 0;
        press(SFB_TRIANGLE); step(0, 0.6f);
        press(SFB_DOWN); step(0, 0.2f);
        press(SFB_CROSS); step(0, 0.6f);                   /* Flow Settings */
        for (k = 0; k < g_app.nrows && g_app.rows[g_app.row] != ROW_F_SFX_STYLE; k++) { press(SFB_DOWN); step(0, 0.15f); }
        step(0, 0.5f);
        render("97_arrows_xmb_first", 1920, 1080);
        step(0, TOOLTIP_DELAY + 0.6f);
        render("97_tooltip", 1920, 1080);
        for (k = 0; k < g_app.nrows && g_app.rows[g_app.row] != ROW_F_LAUNCHER; k++) { press(SFB_UP); step(0, 0.15f); }
        press(SFB_CIRCLE); step(0, 0.6f);
        press(SFB_UP); step(0, 0.2f);
        press(SFB_CROSS); step(0, 0.6f);                   /* Game Library */
        for (k = 0; k < g_app.nrows && g_app.rows[g_app.row] != ROW_F_CONSOLES; k++) { press(SFB_DOWN); step(0, 0.15f); }
        step(0, TOOLTIP_DELAY + 0.6f);
        render("97_tooltip_two_lines", 1920, 1080);
        return 0;
    }
    if (getenv("SF_PREVIEW_PKGI")) {      /* 1.6.5: two PKGi apps: the PKGi page, then Choose PKGi */
        step(0, LOAD_MIN_TIME + 2.0f);
        while (g_app.mode != MODE_FLOW && guard++ < 100000) step(0, DT);
        step(0, 2.0f);
        g_app.pkgi_installed = 1;
        g_app.pkgi_n = 2;
        snprintf(g_app.pkgi[0].id, sizeof(g_app.pkgi[0].id), "NP00PKGI3");
        snprintf(g_app.pkgi[0].title, sizeof(g_app.pkgi[0].title), "PKGi PS3");
        snprintf(g_app.pkgi[0].ver, sizeof(g_app.pkgi[0].ver), "1.30");
        snprintf(g_app.pkgi[1].id, sizeof(g_app.pkgi[1].id), "PKGI00001");
        snprintf(g_app.pkgi[1].title, sizeof(g_app.pkgi[1].title), "PKGi PS3 RUS MOD");
        snprintf(g_app.pkgi[1].ver, sizeof(g_app.pkgi[1].ver), "1.10");
        g_app.pkgi_cur = 0;
        snprintf(g_app.pkgi_title, sizeof(g_app.pkgi_title), "PKGi PS3");
        snprintf(g_app.pkgi_ver, sizeof(g_app.pkgi_ver), "1.30");
        while (g_app.sect != SECT_PKGI && guard++ < 100000) { press(SFB_R1); step(0, 0.4f); }
        step(0, 0.8f);
        render("98_pkgi_two", 1920, 1080);
        press(SFB_CROSS); step(0, 0.8f);
        render("98_pkgi_choose", 1920, 1080);
        press(SFB_DOWN); step(0, 0.4f);
        render("98_pkgi_choose_2nd", 1920, 1080);
        return 0;
    }
    if (getenv("SF_PREVIEW_BRIGHT")) {    /* 1.6.3: a bright picture behind the bar and the cases (SF_PREVIEW_PIC) */
        int st, j;
        const char *pic = getenv("SF_PREVIEW_PIC") ? getenv("SF_PREVIEW_PIC") : "Aero - Glass Waves.jpg";
        char nm[96];
        pv_covers_on(1);
        pv_load_cases(getenv("SF_PREVIEW_CASES"));
        g_app.settings.cases = 1;
        step(0, LOAD_MIN_TIME + 2.0f);
        while (g_app.mode != MODE_FLOW && guard++ < 100000) step(0, DT);
        step(0, 4.0f);
        for (j = 0; j < g_app.nbg_files; j++)
            if (strcmp(g_app.bg_files[j], pic) == 0) {
                g_app.bg_pick = BG_NSTYLES + j; g_app.bg_pick_t = g_app.time - 10.0; g_app.bg_pend = 1;
            }
        g_app.tab = g_app.tab_prev = PLAT_PS3;
        app_select(&g_app, PLAT_PS3, 5, 0);
        g_app.music_card_t = g_app.music_card_len;
        step_covers(2.0f);                           /* the picture in first */
        for (st = 2; st >= 0; st--) {                /* 2: a first frame, for the picture to load */
            g_app.settings.flow_style = st ? FLOW_STYLE_CAROUSEL : FLOW_STYLE_TILTED;
            step_covers(2.0f);
            pv_spines();
            g_app.music_card_t = g_app.music_card_len;
            snprintf(nm, sizeof(nm), "99_bright_%s", st == 2 ? "first" : st ? "carousel" : "tilted");
            render(nm, 1920, 1080);
        }
        return 0;
    }
    if (getenv("SF_PREVIEW_SHADE")) {     /* 1.6.2: PS3 cases over a bright picture: the front and the sides alike */
        int st, j;
        char nm[96];
        pv_covers_on(1);
        pv_load_cases(getenv("SF_PREVIEW_CASES"));
        g_app.settings.cases = 1;
        g_app.settings.hide_ui = 1;
        for (j = 0; j < g_app.nbg_files; j++)
            if (strcmp(g_app.bg_files[j], "Aero - Bubbles.jpg") == 0) {
                g_app.bg_pick = BG_NSTYLES + j; g_app.bg_pick_t = g_app.time - 10.0; g_app.bg_pend = 1;
            }
        g_app.tab = g_app.tab_prev = PLAT_PS3;
        app_select(&g_app, PLAT_PS3, 5, 0);
        for (st = 1; st >= 0; st--) {
            g_app.settings.flow_style = st ? FLOW_STYLE_CAROUSEL : FLOW_STYLE_TILTED;
            step_covers(1.5f);
            pv_spines();
            snprintf(nm, sizeof(nm), "99_shade_%s", st ? "carousel" : "tilted");
            render(nm, 1920, 1080);
        }
        return 0;
    }
    if (getenv("SF_PREVIEW_154")) {       /* 1.5.4: the case model; All in One Flow on one shelf */
        int st, tb, i, edge = 0;
        static const char *const sn[2] = { "tilted", "carousel" }, *const tn[3] = { "ps1", "ps2", "ps3" };
        char nm[96];
        pv_covers_on(1);
        pv_load_cases(getenv("SF_PREVIEW_CASES"));
        g_app.settings.cases = 1;
        for (tb = 2; tb >= 0; tb--) {
            g_app.tab = g_app.tab_prev = tb;
            app_select(&g_app, tb, 5, 0);
            for (st = 1; st >= 0; st--) {
                g_app.settings.flow_style = st ? FLOW_STYLE_CAROUSEL : FLOW_STYLE_TILTED;
                step_covers(1.2f);
                pv_spines();
                snprintf(nm, sizeof(nm), "90_%s_%s", sn[st], tn[tb]);
                render(nm, 1920, 1080);
            }
        }
        /* the drawn spines (a game with no scan) */
        for (i = 0; i < CC_MAX_SLOTS; i++) g_app.covers.slot[i].spine_tex = -1;
        g_app.tab = g_app.tab_prev = PLAT_PS3;
        g_app.settings.flow_style = FLOW_STYLE_CAROUSEL;
        render("91_carousel_ps3_drawn", 1920, 1080);
        g_app.settings.flow_style = FLOW_STYLE_TILTED;
        render("91_tilted_ps3_drawn", 1920, 1080);
        /* All in One Flow: PS3, then PS2, then PS1; at the PS3 -> PS2 change */
        g_app.settings.all_flow = 1;
        lib_build_all(&g_lib, g_app.settings.ignore_the);
        g_app.tab = g_app.tab_prev = TAB_ALL;
        cc_invalidate(&g_app.covers);
        for (i = 1; i < g_lib.tab[TAB_ALL].count; i++)
            if (g_lib.tab[TAB_ALL].games[i].plat != g_lib.tab[TAB_ALL].games[i - 1].plat) { edge = i; break; }
        printf("all in one: %d games, PS3 -> PS2 at %d\n", g_lib.tab[TAB_ALL].count, edge);
        app_select(&g_app, TAB_ALL, edge, 0);
        for (st = 0; st < 2; st++) {
            g_app.settings.flow_style = st ? FLOW_STYLE_CAROUSEL : FLOW_STYLE_TILTED;
            step_covers(1.5f);
            pv_spines();
            snprintf(nm, sizeof(nm), "92_all_%s", sn[st]);
            render(nm, 1920, 1080);
        }
        g_app.settings.flow_style = FLOW_STYLE_TILTED;
        for (i = 1; i < g_lib.tab[TAB_ALL].count; i++)       /* the PS2 -> PS1 change */
            if (g_lib.tab[TAB_ALL].games[i].plat == PLAT_PS1 && g_lib.tab[TAB_ALL].games[i - 1].plat != PLAT_PS1) { edge = i; break; }
        app_select(&g_app, TAB_ALL, edge, 0);
        step_covers(1.5f);
        pv_spines();
        render("92_all_tilted_ps1", 1920, 1080);
        /* the changes of console on the shelf: PS2 -> PS1 three places to the right, PS3 -> PS2 too */
        app_select(&g_app, TAB_ALL, edge - 3, 0);
        step_covers(1.5f);
        render("93_all_ps2_ps1", 1920, 1080);
        for (i = 1; i < g_lib.tab[TAB_ALL].count; i++)
            if (g_lib.tab[TAB_ALL].games[i].plat == PLAT_PS2 && g_lib.tab[TAB_ALL].games[i - 1].plat == PLAT_PS3) { edge = i; break; }
        app_select(&g_app, TAB_ALL, edge - 3, 0);
        step_covers(1.5f);
        render("93_all_ps3_ps2", 1920, 1080);
        app_select(&g_app, TAB_ALL, edge + 3, 0);
        step_covers(1.5f);
        render("93_all_ps3_ps2_left", 1920, 1080);
        return 0;
    }
    if (getenv("SF_PREVIEW_151")) {       /* 1.5.1: 3D cases (Tilted, Carousel), with and without case images */
        int st, tb;
        static const char *const sn[2] = { "tilted", "carousel" }, *const tn[3] = { "ps1", "ps2", "ps3" };
        char nm[96];
        pv_covers_on(1);
        pv_load_cases(getenv("SF_PREVIEW_CASES"));
        g_app.settings.cases = 1;
        for (tb = 0; tb < 3; tb++) {
            g_app.tab = g_app.tab_prev = tb;
            app_select(&g_app, tb, 5, 0);
            for (st = 0; st < 2; st++) {
                g_app.settings.flow_style = st ? FLOW_STYLE_CAROUSEL : FLOW_STYLE_TILTED;
                step_covers(1.2f);
                snprintf(nm, sizeof(nm), "80_%s_%s", sn[st], tn[tb]);
                render(nm, 1280, 720);
                if (tb == 2) { snprintf(nm, sizeof(nm), "80_%s_%s_1080p", sn[st], tn[tb]); render(nm, 1920, 1080); }
            }
        }
        g_app.settings.cases = 0;          /* Game Cases off: the cover stretched round */
        layout_use_case_images(0);
        g_app.settings.flow_style = FLOW_STYLE_TILTED;
        step_covers(1.2f);
        render("81_tilted_nocases", 1280, 720);
        layout_use_case_images(1);
        g_app.settings.cases = 1;
        return 0;
    }
    if (getenv("SF_PREVIEW_150")) {       /* 1.5.0: Tilted, Carousel, Favorites, Search, About This Game */
        int k;
        app_select(&g_app, PLAT_PS2, find_title(PLAT_PS2, "Gran Turismo 4"), 0);
        step(0, 0.6f);
        g_app.settings.flow_style = FLOW_STYLE_TILTED;
        step(0, 0.8f);
        render("70_flow_tilted", 1280, 720);
        render("70_flow_tilted_1080p", 1920, 1080);
        press(SFB_TRIANGLE); step(0, 0.8f);                 /* the drawer over Tilted (its cost on the PS3) */
        render("70c_tilted_drawer", 1280, 720);
        press(SFB_CIRCLE); step(0, 0.6f);
        g_app.settings.flow_style = FLOW_STYLE_AUTO; step(0, 0.8f);
        render("70d_auto", 1280, 720);
        press(SFB_TRIANGLE); step(0, 0.8f);
        render("70e_auto_drawer", 1280, 720);
        press(SFB_CIRCLE); step(0, 0.6f);
        g_app.settings.flow_style = FLOW_STYLE_TILTED; step(0, 0.8f);
        press(SFB_RIGHT); step(0, 0.12f);
        render("70b_flow_tilted_moving", 1280, 720);
        step(0, 0.6f);
        g_app.settings.flow_style = FLOW_STYLE_CAROUSEL;
        step(0, 0.8f);
        render("71_flow_carousel", 1280, 720);
        press(SFB_RIGHT); step(0, 0.12f);
        render("71b_flow_carousel_moving", 1280, 720);
        step(0, 0.6f);
        g_app.settings.flow_style = FLOW_STYLE_AUTO;
        step(0, 0.8f);
        /* Favorites: Gran Turismo 4 starred in Game Settings */
        press(SFB_SQUARE); step(0, 0.4f);
        render("72_game_settings_150", 1280, 720);
        press(SFB_DOWN); press(SFB_DOWN); step(0, 0.1f);
        press(SFB_RIGHT); step(0, 0.2f);
        press(SFB_CIRCLE); step(0, 0.5f);
        for (k = 0; k < 6 && g_app.tab != TAB_FAV; k++) { press(SFB_L1); step(0, 0.4f); }
        step(0, 0.6f);
        render("73_favorites", 1280, 720);
        /* Search: START, "ace" */
        snprintf(g_osk_text, sizeof(g_osk_text), "ace");
        press(SFB_START); step(0, 0.1f); step(0, 0.8f);
        render("74_search", 1280, 720);
        /* About This Game (no network here: the card as it shows a found summary) */
        press(SFB_SQUARE); step(0, 0.4f);
        press(SFB_DOWN); step(0, 0.1f);
        press(SFB_CROSS); step(0, 0.1f);
        g_app.det_state = DET_READY;
        snprintf(g_app.det.page, sizeof(g_app.det.page), "Ace Combat 04: Shattered Skies");
        snprintf(g_app.det.desc, sizeof(g_app.det.desc), "2001 video game");
        snprintf(g_app.det.text, sizeof(g_app.det.text), "%s",
                 "Ace Combat 04: Shattered Skies is a 2001 combat flight simulation video game developed and published by "
                 "Namco for the PlayStation 2. On a continent scarred by an asteroid strike and the war that followed, the "
                 "player flies as the ace pilot Mobius 1 against the forces of Erusea, while between missions a boy in an "
                 "occupied city tells his own story of the war.");
        step(0, 0.5f);
        render("75_about_this_game", 1280, 720);
        render("75_about_this_game_1080p", 1920, 1080);
        return 0;
    }
    if (getenv("SF_PREVIEW_BGS")) {       /* 1.4.2: every background alone (thumb_<n>: tools/gen_icons.py --thumbs) and behind the flow */
        const char *sdir = getenv("SF_PREVIEW_STAGE");
        static const int bgs[] = { BG_STAGE, BG_ANIMATED, BG_AURORA, BG_FIREFLIES, BG_RIBBONS, BG_HALO, BG_TWILIGHT };
        char a1[512], a2[512], a3[512], nm[96];
        int b, k, bw = 0, bh = 0, rw = 0, rh = 0, gw = 0, gh = 0, fw = 0, fh = 0;
        unsigned char *sb, *sr, *sg, *sf;
        if (!sdir) return 1;
        snprintf(a1, sizeof(a1), "%s/stage.rgba", sdir);
        snprintf(a2, sizeof(a2), "%s/shapes.rgba", sdir);
        if (load_raw_alpha(a1, TEX_STAGE, TEX_STAGE_HI) != 0 || load_raw(a2, TEX_STAGE_SHAPES, NULL, NULL) != 0) return 1;
        snprintf(a3, sizeof(a3), "%s/fx.rgba", sdir); sf = read_raw_gray(a3, &fw, &fh);
        if (sf && r_texture_upload_alpha(TEX_STAGE_FX, fw, fh, sf) == 0) ui_set_stage_fx(TEX_STAGE_FX);
        sb = read_raw_gray(a1, &bw, &bh);
        snprintf(a3, sizeof(a3), "%s/rib.rgba", sdir); sr = read_raw_gray(a3, &rw, &rh);
        snprintf(a3, sizeof(a3), "%s/glow.rgba", sdir); sg = read_raw_gray(a3, &gw, &gh);
        if (sr && r_texture_upload_alpha(TEX_STAGE_RIB, rw, rh, sr) == 0) ui_set_stage_ribbons(TEX_STAGE_RIB);
        if (sg && r_texture_upload_alpha(TEX_STAGE_GLOW, gw, gh, sg) == 0) ui_set_stage_glow(TEX_STAGE_GLOW);
        ui_set_stage(TEX_STAGE, TEX_STAGE_SHAPES);
        if (sb && sr && sg) ui_set_stage_sources(sb, bw, bh, sr, rw, rh, sg, gw, gh);
        g_app.settings.ui_color = UI_COLOR_WHITE;
        for (b = 0; b < (int)(sizeof(bgs) / sizeof(bgs[0])); b++) {   /* alone, White (the thumbnails are gray) */
            for (k = 0; k < 30; k++) ui_draw_background_only(&g_app, bgs[b]);
            g_app.time += 7.0;
            set_screen(1280, 720);
            ui_draw_background_only(&g_app, bgs[b]);
            snprintf(nm, sizeof(nm), "%s/thumb_%d.ppm", g_outdir, bgs[b]);
            soft_write_ppm(nm);
        }
        g_app.settings.ui_color = UI_COLOR_BLUE;
        for (b = 0; b < (int)(sizeof(bgs) / sizeof(bgs[0])); b++) {   /* behind the cover flow, blue */
            g_app.settings.background = bgs[b];
            for (k = 0; k < 50; k++) { render("bg_warm", 320, 180); step(0, 0.03f); }
            snprintf(nm, sizeof(nm), "bg_%d_%s", b, settings_background_name(bgs[b]));
            render(nm, 1280, 720);
        }
        g_app.settings.background = BG_STAGE;
        g_app.settings.ui_color = UI_COLOR_PURPLE;
        for (k = 0; k < 50; k++) { render("bg_warm", 320, 180); step(0, 0.03f); }
        render("bg_7_stage_purple", 1280, 720);
        render("bg_7_stage_purple_1080p", 1920, 1080);
        return 0;
    }
    if (getenv("SF_PREVIEW_GLIDE")) {     /* 0.8.4: holding the left stick, then letting go */
        int fr = 0, k;
        char nm[64];
        g_app.music_card_t = g_app.music_card_len;
        app_select(&g_app, g_app.tab, 0, 0); step(0, 0.5f);
        for (k = 0; k < 150; k++) {               /* 2.5 s: up to full speed */
            app_update(&g_app, SFB_STICK_RIGHT, DT); ui_update_targets(&g_app);
            if (k >= 18 && (k & 1)) { snprintf(nm, sizeof(nm), "anim_glide_%03d", fr++); render(nm, 640, 360); }
        }
        for (k = 0; k < 60; k++) {
            app_update(&g_app, 0, DT); ui_update_targets(&g_app);
            if (k & 1) { snprintf(nm, sizeof(nm), "anim_glide_%03d", fr++); render(nm, 640, 360); }
        }
        step(0, 0.5f);
    }
    if (getenv("SF_PREVIEW_GLIDE_END")) { /* 0.8.6: full speed into the end of the list, still holding */
        int fr = 0, k, n = g_app.lib->tab[g_app.tab].count;
        char nm[64];
        g_app.music_card_t = g_app.music_card_len;
        app_select(&g_app, g_app.tab, n > 45 ? n - 45 : 0, 0); step(0, 0.5f);
        for (k = 0; k < 240; k++) {
            app_update(&g_app, SFB_STICK_RIGHT, DT); ui_update_targets(&g_app);
            if (k >= 18 && (k & 1)) { snprintf(nm, sizeof(nm), "anim_gend_%03d", fr++); render(nm, 640, 360); }
        }
        step(0, 0.5f);
    }
    if (getenv("SF_PREVIEW_DL")) {        /* 0.9.2: the Download Missing Covers card, during and after */
        static CoverDlItem it[150];
        static CoverDl d;
        int k;
        g_app.music_card_t = g_app.music_card_len;
        press(SFB_START); step(0, 0.6f);
        press(SFB_CROSS); step(0, 0.6f);                 /* Game Library */
        g_app.about = 1; g_app.card = CARD_DOWNLOAD; step(0, 0.6f);
        memset(&d, 0, sizeof(d));
        d.item = it; d.n = 150; d.pos = 57;
        g_app.dl = &d; g_app.dl_got = 9; g_app.dl_missing = 2; g_app.dl_have = 46; g_app.dl_ran = 1;
        render("40_download_running", 1280, 720);
        g_app.dl = NULL; g_app.dl_total = 150; g_app.dl_got = 21; g_app.dl_missing = 6; g_app.dl_have = 118; g_app.dl_noid = 5;
        for (k = 0; k < 30; k++) step(0, 1.0f / 30.0f);
        render("41_download_done", 1280, 720);
        g_app.about = 0; step(0, 0.5f);
        press(SFB_CIRCLE); step(0, 0.3f);
        press(SFB_CIRCLE); step(0, 0.5f);
    }
    if (getenv("SF_PREVIEW_RESCAN")) {    /* 0.9.2: Rescan Library: the drawer slides away with the cover flow */
        int fr = 0, k;
        char nm[64];
        g_app.music_card_t = g_app.music_card_len;
        press(SFB_START); step(0, 0.6f);
        press(SFB_CROSS); step(0, 0.6f);                 /* Game Library */
        for (k = 0; k < 8; k++) press(SFB_DOWN);         /* Rescan Library (last) */
        step(0, 0.3f);
        for (k = 0; k < 4; k++) { snprintf(nm, sizeof(nm), "anim_rescan_%03d", fr++); render(nm, 640, 360); step(0, 1.0f / 30.0f); }
        press(SFB_CROSS);
        for (k = 0; k < 40; k++) { snprintf(nm, sizeof(nm), "anim_rescan_%03d", fr++); render(nm, 640, 360); step(0, 1.0f / 30.0f); }
        step(0, LOAD_MIN_TIME + 1.0f);
    }
    if (getenv("SF_PREVIEW_ALLFLOW")) {   /* 1.2: Consoles > All in One Flow */
        int k;
        char nm[64];
        g_app.music_card_t = g_app.music_card_len;
        press(SFB_START); step(0, 0.6f);
        press(SFB_CROSS); step(0, 0.5f);                                   /* Game Library */
        press(SFB_DOWN); press(SFB_DOWN); step(0, 0.3f);                   /* Consoles */
        render("allflow_menu_before", 1280, 720);
        press(SFB_RIGHT);
        for (k = 0; k < 12; k++) { snprintf(nm, sizeof(nm), "allflow_sw_%02d", k); render(nm, 640, 360); step(0, 1.0f / 15.0f); }
        render("allflow_menu_after", 1280, 720);
        press(SFB_CIRCLE); press(SFB_CIRCLE); step(0, 1.0f);
        for (k = 0; k < 4; k++) { render("allflow_warm", 320, 180); step(0, 0.1f); }
        render("allflow_flow", 1280, 720);
        for (k = 0; k < 3; k++) { press(SFB_RIGHT); step(0, 0.35f); }
        render("allflow_flow_b", 1280, 720);
        press(SFB_LEFT);
        for (k = 0; k < 8; k++) { snprintf(nm, sizeof(nm), "allflow_scroll_%02d", k); render(nm, 640, 360); step(0, 1.0f / 30.0f); }
        press(SFB_START); step(0, 0.6f);
        press(SFB_DOWN); press(SFB_DOWN); press(SFB_CROSS); step(0, 0.5f);
        press(SFB_DOWN); press(SFB_DOWN); press(SFB_LEFT); step(0, 0.2f);
        press(SFB_CIRCLE); press(SFB_CIRCLE); step(0, 1.0f);
    }
    if (getenv("SF_PREVIEW_PS3ONLY_SWITCH")) {   /* 1.1: PS3 Games Only turned on from the PS1 tab, frame by frame */
        int k;
        char nm[64];
        g_app.music_card_t = g_app.music_card_len;
        g_app.settings.ps3_only = 0;
        press(SFB_L1); step(0, 0.5f); press(SFB_L1); step(0, 0.5f);       /* PS1 */
        press(SFB_START); step(0, 0.6f);
        press(SFB_CROSS); step(0, 0.5f);                                   /* Game Library */
        press(SFB_DOWN); press(SFB_DOWN); step(0, 0.3f);                   /* PS3 Games Only */
        for (k = 0; k < 3; k++) { render("ps3sw_warm", 320, 180); step(0, 0.05f); }
        press(SFB_RIGHT);
        for (k = 0; k < 24; k++) { snprintf(nm, sizeof(nm), "ps3sw_%02d", k); render(nm, 640, 360); step(0, 1.0f / 30.0f); }
        press(SFB_LEFT); press(SFB_CIRCLE); press(SFB_CIRCLE); step(0, 1.0f);
    }
    if (getenv("SF_PREVIEW_PS3ONLY")) {   /* 1.1: PS3 Games Only (tabs fade out), the A-Z rail */
        int k;
        g_app.music_card_t = g_app.music_card_len;
        g_app.settings.ps3_only = 1; g_app.tab = PLAT_PS3;
        for (k = 0; k < 40; k++) { render("ps3only_warm", 320, 180); step(0, 0.05f); }
        render("ps3only_flow", 1280, 720);
        press(SFB_R2); step(0, 0.25f);
        render("ps3only_letters", 1280, 720);
        step(0, 2.0f);
        g_app.settings.ps3_only = 0;
        for (k = 0; k < 40; k++) { render("ps3only_warm", 320, 180); step(0, 0.05f); }
    }
    if (getenv("SF_PREVIEW_LIGHT")) {     /* 0.9.8: Case Lighting on four backgrounds, and the sweep */
        static const int bgs[] = { BG_STAGE, BG_ANIMATED, BG_AURORA, BG_TWILIGHT };
        int b, k, keepbg = g_app.settings.background, keepl = g_app.settings.case_light;
        char nm[64];
        g_app.music_card_t = g_app.music_card_len;
        for (b = 0; b < 4; b++) {
            int l;
            g_app.settings.background = bgs[b];
            render("light_warm", 320, 180); step(0, 1.2f);
            for (l = 0; l < 3; l += 2) {
                g_app.settings.case_light = l;
                render("light_warm", 320, 180); step(0, 1.2f); render("light_warm", 320, 180);
                snprintf(nm, sizeof(nm), "light_%s_%d", settings_background_name(bgs[b]), l);
                render(nm, 1280, 720);
            }
        }
        g_app.settings.background = BG_STAGE; g_app.settings.case_light = CASE_LIGHT_FULL;
        render("light_warm", 320, 180); step(0, 1.2f);
        press(SFB_RIGHT); step(0, 0.8f);
        for (k = 0; k < 14; k++) { snprintf(nm, sizeof(nm), "light_sweep_%02d", k); render(nm, 1280, 720); step(0, 1.0f / 15.0f); }
        g_app.settings.background = keepbg; g_app.settings.case_light = keepl;
        render("light_warm", 320, 180); step(0, 1.2f);
    }
    if (getenv("SF_PREVIEW_SCROLL")) {    /* 0.8.3: moving through the rows, every frame */
        int fr = 0, k, j;
        char nm[64];
        g_app.music_card_t = g_app.music_card_len;
        press(SFB_START); step(0, 0.8f);
        for (j = 0; j < 3; j++) {
            press(SFB_DOWN);
            for (k = 0; k < 14; k++) { snprintf(nm, sizeof(nm), "anim_scr_%03d", fr++); render(nm, 1280, 720); step(0, 1.0f / 60.0f); }
        }
        press(SFB_CIRCLE); step(0, 0.5f);
    }
    if (getenv("SF_PREVIEW_GROUPS")) {    /* 0.8.1: entering / leaving a group, every frame */
        int fr = 0, k, gi;
        char nm[64];
        g_app.music_card_t = g_app.music_card_len;
        press(SFB_START); step(0, 0.8f);
        for (gi = 0; gi < 2; gi++) {
            press(SFB_CROSS);
            for (k = 0; k < 24; k++) { snprintf(nm, sizeof(nm), "anim_grp_%03d", fr++); render(nm, 1280, 720); step(0, 1.0f / 60.0f); }
            step(0, 0.4f);
            press(SFB_CIRCLE);
            for (k = 0; k < 24; k++) { snprintf(nm, sizeof(nm), "anim_grp_%03d", fr++); render(nm, 1280, 720); step(0, 1.0f / 60.0f); }
            press(SFB_DOWN); press(SFB_DOWN); step(0, 0.3f);
        }
        press(SFB_CIRCLE); step(0, 0.5f);
    }
    if (getenv("SF_PREVIEW_PANELS")) {    /* 0.8.0: the new panels, frame by frame */
        int fr = 0, k;
        char nm[64];
        float keep = g_app.music_card_t;
        g_app.music_card_t = g_app.music_card_len;
        press(SFB_TRIANGLE);
        for (k = 0; k < 16; k++) { snprintf(nm, sizeof(nm), "anim_panel_%03d", fr++); render(nm, 1280, 720); step(0, 0.05f); }
        press(SFB_DOWN); step(0, 0.25f);
        press(SFB_RIGHT);
        for (k = 0; k < 6; k++) { snprintf(nm, sizeof(nm), "anim_panel_%03d", fr++); render(nm, 1280, 720); step(0, 0.05f); }
        press(SFB_LEFT); step(0, 0.2f);
        press(SFB_CIRCLE);
        for (k = 0; k < 10; k++) { snprintf(nm, sizeof(nm), "anim_panel_%03d", fr++); render(nm, 1280, 720); step(0, 0.05f); }
        press(SFB_START);
        for (k = 0; k < 16; k++) { snprintf(nm, sizeof(nm), "anim_panel_%03d", fr++); render(nm, 1280, 720); step(0, 0.05f); }
        press(SFB_CROSS);                                   /* Appearance */
        for (k = 0; k < 14; k++) { snprintf(nm, sizeof(nm), "anim_panel_%03d", fr++); render(nm, 1280, 720); step(0, 0.05f); }
        press(SFB_DOWN); step(0, 0.2f);
        press(SFB_RIGHT);                                   /* UI Color: the ring glides */
        for (k = 0; k < 6; k++) { snprintf(nm, sizeof(nm), "anim_panel_%03d", fr++); render(nm, 1280, 720); step(0, 0.05f); }
        press(SFB_LEFT); step(0, 0.3f);
        for (k = 0; k < 30; k++) ui_draw(&g_app);
        press(SFB_DOWN); step(0, 0.2f);
        press(SFB_LEFT);                                    /* Show Game Info: the switch slides */
        for (k = 0; k < 6; k++) { snprintf(nm, sizeof(nm), "anim_panel_%03d", fr++); render(nm, 1280, 720); step(0, 0.05f); }
        press(SFB_RIGHT); step(0, 0.3f);
        press(SFB_CIRCLE);                                  /* back to the groups */
        for (k = 0; k < 12; k++) { snprintf(nm, sizeof(nm), "anim_panel_%03d", fr++); render(nm, 1280, 720); step(0, 0.05f); }
        press(SFB_CIRCLE);
        for (k = 0; k < 10; k++) { snprintf(nm, sizeof(nm), "anim_panel_%03d", fr++); render(nm, 1280, 720); step(0, 0.05f); }
        {   /* Choose Disc: make the selected game a two-disc one */
            Game *gm = (Game *)app_selected_game(&g_app, g_app.tab);
            if (gm && g_lib.ndiscs + 2 <= LIB_MAX_DISCS) {
                Disc *d0 = &g_lib.disc[g_lib.ndiscs], *d1 = d0 + 1;
                memset(d0, 0, sizeof(*d0) * 2);
                d0->path = d1->path = gm->path; d0->id = d1->id = gm->id;
                d0->size = 4404019200ull; d1->size = 3758096384ull; d0->num = 1; d1->num = 2;
                gm->disc0 = (uint16_t)g_lib.ndiscs; gm->ndisc = 2; g_lib.ndiscs += 2;
                app_open_panel(&g_app, PANEL_DISC);
                step(0, 0.8f);
                render("09d_choose_disc", 1280, 720);
                press(SFB_CIRCLE); step(0, 0.5f);
                gm->ndisc = 0; g_lib.ndiscs -= 2;
            }
        }
        g_app.music_card_t = keep;
    }
    if (getenv("SF_PREVIEW_DISPLAY")) {   /* 0.7.2: Square = display mode, Circle = back */
        int fr = 0;
        char nm[64];
        float keep = g_app.music_card_t;
        g_app.music_card_t = g_app.music_card_len;
        press(SFB_SQUARE);
        for (; fr < 14; fr++) { snprintf(nm, sizeof(nm), "anim_disp_%03d", fr); render(nm, 1280, 720); step(0, 0.05f); }
        for (; fr < 24; fr++) { snprintf(nm, sizeof(nm), "anim_disp_%03d", fr); render(nm, 1280, 720); step(0, 0.1f); }
        press(SFB_TRIANGLE); step(0, 0.4f);
        render("03f_display_game_settings", 1280, 720);
        press(SFB_CIRCLE); step(0, 0.4f);
        press(SFB_CIRCLE);
        for (; fr < 38; fr++) { snprintf(nm, sizeof(nm), "anim_disp_%03d", fr); render(nm, 1280, 720); step(0, 0.05f); }
        g_app.music_card_t = keep;
    }
    /* background music: the "now playing" toast when a song starts (or SELECT) */
    sf_strlcpy(g_app.music_name, "Dreams of the Midnight Arcade", sizeof(g_app.music_name));
    g_app.music_card_t = 0.0f;
    step(0, 0.2f);
    render("03a_music_card_sliding_in", 1280, 720);
    step(0, 0.6f);
    render("03b_music_now_playing", 1280, 720);
    sf_strlcpy(g_app.music_name, "A Very Long Song Title From Some Album (Extended Remix Version)", sizeof(g_app.music_name));
    g_app.music_card_t = 1.0f;
    render("03e_music_long_name", 1280, 720);
    if (getenv("SF_PREVIEW_SWAP")) {   /* 0.6.9: SELECT while the card shows: the name changes smoothly */
        int fr;
        char nm[64];
        sf_strlcpy(g_app.music_name, "Dreams of the Midnight Arcade", sizeof(g_app.music_name));
        g_app.music_card_t = 1.0f; g_app.music_swap_t = 1.0f;
        for (fr = 0; fr < 6; fr++) { snprintf(nm, sizeof(nm), "anim_swap_%03d", fr); render(nm, 1280, 720); }
        sf_strlcpy(g_app.music_prev_name, g_app.music_name, sizeof(g_app.music_prev_name));
        g_app.music_prev_off = g_app.music_cur_off; g_app.music_prev_w = g_app.music_cur_w;
        sf_strlcpy(g_app.music_name, "Tic Tac", sizeof(g_app.music_name));
        for (g_app.music_swap_t = 0.0f; fr < 30; fr++) {
            snprintf(nm, sizeof(nm), "anim_swap_%03d", fr);
            render(nm, 1280, 720);
            g_app.music_swap_t = sf_minf(1.0f, g_app.music_swap_t + 0.05f / MUSIC_SWAP_TIME);
            g_app.time += 0.05;
        }
        g_app.music_swap_t = 1.0f;
    }
    if (getenv("SF_PREVIEW_MUSIC_ANIM")) {   /* frames of the whole card, for a GIF */
        int fr = 0;
        char nm[64];
        g_app.music_card_t = 0.0f;
        while (fr < 400) {
            snprintf(nm, sizeof(nm), "anim_music_%03d", fr++);
            render(nm, 1280, 720);
            step(0, 0.1f);
            if (g_app.music_card_t >= g_app.music_card_len) break;
        }
    }
    g_app.music_card_t = g_app.music_card_len;
    g_app.settings.music_volume = 0;
    app_show_toast(&g_app, "Music is off (Music Volume in Flow Settings)");
    step(0, 0.5f);
    render("03c_music_off_select", 1280, 720);
    app_show_toast(&g_app, "No music: put .mp3 files in /dev_hdd0/tmp/coverflowpro/music");
    step(0, 0.5f);
    render("03d_music_none_select", 1280, 720);
    g_app.settings.music_volume = 50;
    step(0, TOAST_TIME + 0.2f);
    render("04_flow_ps2_1080p", 1920, 1080);

    press(SFB_R1); step(0, TAB_ANIM_TIME * 0.35f);
    render("05_tab_switch_mid", 1280, 720);
    step(0, 0.6f);
    app_select(&g_app, PLAT_PS3, find_title(PLAT_PS3, "Metal Gear Solid 4 - Guns of the Patriots"), 0);
    step(0, 0.5f);
    render("06_flow_ps3_long_title", 1280, 720);

    press(SFB_L1); press(SFB_L1); step(0, 0.6f);
    app_select(&g_app, PLAT_PS1, find_title(PLAT_PS1, "Crash Bandicoot"), 0);
    step(0, 0.5f);
    render("07_flow_ps1", 1280, 720);

    press(SFB_R2); step(0, 0.12f);
    render("08_letter_jump", 1280, 720);
    step(0, 1.2f);
    {   /* A-Z rail: frames after two quick R2 presses (it glides) */
        int f;
        char nm[64];
        app_select(&g_app, PLAT_PS1, find_title(PLAT_PS1, "Crash Bandicoot"), 0);
        step(0, 1.3f);
        press(SFB_R2); step(0, 0.2f);
        press(SFB_R2);
        for (f = 0; f < 4; f++) {
            step(0, f == 0 ? 0.06f : 0.12f);
            snprintf(nm, sizeof(nm), "36_letter_rail_%d", f);
            render(nm, 1280, 720);
        }
        step(0, 1.2f);
        app_select(&g_app, PLAT_PS1, find_title(PLAT_PS1, "Crash Bandicoot"), 0);
        step(0, 0.5f);
    }

    press(SFB_R1); step(0, 0.5f);   /* PS2 */
    app_select(&g_app, PLAT_PS2, find_title(PLAT_PS2, "Gran Turismo 4"), 0);
    step(0, 0.5f);
    press(SFB_SQUARE); step(0, 0.4f);                /* 1.4.0: □ Game Settings, Start Game first */
    render("09a_game_settings_start", 1280, 720);
    press(SFB_DOWN); step(0, 0.3f);                  /* 1.4.1: Category */
    render("09d_game_settings_category", 1280, 720);
    press(SFB_UP); step(0, 0.1f);
    press(SFB_DOWN); step(0, 0.1f);
    press(SFB_DOWN); step(0, 0.1f);
    press(SFB_DOWN); step(0, 0.1f);
    press(SFB_DOWN); step(0, 0.1f);
    press(SFB_DOWN); step(0, 0.3f);                  /* the PS2 Config row (1.4.1: after Category) */
    render("09_game_settings_ps2", 1280, 720);
    render("09_game_settings_ps2_4x3", 960, 720);
    /* the PS2 Config row on a real ISO (demo games have none: fake what the probe finds) */
    g_app.ps2cfg_ok = 1;
    g_app.ps2cfg_avail = 1u | (1u << PS2CFG_NET) | (1u << PS2CFG_GX) | (1u << PS2CFG_CUSTOM);
    g_app.ps2cfg_auto = PS2CFG_CUSTOM;
    g_app.panel_cfg.ps2cfg = PS2CFG_AUTO;
    step(0, 0.1f);
    render("09b_ps2_config_auto", 1280, 720);
    g_app.panel_cfg.ps2cfg = PS2CFG_NET;
    step(0, 0.1f);
    render("09c_ps2_config_net", 1280, 720);
    g_app.panel_cfg.ps2cfg = PS2CFG_AUTO;
    press(SFB_CIRCLE); step(0, 0.4f);

    {   /* 1.4.0: △ Settings: Game Library, Flow Settings, System, About; Home and Power in the corner */
        int k;
        press(SFB_TRIANGLE); step(0, 0.5f);
        render("10_settings", 1280, 720);
        press(SFB_UP); step(0, 0.3f);
        render("10b_settings_home", 1280, 720);
        press(SFB_RIGHT); step(0, 0.3f);
        render("10c_settings_power", 1280, 720);
        press(SFB_DOWN); step(0, 0.2f);
        press(SFB_CROSS); step(0, 0.7f);             /* Game Library */
        render("11c_game_library", 1280, 720);
        press(SFB_CIRCLE); step(0, 0.2f);
        press(SFB_DOWN); step(0, 0.1f);
        press(SFB_CROSS); step(0, 0.7f);             /* Flow Settings */
        bgt_run_now(); step(0, 0.2f);
        render("11_flow_settings", 1280, 720);
        render("11_flow_settings_4x3", 960, 720);
        for (k = 0; k < 3; k++) { press(SFB_RIGHT); step(0, 0.06f); }
        step(0, 0.08f);
        render("11a_bg_carousel_moving", 1280, 720);
        for (k = 0; k < 5; k++) { press(SFB_RIGHT); step(0, 0.06f); }
        step(0, 0.10f);
        render("11a_bg_carousel_picture_loading", 1280, 720);
        step(0, 0.8f);
        for (k = 0; k < 40; k++) { ui_draw(&g_app); step(0, 1.0f / 60.0f); }   /* the background's crossfade plays */
        render("11a_bg_carousel_picture", 1280, 720);
        for (k = 0; k < 8; k++) { press(SFB_LEFT); step(0, 0.03f); }
        step(0, 0.6f);
        for (k = 0; k < 6; k++) press(SFB_DOWN);
        step(0, 0.5f);
        render("11a2_hide_ui_row", 1280, 720);       /* 1.5.2: the list has scrolled: the row clear of the edge */
        for (k = 0; k < 4; k++) press(SFB_DOWN);
        step(0, 0.5f);
        render("11b_flow_settings_sound_controls", 1280, 720);
        press(SFB_CROSS); step(0, 0.5f);             /* Controls */
        render("11f_controls", 1280, 720);
        render("11f_controls_4x3", 960, 720);
        press(SFB_DOWN); press(SFB_DOWN); press(SFB_DOWN); step(0, 0.2f);
        press(SFB_RIGHT); step(0, 0.3f);
        render("11g_controls_square_changed", 1280, 720);
        press(SFB_CIRCLE); step(0, 0.3f);           /* 1.5.1: leaving after a change: keep them? */
        render("11g2_controls_keep", 1280, 720);
        render("11g2_controls_keep_1080p", 1920, 1080);
        press(SFB_CIRCLE); step(0, 0.4f);           /* Undo: closed, the old mapping back */
        press(SFB_CROSS); step(0, 0.4f);            /* Controls again */
        render("11f2_controls_1080p", 1920, 1080);
        press(SFB_DOWN); press(SFB_DOWN); press(SFB_DOWN); step(0, 0.2f);
        press(SFB_RIGHT); step(0, 0.3f);
        for (k = 0; k < 10; k++) press(SFB_DOWN);
        step(0, 0.2f);
        render("11h_controls_reset_row", 1280, 720);
        press(SFB_CROSS); step(0, 0.2f);
        press(SFB_CIRCLE); step(0, 0.4f);
        press(SFB_CIRCLE); step(0, 0.3f);            /* the sections */
        press(SFB_DOWN); step(0, 0.1f);
        press(SFB_CROSS); step(0, 0.7f);             /* System */
        render("11d_system", 1280, 720);
        press(SFB_CROSS); step(0, 0.5f);             /* File Manager */
        render("11i_files_drives", 1280, 720);
        press(SFB_CROSS); step(0, 0.5f);             /* the hard drive */
        render("11j_files_hdd", 1280, 720);
        press(SFB_DOWN); press(SFB_DOWN); press(SFB_CROSS); step(0, 0.5f);   /* packages (after game, music) */
        render("11k_files_packages", 1280, 720);
        press(SFB_DOWN); press(SFB_DOWN); press(SFB_DOWN); step(0, 0.3f);   /* Retro Arcade Pack.pkg */
        render("11l_files_package_selected", 1280, 720);
        press(SFB_CROSS); step(0, 0.3f);
        render("11m_files_install", 1280, 720);
        press(SFB_CIRCLE); step(0, 0.2f);
        press(SFB_CIRCLE); press(SFB_CIRCLE); press(SFB_CIRCLE); step(0, 0.4f);
        press(SFB_CIRCLE); step(0, 0.3f);            /* the sections */
        press(SFB_DOWN); step(0, 0.1f);
        press(SFB_CROSS); step(0, 0.5f);             /* About */
        render("11e_about", 1280, 720);
        render("11e_about_4x3", 960, 720);
        render("11e_about_1080p", 1920, 1080);
        press(SFB_CIRCLE); step(0, 0.4f);
        press(SFB_CIRCLE); step(0, 0.4f);
    }

    press(SFB_CROSS); step(0, 0.4f);
    render("12_after_launch", 1280, 720);
    step(0, 2.5f);

    /* hold circle ~half way */
    step(SFB_CIRCLE, HOLD_EXIT_TIME * 0.5f);
    render("13_exit_hold_half", 1280, 720);
    step(SFB_CIRCLE, HOLD_EXIT_TIME * 0.5f + 0.05f);
    step(0, EXIT_FADE_TIME * 0.5f);
    render("14_exit_fade", 1280, 720);

    /* sample user tab images: a wide single-color logo with a transparent
     * border (as the PS3 loader receives it after trimming) and a small
     * square full-color one */
    {
        static unsigned char wide[240 * 60], sq[64 * 64 * 4];
        int x, y;
        for (y = 0; y < 60; y++)
            for (x = 0; x < 240; x++)
                wide[y * 240 + x] = ((x / 30) % 2 == 0 && y > 6 && y < 54) ? 255 : 0;
        for (y = 0; y < 64; y++)
            for (x = 0; x < 64; x++) {
                unsigned char *q = sq + (y * 64 + x) * 4;
                int in = (x - 32) * (x - 32) + (y - 32) * (y - 32) < 30 * 30;
                q[0] = (unsigned char)(x * 4); q[1] = 80; q[2] = (unsigned char)(255 - y * 4); q[3] = in ? 255 : 0;
            }
        if (r_texture_upload_alpha(TEX_TAB_PS2, 240, 60, wide) == 0) ui_set_tab_image(PLAT_PS2, TEX_TAB_PS2, 240, 60, 1);
        if (r_texture_upload_rgba(TEX_TAB_PS1, 64, 64, sq) == 0) ui_set_tab_image(PLAT_PS1, TEX_TAB_PS1, 64, 64, 0);
        app_init(&g_app, &g_lib, &host);
        guard = 0;
        while (g_app.mode != MODE_FLOW && guard++ < 1200) app_update(&g_app, 0, DT);
        step(0, 1.0f);
        render("15_tab_images", 1280, 720);
    }

    /* every UI color: cover flow, then Flow Settings open on the UI Color row */
    {
        static const char *const names[UI_COLOR_COUNT] = { "blue", "red", "green", "purple", "pink", "orange", "white",
                                                           "cyan", "teal", "gold", "lime", "indigo" };
        int c, k;
        char nm[64];
        for (c = 0; c < UI_COLOR_COUNT; c++) {
            g_app.settings.ui_color = c;
            snprintf(nm, sizeof(nm), "16_color_%d_%s_flow", c, names[c]);
            render(nm, 1280, 720);
        }
        press(SFB_START); step(0, 0.3f);
        press(SFB_DOWN); press(SFB_CROSS); step(0, 0.5f);   /* 1.4.0: Flow Settings > UI Color */
        press(SFB_DOWN);
        step(0, 0.4f);
        for (c = 0; c < UI_COLOR_COUNT; c++) {
            g_app.settings.ui_color = c;
            snprintf(nm, sizeof(nm), "17_color_%d_%s_settings", c, names[c]);
            render(nm, 1280, 720);
        }
        press(SFB_CIRCLE); press(SFB_CIRCLE); step(0, 0.4f);
    }

    /* milestone 2: real cover art (synthetic stand-ins; 1 in 5 has none) */
    g_app.settings.ui_color = UI_COLOR_BLUE;
    pv_covers_on(1);
    app_select(&g_app, PLAT_PS2, find_title(PLAT_PS2, "Gran Turismo 4"), 0);
    g_app.tab = PLAT_PS2;
    step_covers(1.0f);
    render("18_covers_ps2", 1280, 720);
    render("19_covers_ps2_1080p", 1920, 1080);
    press(SFB_R1); step_covers(1.0f);
    render("20_covers_ps3", 1280, 720);
    press(SFB_L1); press(SFB_L1); step_covers(1.0f);
    render("21_covers_ps1", 1280, 720);
    /* a few frames after the covers arrive: mid fade-in */
    press(SFB_R1); step(0, 0.5f);
    app_select(&g_app, PLAT_PS2, find_title(PLAT_PS2, "Ape Escape - Pumped & Primed"), 0);
    cc_invalidate(&g_app.covers);
    cover_cancel_all(&g_pv_loader);
    step(0, 0.02f);
    while (cover_worker_step(&g_pv_loader)) { }
    step(0, 0.10f);
    render("22_covers_fading_in", 1280, 720);
    /* case images (raw RGBA dumps; only used if SF_PREVIEW_CASES points at them) */
    {
        static const float geo[3][6] = { { 275, 250, 30, 5, 240, 240 }, { 270, 390, 0, 10, 260, 370 }, { 270, 340, 0, 30, 260, 300 } };
        const char *dir = getenv("SF_PREVIEW_CASES");
        int p, loaded = 0;
        for (p = 0; dir && p < 3; p++) {
            char fn[512];
            FILE *f;
            int w = 0, h = 0;
            snprintf(fn, sizeof(fn), "%s/ps%d.rgba", dir, p + 1);
            f = fopen(fn, "rb");
            if (f && fscanf(f, "%d %d", &w, &h) == 2 && fgetc(f) == '\n' && w > 0 && h > 0) {
                unsigned char *px = (unsigned char *)malloc((size_t)w * h * 4);
                if (px && fread(px, 1, (size_t)w * h * 4, f) == (size_t)w * h * 4 &&
                    r_texture_upload_rgba(TEX_CASE_PS1 + p, w, h, px) == 0) {
                    layout_set_case_image(p, (float)w, (float)h, geo[p][2] / geo[p][0] * w, geo[p][3] / geo[p][1] * h,
                                          geo[p][4] / geo[p][0] * w, geo[p][5] / geo[p][1] * h);
                    ui_set_case_image(p, TEX_CASE_PS1 + p);
                    loaded++;
                }
                free(px);
            }
            if (f) fclose(f);
        }
        if (loaded) {
            cc_invalidate(&g_app.covers);
            cover_cancel_all(&g_pv_loader);
            app_select(&g_app, PLAT_PS3, 6, 0);
            press(SFB_R1); step_covers(1.0f);
            render("25_case_images_ps3", 1280, 720);
            press(SFB_L1); step_covers(1.0f);
            render("26_case_images_ps2", 1280, 720);
            press(SFB_L1); step_covers(1.0f);
            render("27_case_images_ps1", 1280, 720);
            press(SFB_R1); step_covers(0.6f);    /* PS2 */
            if (getenv("SF_PREVIEW_GLIDE_CASES")) {   /* 1.0: fast scrolling with case images */
                int k, fr = 0;
                char nm2[64];
                for (k = 0; k < 150; k++) {
                    app_update(&g_app, SFB_STICK_RIGHT, DT); ui_update_targets(&g_app);
                    if (k >= 100 && !(k % 10)) { snprintf(nm2, sizeof(nm2), "glide_cases_%02d", fr++); render(nm2, 1280, 720); }
                }
                step(0, 1.0f);
            }
            {
                int st;
                char nm[64];
                for (st = 0; st < 4; st++) {
                    ui_set_info_style(st);
                    snprintf(nm, sizeof(nm), "30_info_style_%d", st);
                    render(nm, 1280, 720);
                }
                ui_set_info_style(2);
            }
            {
                static const int bgs[] = { BG_ANIMATED, BG_AURORA, BG_FIREFLIES, BG_RIBBONS, BG_HALO, BG_TWILIGHT };
                int b, c2;
                char nm[64];
                double t0 = g_app.time;
                for (b = 0; b < 6; b++) {
                    g_app.settings.background = bgs[b];
                    g_app.time = t0 + 7.0 + b * 3.1;
                    snprintf(nm, sizeof(nm), "31_bg_%d_%s", b, settings_background_name(bgs[b]));
                    render(nm, 1280, 720);
                }
                /* the same styles in other UI colors */
                for (c2 = 1; c2 < 5; c2 += 3)
                    for (b = 1; b < 6; b++) {
                        g_app.settings.ui_color = c2;
                        g_app.settings.background = bgs[b];
                        snprintf(nm, sizeof(nm), "32_bg_%s_%s", settings_background_name(bgs[b]), settings_color_name(c2));
                        render(nm, 1280, 720);
                    }
                g_app.settings.ui_color = UI_COLOR_BLUE;
                g_app.settings.background = BG_ANIMATED;
                g_app.time = t0;
            }
            /* the built-in Stage background (raw dumps of art/stage.*; SF_PREVIEW_STAGE dir) */
            {
                const char *sdir = getenv("SF_PREVIEW_STAGE");
                char a1[512], a2[512];
                if (sdir) {
                    snprintf(a1, sizeof(a1), "%s/stage.rgba", sdir);
                    snprintf(a2, sizeof(a2), "%s/shapes.rgba", sdir);
                    if (load_raw_alpha(a1, TEX_STAGE, TEX_STAGE_HI) == 0 && load_raw(a2, TEX_STAGE_SHAPES, NULL, NULL) == 0) {
                        char a3[512];
                        FILE *ff;
                        snprintf(a3, sizeof(a3), "%s/rib.rgba", sdir);
                        ff = fopen(a3, "rb");
                        if (ff) {
                            int rw = 0, rh = 0;
                            if (fscanf(ff, "%d %d", &rw, &rh) == 2 && fgetc(ff) == '\n') {
                                unsigned char *px = (unsigned char *)malloc((size_t)rw * rh);
                                if (px && fread(px, 1, (size_t)rw * rh, ff) == (size_t)rw * rh &&
                                    r_texture_upload_alpha(TEX_STAGE_RIB, rw, rh, px) == 0) ui_set_stage_ribbons(TEX_STAGE_RIB);
                                free(px);
                            }
                            fclose(ff);
                        }
                        snprintf(a3, sizeof(a3), "%s/glow.rgba", sdir);
                        ff = fopen(a3, "rb");
                        if (ff) {
                            int gw = 0, gh = 0;
                            if (fscanf(ff, "%d %d", &gw, &gh) == 2 && fgetc(ff) == '\n') {
                                unsigned char *px = (unsigned char *)malloc((size_t)gw * gh);
                                if (px && fread(px, 1, (size_t)gw * gh, ff) == (size_t)gw * gh &&
                                    r_texture_upload_alpha(TEX_STAGE_GLOW, gw, gh, px) == 0) ui_set_stage_glow(TEX_STAGE_GLOW);
                                free(px);
                            }
                            fclose(ff);
                        }
                        snprintf(a3, sizeof(a3), "%s/fx.rgba", sdir);
                        ff = fopen(a3, "rb");
                        if (ff) {
                            int fw = 0, fh = 0;
                            if (fscanf(ff, "%d %d", &fw, &fh) == 2 && fgetc(ff) == '\n') {
                                unsigned char *px = (unsigned char *)malloc((size_t)fw * fh);
                                if (px && fread(px, 1, (size_t)fw * fh, ff) == (size_t)fw * fh &&
                                    r_texture_upload_alpha(TEX_STAGE_FX, fw, fh, px) == 0) ui_set_stage_fx(TEX_STAGE_FX);
                                free(px);
                            }
                            fclose(ff);
                        }
                        int f;
                        char nm[64];
                        double t0 = g_app.time;
                        ui_set_stage(TEX_STAGE, TEX_STAGE_SHAPES);
                        g_app.settings.background = BG_STAGE;
                        render("34_stage_ps2_layered", 1280, 720);   /* the old layered drawing, to compare */
                        {   /* 0.6.5: the composited Stage (what the PS3 draws) */
                            static unsigned char *sb, *sr, *sg;
                            int bw = 0, bh = 0, rw = 0, rh = 0, gw = 0, gh = 0;
                            sb = read_raw_gray(a1, &bw, &bh);
                            snprintf(a3, sizeof(a3), "%s/rib.rgba", sdir); sr = read_raw_gray(a3, &rw, &rh);
                            snprintf(a3, sizeof(a3), "%s/glow.rgba", sdir); sg = read_raw_gray(a3, &gw, &gh);
                            if (sb && sr && sg) ui_set_stage_sources(sb, bw, bh, sr, rw, rh, sg, gw, gh);
                        }
                        render("34_stage_ps2", 1280, 720);
                        render("34_stage_ps2_1080p", 1920, 1080);
                        if (getenv("SF_PREVIEW_TRANS")) {  /* 0.8.7: Stage -> Drift (the cases move), Orange -> White */
                            int fr = 0, k;
                            char nm2[64];
                            float keepc = g_app.music_card_t;
                            g_app.music_card_t = g_app.music_card_len;
                            g_app.settings.ui_color = UI_COLOR_ORANGE; step(0, 1.0f);
                            for (k = 0; k < 10; k++) { snprintf(nm2, sizeof(nm2), "anim_trans_%03d", fr++); render(nm2, 640, 360); step(0, 1.0f / 30.0f); }
                            g_app.settings.background = BG_ANIMATED;
                            for (k = 0; k < 30; k++) { snprintf(nm2, sizeof(nm2), "anim_trans_%03d", fr++); render(nm2, 640, 360); step(0, 1.0f / 30.0f); }
                            g_app.settings.ui_color = UI_COLOR_WHITE;
                            for (k = 0; k < 30; k++) { snprintf(nm2, sizeof(nm2), "anim_trans_%03d", fr++); render(nm2, 640, 360); step(0, 1.0f / 30.0f); }
                            g_app.settings.background = BG_STAGE;
                            for (k = 0; k < 30; k++) { snprintf(nm2, sizeof(nm2), "anim_trans_%03d", fr++); render(nm2, 640, 360); step(0, 1.0f / 30.0f); }
                            g_app.settings.ui_color = UI_COLOR_BLUE; step(0, 1.5f);
                            g_app.music_card_t = keepc;
                        }
                        if (getenv("SF_PREVIEW_FADE")) {   /* 0.8.5: a new UI colour, then a new background, crossfading */
                            int fr = 0, k;
                            char nm2[64];
                            float keepc = g_app.music_card_t;
                            g_app.music_card_t = g_app.music_card_len;
                            g_app.settings.ui_color = UI_COLOR_RED;
                            for (k = 0; k < 30; k++) { snprintf(nm2, sizeof(nm2), "anim_fade_%03d", fr++); render(nm2, 640, 360); step(0, 1.0f / 30.0f); }
                            g_app.settings.background = BG_AURORA;
                            for (k = 0; k < 26; k++) { snprintf(nm2, sizeof(nm2), "anim_fade_%03d", fr++); render(nm2, 640, 360); step(0, 1.0f / 30.0f); }
                            g_app.settings.background = BG_STAGE;
                            g_app.settings.ui_color = UI_COLOR_BLUE;
                            for (k = 0; k < 30; k++) { snprintf(nm2, sizeof(nm2), "anim_fade_%03d", fr++); render(nm2, 640, 360); step(0, 1.0f / 30.0f); }
                            g_app.music_card_t = keepc;
                        }
                        {   /* 0.8.0: the panels on the Stage, with case images */
                            press(SFB_TRIANGLE); step(0, 0.8f);
                            render("34c_stage_game_settings", 1280, 720);
                            render("34c_stage_game_settings_1080p", 1920, 1080);
                            press(SFB_CIRCLE); step(0, 0.5f);
                            press(SFB_START); step(0, 0.8f);
                            render("34d_stage_flow_settings", 1280, 720);
                            {   /* 0.9.5: the same frosted card on the drawn backgrounds */
                                int keepbg = g_app.settings.background;
                                /* 0.9.7: a frame first (the background's fade starts when it's drawn) */
                                g_app.settings.background = BG_ANIMATED; render("34h_fade_start", 640, 360); step(0, 1.0f);
                                render("34h_drift_flow_settings", 1280, 720);
                                g_app.settings.background = BG_RIBBONS; render("34i_fade_start", 640, 360); step(0, 1.0f);
                                render("34i_ribbons_flow_settings", 1280, 720);
                                g_app.settings.background = keepbg; step(0, 1.0f);
                            }
                            press(SFB_CROSS); step(0, 0.8f);
                            render("34e_stage_appearance_1080p", 1920, 1080);
                            press(SFB_CIRCLE); step(0, 0.3f);
                            {   /* 0.8.7: About on the Stage (the frosted card's edges) */
                                int q;
                                for (q = 0; q < 4; q++) { press(SFB_DOWN); step(0, 0.05f); }
                                press(SFB_CROSS); step(0, 0.8f);
                                render("34f_stage_about_1080p", 1920, 1080);
                                press(SFB_CIRCLE); step(0, 0.5f);
                                press(SFB_UP); press(SFB_UP); step(0, 0.1f);
                                press(SFB_DOWN); press(SFB_DOWN); step(0, 0.1f);
                                press(SFB_CROSS); step(0, 0.7f);              /* System */
                                for (q = 0; q < 3; q++) { press(SFB_DOWN); step(0, 0.05f); }
                                press(SFB_CROSS); step(0, 0.8f);              /* 0.8.7: Storage */
                                render("34g_stage_storage", 1280, 720);
                                press(SFB_CIRCLE); step(0, 0.5f);
                                press(SFB_CIRCLE); step(0, 0.3f);
                                for (q = 0; q < 2; q++) { press(SFB_DOWN); step(0, 0.05f); }
                            }
                            press(SFB_CIRCLE); step(0, 0.5f);
                        }
                        if (getenv("SF_PREVIEW_DISPLAY")) {   /* 0.7.2: display mode on the Stage */
                            g_app.display = 1; g_app.display_t = 1.0f;
                            render("34_stage_display", 1280, 720);
                            g_app.display = 0; g_app.display_t = 0.0f;
                        }
                        if (getenv("SF_PREVIEW_REVEAL")) {   /* 0.6.9: the Stage reveal loading screen, frame by frame */
                            int fr;
                            char nm2[64];
                            double tsave = g_app.time;
                            float lt;
                            g_app.mode = MODE_LOADING; g_app.rescan = 0; g_app.reveal_start = -1000.0f;
                            g_app.load_step = LOAD_SCAN;
                            for (fr = 0, lt = 0.0f; lt < 5.2f; lt += 0.1f, fr++) {
                                g_app.load_t = lt; g_app.time = tsave + lt;
                                g_app.load_shown = sf_clampf((lt - 0.8f) / 3.8f, 0.0f, 1.0f);
                                sf_strlcpy(g_app.load_status, lt < 3.0f ? "Scanning PS2 games\xE2\x80\xA6" : "Doing the Heavy Lifting", sizeof(g_app.load_status));
                                snprintf(nm2, sizeof(nm2), "anim_reveal_%03d", fr);
                                render(nm2, 1280, 720);
                            }
                            g_app.mode = MODE_FLOW;
                            for (lt = 0.0f; lt <= 1.0f; lt += 0.1f, fr++) {   /* and into the cover flow */
                                g_app.intro = lt; g_app.time += 0.11;
                                snprintf(nm2, sizeof(nm2), "anim_reveal_%03d", fr);
                                render(nm2, 1280, 720);
                            }
                            g_app.intro = 1.0f; g_app.time = tsave;
                        }
                        if (getenv("SF_PREVIEW_RESCAN")) {   /* 0.7.1: Rescan Library on Stage, frame by frame */
                            int fr = 0, i2;
                            char nm2[64];
                            g_app.mode = MODE_FLOW; g_app.intro = 1.0f;
                            press(SFB_START); step(0, 0.3f);
                            press(SFB_CROSS); step(0, 0.2f);                                     /* Game Library */
                            for (i2 = 0; i2 < 8; i2++) press(SFB_DOWN);                          /* Rescan Library (the last row) */
                            step(0, 0.2f);
                            press(SFB_CROSS);
                            for (fr = 0; fr < 40; fr++) {
                                snprintf(nm2, sizeof(nm2), "anim_rescan_stage_%03d", fr);
                                render(nm2, 1280, 720);
                                step(0, 0.1f);
                            }
                            step(0, 1.0f);
                        }
                        if (getenv("SF_PREVIEW_CARD")) {   /* 0.7.0: the loading screen of the other backgrounds */
                            int fr = 0, bgk;
                            char nm2[64];
                            double tsave = g_app.time;
                            float lt;
                            static const int bgs2[2] = { BG_AURORA, BG_RIBBONS };
                            for (bgk = 0; bgk < 2; bgk++) {
                                g_app.settings.background = bgs2[bgk];
                                g_app.mode = MODE_LOADING; g_app.rescan = 0; g_app.reveal_start = -1000.0f;
                                g_app.load_step = LOAD_SCAN;
                                for (lt = 0.0f; lt < 4.0f; lt += 0.1f, fr++) {
                                    g_app.load_t = lt; g_app.time = tsave + lt;
                                    g_app.load_shown = sf_clampf((lt - 0.6f) / 3.0f, 0.0f, 1.0f);
                                    sf_strlcpy(g_app.load_status, "Scanning PS2 games\xE2\x80\xA6", sizeof(g_app.load_status));
                                    snprintf(nm2, sizeof(nm2), "anim_card_%03d", fr);
                                    render(nm2, 1280, 720);
                                }
                                g_app.mode = MODE_FLOW;
                                for (lt = 0.0f; lt <= 1.0f; lt += 0.1f, fr++) {
                                    g_app.intro = lt; g_app.time += 0.11;
                                    snprintf(nm2, sizeof(nm2), "anim_card_%03d", fr);
                                    render(nm2, 1280, 720);
                                }
                            }
                            g_app.intro = 1.0f; g_app.time = tsave; g_app.settings.background = BG_STAGE;
                        }
                        if (getenv("SF_PREVIEW_THUMBS")) {   /* 0.8.0: each background alone, White UI color */
                            int b, keepc = g_app.settings.ui_color;
                            char p2[512];
                            g_app.settings.ui_color = UI_COLOR_WHITE;
                            for (b = 0; b < BG_COUNT; b++) {
                                int fw;
                                if (b == BG_CUSTOM) continue;
                                for (fw = 0; fw < 30; fw++) ui_draw_background_only(&g_app, b);
                                set_screen(1280, 720);
                                ui_draw_background_only(&g_app, b);
                                snprintf(p2, sizeof(p2), "%s/thumb_%d.ppm", g_outdir, b);
                                soft_write_ppm(p2);
                            }
                            g_app.settings.ui_color = keepc;
                            for (b = 0; b < 30; b++) ui_draw(&g_app);
                        }
                        {   /* the background alone (no cases), to check its edges */
                            int keep = g_lib.tab[g_app.tab].count;
                            g_lib.tab[g_app.tab].count = 0;
                            render("34b_stage_background_only", 1280, 720);
                            g_lib.tab[g_app.tab].count = keep;
                        }
                        press(SFB_R2); step(0, 0.25f);
                        render("37_letter_rail_stage", 1280, 720);
                        step(0, 1.2f);
                        g_app.time = t0;
                        {
                            int uc;
                            for (uc = 0; uc < UI_COLOR_COUNT; uc++) {
                                int fw;
                                g_app.settings.ui_color = uc;
                                for (fw = 0; fw < 30; fw++) ui_draw(&g_app);   /* 0.7.5: the new colour is made in steps */
                                snprintf(nm, sizeof(nm), "35_stage_%d_%s", uc, settings_color_name(uc));
                                render(nm, 1280, 720);
                            }
                            g_app.settings.ui_color = UI_COLOR_BLUE;
                        }
                        for (f = 0; f < 48; f++) {           /* 24 s of motion, played back fast in a GIF */
                            g_app.time = t0 + f * 0.5;
                            snprintf(nm, sizeof(nm), "anim/stage_%02d", f);
                            render(nm, 640, 360);
                        }
                        g_app.time = t0;
                        g_app.settings.background = BG_ANIMATED;
                    }
                }
            }
            g_app.sleep_t = 1.0f;
            render("28_sleep_dimmed", 1280, 720);
            g_app.sleep_t = 0.0f;
            g_app.settings.cases = 0;
            render("29_custom_cases_off", 1280, 720);
            g_app.settings.cases = 1;
            ui_clear_case_images();
        }
    }

    /* fix 1: letter jump in a UI color, Show Game Info off */
    g_app.settings.ui_color = 0;
    press(SFB_R2); step(0, 0.12f);
    render("23_letter_blue", 1280, 720);
    step(0, 1.2f);
    g_app.settings.ui_color = UI_COLOR_BLUE;
    g_app.settings.show_info = 0;
    render("24_no_game_info", 1280, 720);
    g_app.settings.show_info = 1;
    {   /* 1.3.0: the tab bar's new tabs and the Web tab */
        int k;
        g_app.pkgi_installed = 1;
        snprintf(g_app.pkgi_title, sizeof(g_app.pkgi_title), "PKGi PS3 RUS MOD");
        snprintf(g_app.pkgi_ver, sizeof(g_app.pkgi_ver), "1.30");
        while (g_app.sect != SECT_PKGI && g_app.tab != PLAT_PS3) { press(SFB_R1); step(0, 0.4f); }
        press(SFB_R1); step(0, SECT_ANIM_TIME * 0.4f);
        render("50_tab_to_pkgi_mid", 1280, 720);
        step(0, 0.6f);
        render("51_tab_pkgi", 1280, 720);
        press(SFB_R1); step(0, 0.6f);
        render("52_tab_web_home", 1280, 720);
        render("52_tab_web_home_1080p", 1920, 1080);
        press(SFB_DOWN); step(0, 0.1f);                        /* 1.4.1: Saved Sites */
        press(SFB_DOWN); step(0, 0.3f);
        render("52c_web_saved_sites", 1280, 720);
        press(SFB_RIGHT); step(0, 0.3f);
        press(SFB_TRIANGLE); step(0, 0.3f);
        render("52d_web_saved_site_remove", 1280, 720);
        press(SFB_UP); step(0, 0.1f);
        press(SFB_UP); step(0, 0.3f);
        snprintf(g_osk_text, sizeof(g_osk_text), "ps3 homebrew");
        press(SFB_CROSS);
        for (k = 0; k < 6; k++) step(0, 0.1f);
        step(0, 0.5f);
        render("53_web_results", 1280, 720);
        press(SFB_DOWN); press(SFB_CROSS);
        for (k = 0; k < 6; k++) step(0, 0.1f);
        step(0, 0.6f);
        render("54_web_page", 1280, 720);
        for (k = 0; k < 40; k++) { ui_draw(&g_app); step(0, 1.0f / 60.0f); }
        render("54b_web_page_pictures", 1280, 720);
        for (k = 0; k < 12; k++) { press(SFB_DOWN); step(0, 0.05f); }
        for (k = 0; k < 40; k++) { ui_draw(&g_app); step(0, 1.0f / 60.0f); }
        render("55_web_page_scrolled", 1280, 720);
        press(SFB_CIRCLE); step(0, 0.3f);
        press(SFB_CIRCLE); step(0, 0.5f);
        press(SFB_DOWN); step(0, 0.3f);                        /* the images bar */
        render("52b_web_home_images_bar", 1280, 720);
        snprintf(g_osk_text, sizeof(g_osk_text), "mountain lake");
        press(SFB_CROSS);
        for (k = 0; k < 80; k++) step(0, 0.05f);
        press(SFB_RIGHT); step(0, 0.5f);
        for (k = 0; k < 40; k++) { ui_draw(&g_app); step(0, 1.0f / 60.0f); }   /* thumbnails are asked for as they're drawn */
        render("56_web_images", 1280, 720);
        press(SFB_CROSS);
        for (k = 0; k < 8; k++) step(0, 0.1f);
        render("57_web_viewer", 1280, 720);
        press(SFB_CIRCLE); step(0, 0.3f);
        press(SFB_CIRCLE); step(0, 0.3f);
        step(0, 0.2f);                                          /* an empty images search: popular wallpapers */
        snprintf(g_osk_text, sizeof(g_osk_text), "%s", "");
        press(SFB_CROSS);
        for (k = 0; k < 40; k++) step(0, 0.05f);
        for (k = 0; k < 40; k++) { ui_draw(&g_app); step(0, 1.0f / 60.0f); }
        render("58_web_wallpapers", 1280, 720);
        press(SFB_CROSS);
        for (k = 0; k < 8; k++) step(0, 0.1f);
        render("59_web_viewer_wallpaper", 1280, 720);
        press(SFB_CROSS);
        for (k = 0; k < 8; k++) step(0, 0.1f);
        render("60_web_set_background", 1280, 720);
    }
    {   /* 1.3.0: a console with no games (no demo library on the PS3) */
        g_app_demo_library = 0;
        lib_clear_tab(&g_lib, PLAT_PS1);
        lib_clear_tab(&g_lib, PLAT_PS2);
        lib_clear_tab(&g_lib, PLAT_PS3);
        while (g_app.sect != SECT_GAMES) { press(SFB_L1); step(0, 0.4f); }
        step(0, 0.6f);
        render("61_no_games", 1280, 720);
    }
    pv_covers_on(0);
    soft_shutdown();
    return 0;
}

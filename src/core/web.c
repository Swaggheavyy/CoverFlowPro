/* web.c - the Web tab (1.3.0): what is shown, the web thread, the controls
 * and the drawing. The parsing is in web_parse.c. See web.h. */
#include "web.h"
#include "anim.h"
#include "coverart.h"     /* cover_image_dims */
#include "draw.h"
#include "font.h"
#include "icons.h"
#include "log.h"
#include "render.h"
#include "sound.h"
#include "theme.h"
#include "util.h"
#include "xreg.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UA_HEADERS "Accept-Language: en-US,en;q=0.8\r\n"
#define QUERY_MAX  200

enum { WV_HOME = 0, WV_RESULTS, WV_PAGE, WV_IMAGES, WV_VIEW };
enum { MODE_WEB = 0, MODE_IMAGES, MODE_WALL, MODE_ADDR, MODE_COUNT };
enum { J_NONE = 0, J_SEARCH, J_PAGE, J_IMG, J_VIEW, J_SAVE };
enum { S_FREE = 0, S_QUEUED, S_DECODED, S_READY, S_FAILED };
enum { FOC_LINK = 0, FOC_PIC = 1 };

static const char *const k_tile_name[MODE_COUNT] = { "Web Search", "Images", "Wallpapers", "Go to Address" };
/* 1.3.0: the start page is two search bars, like a search engine's */
static const char *const k_bar_hint[2] = { "Search the web or type an address", "Search images and wallpapers" };
static const char *const k_osk_title[MODE_COUNT] = { "Search the web, or type an address", "Search images and wallpapers", "Search wallpapers", "Web address" };

typedef struct {
    int type, gen, slot, mode, more;
    uint32_t key;
    char url[WEB_URL_MAX];
    char q[QUERY_MAX + 8];
    char referer[WEB_URL_MAX];
} Job;

typedef struct {
    volatile int state;
    uint32_t key;
    int w, h;
    uint8_t *rgba;
    double used;
} Slot;

typedef struct { float y, h; int block; uint32_t s, e; } Line;   /* s, e: text offsets; block -1: a gap */
typedef struct { int kind, idx, line; } Foc;

typedef struct {
    int view, mode;
    char q[QUERY_MAX + 8];
    char url[WEB_URL_MAX];
    float scroll;
    int focus;
} Hist;

#define JOBQ 48
#define HIST_MAX 24

static struct {
    WebHost host;
    int ready, threaded;
    volatile int quit;
    volatile int lock;
    double now;
    float dt;

    /* what is shown */
    int view, tile;
    float view_t;
    int osk_on, osk_mode;        /* the keyboard is open, for which tile */
    char status[160];
    int status_err, busy;

    /* search */
    int mode;
    char query[QUERY_MAX + 8];
    WebResult *res; int nres, rfocus; Spring rscroll;
    WebImage *img; int nimg, ifocus, img_next, img_done, img_more_busy; Spring iscroll;

    /* a page */
    WebDoc *doc;
    Line *line; int nlines, cap_lines;
    Foc *foc; int nfoc, pfocus;
    float doc_h, layout_w;
    Spring pscroll;
    char page_url[WEB_URL_MAX];

    /* the picture viewer */
    int vidx;                    /* index in img (-1: a page's picture) */
    char vurl[WEB_URL_MAX], vtitle[160], vsite[96], vref[WEB_URL_MAX];
    int vstate;                  /* 0 loading, 1 shown, -1 failed */
    int vw, vh, vsw, vsh;        /* decoded size, the file's size */
    char vfile[256];
    int vthumb_tex;
    int saving;

    Hist hist[HIST_MAX]; int nhist;
    /* 1.4.1: Saved Sites */
    struct { char url[WEB_URL_MAX]; char title[96]; } site[WEB_SITES_MAX];
    int nsites, site_sel, del_idx;
    double del_t;
    char title_for[WEB_URL_MAX];   /* a page that came: its saved site may take its name */
    Slot slot[R_WEB_SLOTS];
    int gen;

    /* the web thread's queue and results (under lock) */
    Job q[JOBQ]; int qn;
    Job big; int big_set;
    volatile int done_type, done_gen, done_status;
    WebResult *p_res; int p_nres;
    WebImage *p_img; int p_nimg;
    WebDoc *p_doc;
    char p_url[WEB_URL_MAX];
    char p_msg[160];
    uint8_t *v_rgba; int v_w, v_h, v_sw, v_sh;
    char save_name[128];
    uint8_t *buf;                /* the web thread's download buffer */
} W;

/* ------------------------------------------------------------------ */
/* lock, queue                                                         */

static void lk(void)
{
    while (__sync_lock_test_and_set(&W.lock, 1)) { if (W.host.sleep_ms) W.host.sleep_ms(0); }
}
static void ulk(void) { __sync_lock_release(&W.lock); }

static float SW(void) { return d_screen()->W; }
static float SH(void) { return d_screen()->H; }

static void set_status(const char *msg, int err)
{
    sf_strlcpy(W.status, msg ? msg : "", sizeof(W.status));
    W.status_err = err;
}

static void queue_big(int type, const char *url, const char *q, int mode, int more)
{
    Job j;
    memset(&j, 0, sizeof(j));
    j.type = type; j.gen = W.gen; j.mode = mode; j.more = more;
    if (url) sf_strlcpy(j.url, url, sizeof(j.url));
    if (q) sf_strlcpy(j.q, q, sizeof(j.q));
    lk();
    W.big = j;
    W.big_set = 1;
    ulk();
}

/* ------------------------------------------------------------------ */
/* picture slots (main thread)                                         */

static uint32_t url_key(const char *u) { return sf_hash(u) ^ (uint32_t)strlen(u) * 2654435761u; }

/* the texture for a picture, -1 while it isn't there (asks for it) */
static int pic_tex(const char *url, const char *referer, int *w, int *h)
{
    uint32_t key;
    int i, best = -1;
    double oldest = 1e30;
    if (!url || !url[0]) return -1;
    key = url_key(url);
    for (i = 0; i < R_WEB_SLOTS; i++) {
        Slot *s = &W.slot[i];
        if (s->key == key && s->state != S_FREE) {
            s->used = W.now;
            if (s->state == S_READY) { if (w) *w = s->w; if (h) *h = s->h; return TEX_WEB0 + i; }
            return -1;
        }
    }
    /* a free slot, else the one shown longest ago (not this moment) */
    for (i = 0; i < R_WEB_SLOTS; i++) {
        Slot *s = &W.slot[i];
        if (s->state == S_FREE) { best = i; break; }
        if ((s->state == S_READY || s->state == S_FAILED) && s->used < W.now - 0.25 && s->used < oldest) { oldest = s->used; best = i; }
    }
    if (best < 0) return -1;
    lk();
    if (W.qn < JOBQ) {
        Job *j = &W.q[W.qn++];
        memset(j, 0, sizeof(*j));
        j->type = J_IMG; j->slot = best; j->key = key;
        sf_strlcpy(j->url, url, sizeof(j->url));
        if (referer) sf_strlcpy(j->referer, referer, sizeof(j->referer));
        W.slot[best].state = S_QUEUED;
        W.slot[best].key = key;
        W.slot[best].used = W.now;
    }
    ulk();
    return -1;
}

static int pic_failed(const char *url)
{
    uint32_t key = url_key(url);
    int i;
    for (i = 0; i < R_WEB_SLOTS; i++) if (W.slot[i].key == key && W.slot[i].state == S_FAILED) return 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* the web thread                                                      */

static int fetch(const char *url, const char *extra, uint32_t cap, uint32_t *len, char *final_url, char *ctype)
{
    char hdr[WEB_URL_MAX + 200];
    snprintf(hdr, sizeof(hdr), UA_HEADERS "%s", extra ? extra : "");
    if (final_url) final_url[0] = '\0';
    if (ctype) ctype[0] = '\0';
    return W.host.get(url, hdr, W.buf, cap, len, final_url, WEB_URL_MAX, ctype, 96);
}

static const char *err_text(int st)
{
    if (st == WEB_E_DNS) return "Couldn't find the site. Is the PS3 online?";
    if (st == WEB_E_TLS) return "This site needs a newer connection than the PS3 can make";
    if (st == WEB_E_BIG) return "That's too big to open here";
    if (st < 0) return "Couldn't connect to the site";
    if (st == 404) return "Page not found (404)";
    if (st == 403) return "The site refused (403)";
    if (st == 429) return "The site says: too many requests. Try again in a minute";
    return NULL;
}

static void run_search(const Job *j)
{
    char enc[QUERY_MAX * 3 + 8], url[WEB_URL_MAX], fu[WEB_URL_MAX], ct[96];
    uint32_t len = 0;
    int st = WEB_E_NET, n = 0;
    WebResult *res = NULL;
    WebImage *img = NULL;
    char msg[160] = "";
    web_query_encode(j->q, enc, sizeof(enc));
    if (j->mode == MODE_WEB) {
        /* 1.3.0: DuckDuckGo first; when it holds back (HTTP 202: too many
         * searches from this address) its Lite page, then Bing */
        static const char *const names[3] = { "DuckDuckGo", "DuckDuckGo Lite", "Bing" };
        int e, first_st = 0;
        res = (WebResult *)calloc(WEB_MAX_RESULTS, sizeof(WebResult));
        for (e = 0; e < 3 && res && n == 0; e++) {
            if (e == 0) snprintf(url, sizeof(url), "https://html.duckduckgo.com/html/?q=%s", enc);
            else if (e == 1) snprintf(url, sizeof(url), "https://lite.duckduckgo.com/lite/?q=%s", enc);
            else snprintf(url, sizeof(url), "https://www.bing.com/search?q=%s&form=QBLH", enc);
            len = 0;
            st = fetch(url, "Accept: text/html\r\n", WEB_PAGE_MAX, &len, fu, ct);
            if (st == 200) {
                if (e == 0) n = web_parse_ddg((const char *)W.buf, len, res, WEB_MAX_RESULTS);
                else if (e == 1) n = web_parse_ddg_lite((const char *)W.buf, len, res, WEB_MAX_RESULTS);
                else n = web_parse_bing_web((const char *)W.buf, len, res, WEB_MAX_RESULTS);
            }
            if (e == 0) first_st = st;
            log_printf("web: search \"%s\" on %s: HTTP %d, %u bytes, %d results", j->q, names[e], st, (unsigned)len, n);
            if (st < 0 && st != WEB_E_TLS) break;          /* no connection at all: no point trying the others */
        }
        if (!n) sf_strlcpy(msg, err_text(st) ? err_text(st) : (st == 200 || first_st == 200) ? "No results" : "The search engines didn't answer (try again)", sizeof(msg));
    } else {
        /* 1.3.0: pictures and wallpapers in one search, from four places at
         * once: Bing (the web's pictures), Wallhaven (16:9 HD wallpapers, SFW),
         * Wikimedia Commons and Openverse (free photos). Bing at times answers
         * scripts with nothing, Wallhaven with HTTP 502: the others still fill
         * the grid. j->more = the page (0, 1, 2...). An empty search: the most
         * popular wallpapers. */
        enum { SRC_BING, SRC_WALL, SRC_COMMONS, SRC_OPEN, NSRC };
        static const char *const src_name[NSRC] = { "Bing", "Wallhaven", "Wikimedia", "Openverse" };
        WebImage *part[NSRC];
        int got[NSRC], si, k, any_ok = 0, last_st = 0;
        img = (WebImage *)calloc(WEB_MAX_IMAGES, sizeof(WebImage));
        for (si = 0; si < NSRC; si++) {
            got[si] = 0;
            part[si] = (WebImage *)calloc(40, sizeof(WebImage));
            if (!part[si] || !img) continue;
            if (!j->q[0] && si != SRC_WALL) continue;
            len = 0;
            if (si == SRC_BING) {
                snprintf(url, sizeof(url), "https://www.bing.com/images/async?q=%s&first=%d&count=35&mmasync=1", enc, j->more * 35);
                st = fetch(url, "Accept: text/html\r\n", WEB_PAGE_MAX, &len, fu, ct);
                if (st == 200) got[si] = web_parse_bing((const char *)W.buf, len, part[si], 40);
                if (got[si] < 6) {          /* the full results page has the same pictures */
                    snprintf(url, sizeof(url), "https://www.bing.com/images/search?q=%s&first=%d&form=HDRSC2", enc, j->more * 35 + 1);
                    len = 0;
                    st = fetch(url, "Accept: text/html\r\n", WEB_PAGE_MAX, &len, fu, ct);
                    if (st == 200) got[si] = web_parse_bing((const char *)W.buf, len, part[si], 40);
                }
            } else if (si == SRC_WALL) {
                if (j->q[0]) snprintf(url, sizeof(url), "https://wallhaven.cc/api/v1/search?q=%s&ratios=16x9&atleast=1920x1080&sorting=relevance&purity=100&categories=111&page=%d", enc, j->more + 1);
                else snprintf(url, sizeof(url), "https://wallhaven.cc/api/v1/search?ratios=16x9&atleast=1920x1080&sorting=toplist&purity=100&categories=111&page=%d", j->more + 1);
                st = fetch(url, "Accept: application/json\r\n", WEB_PAGE_MAX, &len, fu, ct);
                if (st == 200) got[si] = web_parse_wallhaven((const char *)W.buf, len, part[si], 40);
            } else if (si == SRC_COMMONS) {
                snprintf(url, sizeof(url), "https://commons.wikimedia.org/w/api.php?action=query&generator=search&gsrsearch=%s&gsrnamespace=6&gsrlimit=30&gsroffset=%d&prop=imageinfo&iiprop=url%%7Csize%%7Cmime&iiurlwidth=384&format=json",
                         enc, j->more * 30);
                st = fetch(url, "Accept: application/json\r\n", WEB_PAGE_MAX, &len, fu, ct);
                if (st == 200) got[si] = web_parse_commons((const char *)W.buf, len, part[si], 40);
            } else {
                snprintf(url, sizeof(url), "https://api.openverse.org/v1/images/?q=%s&page_size=20&page=%d", enc, j->more + 1);
                st = fetch(url, "Accept: application/json\r\n", WEB_PAGE_MAX, &len, fu, ct);
                if (st == 200) got[si] = web_parse_openverse((const char *)W.buf, len, part[si], 40);
            }
            if (st == 200) any_ok = 1;
            last_st = st;
            log_printf("web: pictures \"%s\" page %d on %s: HTTP %d, %u bytes, %d pictures", j->q, j->more, src_name[si], st, (unsigned)len, got[si]);
            if (st < 0 && st != WEB_E_TLS && st != WEB_E_BIG && si == 0 && st == WEB_E_DNS) break;   /* offline */
        }
        /* one from each in turn, so every kind shows near the top */
        for (k = 0; img && n < WEB_MAX_IMAGES; k++) {
            int added = 0;
            for (si = 0; si < NSRC && n < WEB_MAX_IMAGES; si++)
                if (part[si] && k < got[si]) { img[n++] = part[si][k]; added = 1; }
            if (!added) break;
        }
        for (si = 0; si < NSRC; si++) free(part[si]);
        st = any_ok ? 200 : last_st;
        if (!n) sf_strlcpy(msg, err_text(st) ? err_text(st) : st == 200 ? (j->more ? "" : "No pictures found") : "The picture searches didn't answer (try again)", sizeof(msg));
    }
    lk();
    if (j->gen == W.gen) {
        free(W.p_res); free(W.p_img);
        W.p_res = res; W.p_nres = res ? n : 0;
        W.p_img = img; W.p_nimg = img ? n : 0;
        res = NULL; img = NULL;
        sf_strlcpy(W.p_msg, msg, sizeof(W.p_msg));
        W.done_gen = j->gen; W.done_type = J_SEARCH;
    }
    ulk();
    free(res); free(img);
}

static void run_page(const Job *j)
{
    char fu[WEB_URL_MAX], ct[96], msg[160] = "";
    uint32_t len = 0;
    int st = fetch(j->url, "Accept: text/html,application/xhtml+xml,*/*;q=0.8\r\n", WEB_PAGE_MAX, &len, fu, ct);
    WebDoc *d = NULL;
    if (!fu[0]) sf_strlcpy(fu, j->url, sizeof(fu));
    log_printf("web: page %s: HTTP %d, %u bytes, %s", fu, st, (unsigned)len, ct[0] ? ct : "no type");
    if (st == 200 && sf_strnicmp(ct, "image/", 6) == 0) {
        sf_strlcpy(msg, "@image", sizeof(msg));       /* a picture: the viewer opens it */
    } else if (st == 200) {
        d = web_parse_html((const char *)W.buf, len, fu);
        if (!d) sf_strlcpy(msg, "Not enough memory for this page", sizeof(msg));
        else if (d->nblocks == 0) sf_strlcpy(msg, "This page has nothing to show here (it may need JavaScript)", sizeof(msg));
        if (d) log_printf("web: page \"%s\": %d blocks, %d links, %d pictures", d->title, d->nblocks, d->nlinks, d->npics);
    } else {
        sf_strlcpy(msg, err_text(st) ? err_text(st) : "The page couldn't be opened", sizeof(msg));
        if (st > 0 && !err_text(st)) snprintf(msg, sizeof(msg), "The page couldn't be opened (HTTP %d)", st);
    }
    lk();
    if (j->gen == W.gen) {
        web_doc_free(W.p_doc);
        W.p_doc = d; d = NULL;
        sf_strlcpy(W.p_url, fu, sizeof(W.p_url));
        sf_strlcpy(W.p_msg, msg, sizeof(W.p_msg));
        W.done_gen = j->gen; W.done_type = J_PAGE;
    }
    ulk();
    web_doc_free(d);
}

static void ext_of(const uint8_t *b, uint32_t len, char *ext)
{
    if (len >= 8 && memcmp(b, "\x89PNG", 4) == 0) strcpy(ext, "png"); else strcpy(ext, "jpg");
}

static int is_pic(const uint8_t *b, uint32_t len)
{
    return (len >= 4 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) || (len >= 8 && memcmp(b, "\x89PNG\r\n\x1a\n", 8) == 0);
}

static void run_img(const Job *j)
{
    char path[300], ext[8], hdr[WEB_URL_MAX + 32];
    uint32_t len = 0;
    uint8_t *rgba = NULL;
    int st, w = 0, h = 0, ok = 0;
    hdr[0] = '\0';
    if (j->referer[0]) snprintf(hdr, sizeof(hdr), "Referer: %s\r\n", j->referer);
    st = fetch(j->url, hdr, WEB_THUMB_MAX, &len, NULL, NULL);
    if (st == 200 && is_pic(W.buf, len)) {
        ext_of(W.buf, len, ext);
        snprintf(path, sizeof(path), "%s/t%d.%s", W.host.dir, j->slot, ext);
        if (W.host.write_file(path, W.buf, len) == 0 &&
            W.host.decode(path, R_WEB_SLOT_W, R_WEB_SLOT_H, &w, &h, &rgba) == 0 && rgba && w > 0 && h > 0 &&
            w <= R_WEB_SLOT_W && h <= R_WEB_SLOT_H) ok = 1;
    }
    lk();
    if (W.slot[j->slot].key == j->key && W.slot[j->slot].state == S_QUEUED) {
        if (ok) { W.slot[j->slot].rgba = rgba; W.slot[j->slot].w = w; W.slot[j->slot].h = h; rgba = NULL; __sync_synchronize(); W.slot[j->slot].state = S_DECODED; }
        else W.slot[j->slot].state = S_FAILED;
    }
    ulk();
    free(rgba);
}

static void run_view(const Job *j)
{
    char path[300], ext[8], hdr[WEB_URL_MAX + 32], msg[160] = "";
    uint32_t len = 0;
    uint8_t *rgba = NULL;
    int st, w = 0, h = 0, sw = 0, sh = 0;
    hdr[0] = '\0';
    if (j->referer[0]) snprintf(hdr, sizeof(hdr), "Referer: %s\r\n", j->referer);
    st = fetch(j->url, hdr, WEB_IMAGE_MAX, &len, NULL, NULL);
    log_printf("web: picture %s: HTTP %d, %u bytes", j->url, st, (unsigned)len);
    if (st == 200 && is_pic(W.buf, len)) {
        cover_image_dims(W.buf, len, &sw, &sh);
        ext_of(W.buf, len, ext);
        snprintf(path, sizeof(path), "%s/view.%s", W.host.dir, ext);
        if (W.host.write_file(path, W.buf, len) != 0) sf_strlcpy(msg, "Couldn't save the picture (HDD full?)", sizeof(msg));
        else if (W.host.decode(path, R_WEB_VIEW_W, R_WEB_VIEW_H, &w, &h, &rgba) != 0 || !rgba || w > R_WEB_VIEW_W || h > R_WEB_VIEW_H) {
            free(rgba); rgba = NULL;
            sf_strlcpy(msg, "This picture can't be shown (too big or not a JPEG/PNG)", sizeof(msg));
        }
        lk();
        if (j->gen == W.gen) sf_strlcpy(W.vfile, path, sizeof(W.vfile));
        ulk();
    } else {
        sf_strlcpy(msg, err_text(st) ? err_text(st) : st == 200 ? "That isn't a JPEG or PNG picture" : "The picture couldn't be downloaded", sizeof(msg));
    }
    lk();
    if (j->gen == W.gen) {
        free(W.v_rgba);
        W.v_rgba = rgba; W.v_w = w; W.v_h = h; W.v_sw = sw; W.v_sh = sh; rgba = NULL;
        sf_strlcpy(W.p_msg, msg, sizeof(W.p_msg));
        W.done_gen = j->gen; W.done_type = J_VIEW;
    }
    ulk();
    free(rgba);
}

static void run_save(const Job *j)
{
    char name[128], dst[400], ext[8], msg[160] = "";
    int n = W.host.read_file(j->url, W.buf, WEB_IMAGE_MAX), w = 0, h = 0;
    name[0] = '\0';
    if (n <= 0 || !is_pic(W.buf, (uint32_t)n)) sf_strlcpy(msg, "The picture is gone. Open it again", sizeof(msg));
    else if (!cover_image_dims(W.buf, (uint32_t)n, &w, &h) || !web_bg_ok(w, h))
        snprintf(msg, sizeof(msg), "%dx%d isn't 16:9, so it can't be a background", w, h);
    else {
        ext_of(W.buf, (uint32_t)n, ext);
        snprintf(name, sizeof(name), "web_%08x.%s", (unsigned)url_key(j->q), ext);
        snprintf(dst, sizeof(dst), "%s/%s", W.host.bg_dir, name);
        if (W.host.write_file(dst, W.buf, (uint32_t)n) != 0) { sf_strlcpy(msg, "Couldn't save the background (HDD full?)", sizeof(msg)); name[0] = '\0'; }
        else log_printf("web: saved background %s (%dx%d) from %s", dst, w, h, j->q);
    }
    lk();
    sf_strlcpy(W.save_name, name, sizeof(W.save_name));
    sf_strlcpy(W.p_msg, msg, sizeof(W.p_msg));
    W.done_gen = j->gen; W.done_type = J_SAVE;
    ulk();
}

/* one job; 0 = there was none */
static int worker_step(void)
{
    Job j;
    int have = 0;
    lk();
    if (W.big_set) { j = W.big; W.big_set = 0; have = 1; }
    else if (W.qn > 0) {
        /* the newest request first: what is on screen now */
        j = W.q[--W.qn];
        have = 1;
    }
    ulk();
    if (!have) return 0;
    if (!W.buf) W.buf = (uint8_t *)malloc(WEB_IMAGE_MAX + 1);
    if (!W.buf) { log_printf("web: no memory for the download buffer"); return 1; }
    switch (j.type) {
    case J_SEARCH: run_search(&j); break;
    case J_PAGE: run_page(&j); break;
    case J_IMG: run_img(&j); break;
    case J_VIEW: run_view(&j); break;
    case J_SAVE: run_save(&j); break;
    default: break;
    }
    return 1;
}

static void worker_main(void *arg)
{
    (void)arg;
    while (!W.quit) {
        if (!worker_step() && W.host.sleep_ms) W.host.sleep_ms(15);
    }
}

/* ------------------------------------------------------------------ */
/* 1.4.1: Saved Sites (main thread). A text file, one site a line:      */
/* "<address>\t<name>". The first time (no file yet) it starts with the */
/* PS3 web browser's home page, read from the system's settings.        */

static void sites_save(void)
{
    char *buf;
    size_t o = 0, cap = 256 + (size_t)WEB_SITES_MAX * (WEB_URL_MAX + 100);
    int i;
    if (!W.host.sites_path || !W.host.write_file) return;
    buf = (char *)malloc(cap);
    if (!buf) return;
    o += (size_t)snprintf(buf + o, cap - o, "# Cover Flow Pro: Saved Sites (address, tab, name)\n");
    for (i = 0; i < W.nsites && o < cap; i++)
        o += (size_t)snprintf(buf + o, cap - o, "%s\t%s\n", W.site[i].url, W.site[i].title);
    if (o > cap) o = cap;
    if (W.host.write_file(W.host.sites_path, buf, (uint32_t)o) != 0) log_printf("web: couldn't save %s", W.host.sites_path);
    free(buf);
}

static int site_find(const char *url)
{
    int i;
    for (i = 0; i < W.nsites; i++) if (strcmp(W.site[i].url, url) == 0) return i;
    return -1;
}

/* 0 = added, 1 = it was there already, -1 = the list is full */
static int site_add(const char *url, const char *title)
{
    char host[96];
    if (!url[0]) return -1;
    if (site_find(url) >= 0) return 1;
    if (W.nsites >= WEB_SITES_MAX) return -1;
    web_url_host(url, host, sizeof(host));
    sf_strlcpy(W.site[W.nsites].url, url, sizeof(W.site[0].url));
    sf_strlcpy(W.site[W.nsites].title, title && title[0] ? title : host, sizeof(W.site[0].title));
    W.nsites++;
    return 0;
}

static void sites_seed(void)
{
    uint8_t *reg = (uint8_t *)malloc(XREG_SIZE);
    char home[WEB_URL_MAX];
    int n;
    if (!reg) return;
    n = W.host.read_file ? W.host.read_file(XREG_PATH, reg, XREG_SIZE) : -1;
    if (n > 0 && xreg_get_str(reg, (size_t)n, "/browser/homeUri", home, sizeof(home)) == 0 &&
        (strncmp(home, "http://", 7) == 0 || strncmp(home, "https://", 8) == 0)) {
        site_add(home, NULL);
        log_printf("web: Saved Sites starts with the PS3 browser's home page, %s", home);
    } else {
        log_printf("web: no home page in the PS3 browser's settings to pin");
    }
    free(reg);
}

static void sites_load(void)
{
    char *buf;
    int n;
    W.nsites = 0;
    W.del_idx = -1;
    if (!W.host.sites_path || !W.host.read_file) return;
    buf = (char *)malloc(16384);
    if (!buf) return;
    n = W.host.read_file(W.host.sites_path, (uint8_t *)buf, 16383);
    if (n < 0) {                                  /* the first time: the PS3 browser's home page */
        sites_seed();
        sites_save();
    } else {
        char *line = buf, *nl, *tab;
        buf[n] = '\0';
        for (; line && *line; line = nl) {
            nl = strchr(line, '\n');
            if (nl) *nl++ = '\0';
            if (line[0] == '#' || !line[0]) continue;
            if (line[strlen(line) - 1] == '\r') line[strlen(line) - 1] = '\0';
            tab = strchr(line, '\t');
            if (tab) *tab++ = '\0';
            if (strncmp(line, "http://", 7) == 0 || strncmp(line, "https://", 8) == 0) site_add(line, tab);
        }
        log_printf("web: %d saved site%s", W.nsites, W.nsites == 1 ? "" : "s");
    }
    free(buf);
}

/* a saved site still named after its host takes the page's own name */
static void sites_title_from_page(const char *req_url, const char *url, const char *title)
{
    int i = site_find(req_url), j;
    char host[96], t[96];
    if (i < 0) i = site_find(url);
    if (i < 0 || !title || !title[0]) return;
    web_url_host(W.site[i].url, host, sizeof(host));
    if (strcmp(W.site[i].title, host) != 0) return;
    sf_strlcpy(t, title, sizeof(t));
    for (j = 0; t[j]; j++) if (t[j] == '\t' || t[j] == '\n' || t[j] == '\r') t[j] = ' ';
    sf_strlcpy(W.site[i].title, t, sizeof(W.site[0].title));
    log_printf("web: saved site %s is \"%s\"", W.site[i].url, t);
    sites_save();
}

int web_sites(void) { return W.nsites; }
const char *web_site_url(int i) { return i >= 0 && i < W.nsites ? W.site[i].url : ""; }
const char *web_site_title(int i) { return i >= 0 && i < W.nsites ? W.site[i].title : ""; }
void web_home_focus(int row, int site)
{
    W.tile = row;
    W.site_sel = sf_clampi(site, 0, W.nsites > 0 ? W.nsites - 1 : 0);
}

void web_init(const WebHost *host)
{
    int i;
    memset(&W, 0, sizeof(W));
    if (host) W.host = *host;
    W.vidx = -1;
    W.view_t = 1.0f;
    for (i = 0; i < R_WEB_SLOTS; i++) W.slot[i].state = S_FREE;
    spring_init(&W.rscroll, 0.0f, 18.0f);
    spring_init(&W.iscroll, 0.0f, 18.0f);
    spring_init(&W.pscroll, 0.0f, 16.0f);
    W.res = (WebResult *)calloc(WEB_MAX_RESULTS, sizeof(WebResult));
    W.img = (WebImage *)calloc(WEB_MAX_IMAGES, sizeof(WebImage));
    W.ready = W.host.get && W.host.decode && W.host.write_file && W.res && W.img;
    sites_load();                                 /* 1.4.1 */
    if (W.ready && W.host.start_thread && W.host.start_thread(worker_main, NULL) == 0) W.threaded = 1;
    log_printf("web: %s", !W.ready ? "not available here" : W.threaded ? "ready (its own thread)" : "ready (no thread)");
}

void web_shutdown(void)
{
    W.quit = 1;
}

/* ------------------------------------------------------------------ */
/* navigation (main thread)                                            */

static void push_hist(void)
{
    Hist *h;
    if (W.nhist >= HIST_MAX) { memmove(&W.hist[0], &W.hist[1], sizeof(Hist) * (HIST_MAX - 1)); W.nhist--; }
    h = &W.hist[W.nhist++];
    memset(h, 0, sizeof(*h));
    h->view = W.view;
    h->mode = W.mode;
    sf_strlcpy(h->q, W.query, sizeof(h->q));
    sf_strlcpy(h->url, W.page_url, sizeof(h->url));
    h->scroll = W.view == WV_PAGE ? W.pscroll.target : W.view == WV_RESULTS ? W.rscroll.target : W.iscroll.target;
    h->focus = W.view == WV_PAGE ? W.pfocus : W.view == WV_RESULTS ? W.rfocus : W.ifocus;
}

static void go_view(int v)
{
    if (v != W.view) { W.view = v; W.view_t = 0.0f; }
}

static void free_page(void)
{
    web_doc_free(W.doc);
    W.doc = NULL;
    W.nlines = 0; W.nfoc = 0; W.pfocus = 0; W.layout_w = 0.0f;
}

static void start_search(int mode, const char *q, int keep_hist)
{
    if (!W.ready) { set_status("The web isn't available in this build", 1); return; }
    if (!keep_hist) push_hist();
    W.gen++;
    W.mode = mode;
    sf_strlcpy(W.query, q ? q : "", sizeof(W.query));
    W.busy = 1;
    set_status(mode == MODE_WEB ? "Searching\xE2\x80\xA6" : "Looking for pictures\xE2\x80\xA6", 0);
    if (mode == MODE_WEB) {
        W.nres = 0; W.rfocus = 0; spring_snap(&W.rscroll, 0.0f);
        go_view(WV_RESULTS);
    } else {
        W.nimg = 0; W.ifocus = 0; W.img_next = 0; W.img_done = 0; spring_snap(&W.iscroll, 0.0f);
        go_view(WV_IMAGES);
    }
    queue_big(J_SEARCH, NULL, W.query, mode, 0);
}

static void open_page(const char *url_in, int keep_hist)
{
    char url[WEB_URL_MAX];
    if (!W.ready) return;
    /* 1.4.1: a copy first: a link's address lives in the page that free_page
     * frees (it was read after the free) */
    sf_strlcpy(url, url_in, sizeof(url));
    if (!keep_hist) push_hist();
    W.gen++;
    free_page();
    sf_strlcpy(W.page_url, url, sizeof(W.page_url));
    spring_snap(&W.pscroll, 0.0f);
    W.busy = 1;
    {
        char host[96], msg[160];
        web_url_host(url, host, sizeof(host));
        snprintf(msg, sizeof(msg), "Opening %s\xE2\x80\xA6", host);
        set_status(msg, 0);
    }
    go_view(WV_PAGE);
    queue_big(J_PAGE, url, NULL, 0, 0);
}

static void open_viewer(const char *url, const char *title, const char *site, const char *ref, int idx, int keep_hist)
{
    if (!W.ready) return;
    if (!keep_hist) push_hist();
    W.gen++;
    sf_strlcpy(W.vurl, url, sizeof(W.vurl));
    sf_strlcpy(W.vtitle, title ? title : "", sizeof(W.vtitle));
    sf_strlcpy(W.vsite, site ? site : "", sizeof(W.vsite));
    sf_strlcpy(W.vref, ref ? ref : "", sizeof(W.vref));
    W.vidx = idx;
    W.vstate = 0; W.vw = W.vh = 0;
    W.vsw = idx >= 0 ? W.img[idx].w : 0;
    W.vsh = idx >= 0 ? W.img[idx].h : 0;
    W.vfile[0] = '\0';
    W.busy = 1;
    set_status("Downloading the full picture\xE2\x80\xA6", 0);
    go_view(WV_VIEW);
    {
        Job j;
        memset(&j, 0, sizeof(j));
        j.type = J_VIEW; j.gen = W.gen;
        sf_strlcpy(j.url, url, sizeof(j.url));
        sf_strlcpy(j.referer, ref ? ref : "", sizeof(j.referer));
        lk(); W.big = j; W.big_set = 1; ulk();
    }
}

static void go_back(void)
{
    Hist h;
    if (W.nhist <= 0) { go_view(WV_HOME); return; }
    h = W.hist[--W.nhist];
    sound_play(SND_CLOSE);
    W.gen++;
    W.busy = 0;
    set_status("", 0);
    if (h.view == WV_HOME) { go_view(WV_HOME); return; }
    if (h.view == WV_RESULTS || h.view == WV_IMAGES) {
        /* the results are still there unless another search came since */
        int same = (h.view == WV_RESULTS ? W.nres > 0 : W.nimg > 0) && strcmp(h.q, W.query) == 0 && h.mode == W.mode;
        if (same) {
            go_view(h.view);
            if (h.view == WV_RESULTS) { W.rfocus = h.focus; spring_set(&W.rscroll, h.scroll); }
            else { W.ifocus = h.focus; spring_set(&W.iscroll, h.scroll); }
        } else {
            start_search(h.mode, h.q, 1);
        }
        return;
    }
    if (h.view == WV_PAGE) {
        if (W.doc && strcmp(h.url, W.page_url) == 0) { go_view(WV_PAGE); W.pfocus = h.focus; spring_set(&W.pscroll, h.scroll); }
        else { open_page(h.url, 1); }
        return;
    }
    go_view(WV_HOME);
}

int web_at_home(void) { return W.view == WV_HOME && !W.osk_on; }

/* ------------------------------------------------------------------ */
/* page layout (main thread, once the page and the column width are known) */

#define EM_BODY   0.030f
#define EM_H1     0.050f
#define EM_H2     0.041f
#define EM_H3     0.035f
#define EM_PRE    0.026f

static float block_em(int kind)
{
    switch (kind) {
    case WB_H1: return EM_H1 * SH();
    case WB_H2: return EM_H2 * SH();
    case WB_H3: return EM_H3 * SH();
    case WB_PRE: return EM_PRE * SH();
    default: return EM_BODY * SH();
    }
}

static float block_indent(int kind)
{
    if (kind == WB_ITEM) return d_xu(0.040f * SH());
    if (kind == WB_QUOTE || kind == WB_PRE) return d_xu(0.035f * SH());
    return 0.0f;
}

static int add_line(float y, float h, int block, uint32_t s, uint32_t e)
{
    if (W.nlines >= W.cap_lines) {
        int cap = W.cap_lines ? W.cap_lines * 2 : 1024;
        Line *l;
        if (cap > 60000) return -1;
        l = (Line *)realloc(W.line, sizeof(Line) * (size_t)cap);
        if (!l) return -1;
        W.line = l; W.cap_lines = cap;
    }
    W.line[W.nlines].y = y; W.line[W.nlines].h = h; W.line[W.nlines].block = block;
    W.line[W.nlines].s = s; W.line[W.nlines].e = e;
    W.nlines++;
    return 0;
}

static void pic_box(const WebDoc *d, int pi, float colw, float *bw, float *bh)
{
    const WebPic *p = &d->pic[pi];
    float maxw = colw, maxh = 0.42f * SH(), w, h;
    if (p->w > 0 && p->h > 0) {
        /* attributes are in CSS pixels: about half a 1080p screen is 960 */
        w = d_xu((float)p->w / 1080.0f * SH() * 1.15f);
        h = (float)p->h / 1080.0f * SH() * 1.15f;
        if (w > maxw) { h *= maxw / w; w = maxw; }
        if (h > maxh) { w *= maxh / h; h = maxh; }
        if (h < 0.06f * SH()) { w *= 0.06f * SH() / h; h = 0.06f * SH(); }
        if (w > maxw) w = maxw;
    } else {
        h = 0.30f * SH();
        w = sf_minf(maxw, d_xu(h * 16.0f / 9.0f));
    }
    *bw = w; *bh = h;
}

static void layout_page(float colw)
{
    const WebDoc *d = W.doc;
    float y = 0.0f;
    int bi, li = 0;
    W.nlines = 0; W.nfoc = 0; W.pfocus = 0;
    W.layout_w = colw;
    if (!d) return;
    for (bi = 0; bi < d->nblocks; bi++) {
        const WebBlock *b = &d->block[bi];
        float em = block_em(b->kind), lh = em * 1.45f, ind = block_indent(b->kind), w = colw - ind;
        float gap_before = (b->kind == WB_H1 || b->kind == WB_H2 || b->kind == WB_H3) ? em * 0.9f : em * 0.35f;
        if (b->kind == WB_PIC) {
            float bw, bh;
            pic_box(d, b->pic, colw, &bw, &bh);
            y += em * 0.4f;
            add_line(y, bh, bi, 0, 0);
            y += bh + em * 0.6f;
            continue;
        }
        if (b->kind == WB_RULE) { y += em * 0.5f; add_line(y, em * 0.5f, bi, 0, 0); y += em; continue; }
        if (W.nlines > 0) y += gap_before;
        {
            const char *t = d->text + b->off;
            uint32_t pos = 0, n = b->len, line_s = 0;
            float x = 0.0f;
            while (pos < n) {
                uint32_t we = pos, ws;
                float ww, sp = 0.0f;
                /* the next word and the space before it */
                ws = pos;
                while (ws < n && t[ws] == ' ') ws++;
                we = ws;
                while (we < n && t[we] != ' ') we++;
                if (ws > pos && x > 0.0f) sp = d_text_width_n(&g_font_main, em, " ", 1);
                ww = d_text_width_n(&g_font_main, em, t + ws, we - ws);
                if (x > 0.0f && x + sp + ww > w) {
                    add_line(y, lh, bi, b->off + line_s, b->off + pos);
                    y += lh;
                    x = 0.0f;
                    line_s = ws;
                    sp = 0.0f;
                }
                if (ww > w) {
                    /* a word longer than the column (an address): cut it */
                    uint32_t c = ws;
                    float cw = x;
                    while (c < we) {
                        const char *pp = t + c;
                        uint32_t cp_len;
                        float gw;
                        sf_utf8_next(&pp);
                        cp_len = (uint32_t)(pp - (t + c));
                        gw = d_text_width_n(&g_font_main, em, t + c, cp_len);
                        if (cw + gw > w && c > line_s) {
                            add_line(y, lh, bi, b->off + line_s, b->off + c);
                            y += lh;
                            line_s = c;
                            cw = 0.0f;
                        }
                        cw += gw;
                        c += cp_len;
                    }
                    x = cw;
                } else {
                    x += sp + ww;
                }
                pos = we;
            }
            if (n > line_s) { add_line(y, lh, bi, b->off + line_s, b->off + n); y += lh; }
        }
    }
    W.doc_h = y;
    /* what ✖ can land on: each link (on its first line) and each picture, in order */
    {
        int l, cap = d->nlinks + d->npics + 1;
        W.foc = (Foc *)realloc(W.foc, sizeof(Foc) * (size_t)cap);
        if (!W.foc) { W.nfoc = 0; return; }
        for (l = 0; l < W.nlines; l++) {
            const Line *ln = &W.line[l];
            const WebBlock *b = &d->block[ln->block];
            if (b->kind == WB_PIC) { if (W.nfoc < cap) { W.foc[W.nfoc].kind = FOC_PIC; W.foc[W.nfoc].idx = b->pic; W.foc[W.nfoc].line = l; W.nfoc++; } continue; }
            if (b->kind == WB_RULE) continue;
            while (li < d->nlinks && d->link[li].start < ln->s) li++;
            while (li < d->nlinks && d->link[li].start < ln->e) {
                if (d->link[li].end > d->link[li].start && W.nfoc < cap) {
                    W.foc[W.nfoc].kind = FOC_LINK; W.foc[W.nfoc].idx = li; W.foc[W.nfoc].line = l; W.nfoc++;
                }
                li++;
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* every frame                                                         */

static void open_keyboard(int mode)
{
    char init[QUERY_MAX + 8] = "";
    if (!W.host.osk_open) { set_status("The keyboard isn't available here", 1); return; }
    if (mode == MODE_ADDR && W.view == WV_PAGE) sf_strlcpy(init, W.page_url, sizeof(init));
    else if (mode != MODE_ADDR && W.mode == mode) sf_strlcpy(init, W.query, sizeof(init));
    if (W.host.osk_open(k_osk_title[mode], init) == 0) { W.osk_on = 1; W.osk_mode = mode; sound_play(SND_OPEN); }
    else set_status("The keyboard couldn't open", 1);
}

static void keyboard_done(const char *text)
{
    int mode = W.osk_mode;
    char url[WEB_URL_MAX], t[QUERY_MAX + 8];
    W.osk_on = 0;
    sf_strlcpy(t, text, sizeof(t));
    {   /* trim */
        char *p = t, *e;
        while (*p == ' ') p++;
        memmove(t, p, strlen(p) + 1);
        e = t + strlen(t);
        while (e > t && e[-1] == ' ') *--e = '\0';
    }
    if (!t[0] && mode != MODE_WALL && mode != MODE_IMAGES) return;
    log_printf("web: typed \"%s\" (%s)", t, k_tile_name[mode]);
    if (mode == MODE_ADDR || mode == MODE_WEB) {
        web_typed_url(t, url, sizeof(url));
        if (url[0]) { open_page(url, 0); return; }
        if (mode == MODE_ADDR) mode = MODE_WEB;     /* words typed as an address: search them */
    }
    start_search(mode, t, 0);
}

static void take_results(void)
{
    int type, gen;
    lk();
    type = W.done_type; gen = W.done_gen;
    W.done_type = J_NONE;
    if (type == J_NONE || gen != W.gen) {
        /* a job for something gone: drop what it brought */
        if (type == J_PAGE) { web_doc_free(W.p_doc); W.p_doc = NULL; }
        if (type == J_VIEW) { free(W.v_rgba); W.v_rgba = NULL; }
        ulk();
        return;
    }
    if (type == J_SEARCH) {
        int i, more = W.img_more_busy;
        if (W.mode == MODE_WEB) {
            W.nres = 0;
            for (i = 0; i < W.p_nres && i < WEB_MAX_RESULTS; i++) W.res[W.nres++] = W.p_res[i];
        } else {
            if (!more) W.nimg = 0;
            for (i = 0; i < W.p_nimg && W.nimg < WEB_MAX_IMAGES; i++) {
                int k, dup = 0;
                for (k = 0; k < W.nimg; k++) if (strcmp(W.img[k].full, W.p_img[i].full) == 0) dup = 1;
                if (!dup) W.img[W.nimg++] = W.p_img[i];
            }
            if (W.p_nimg == 0 || W.nimg >= WEB_MAX_IMAGES) W.img_done = 1;
            W.img_more_busy = 0;
        }
        free(W.p_res); W.p_res = NULL;
        free(W.p_img); W.p_img = NULL;
        W.busy = 0;
        if (!more || W.p_msg[0]) set_status(W.p_msg, W.p_msg[0] != 0);
        if (more && !W.p_msg[0]) set_status("", 0);
    } else if (type == J_PAGE) {
        W.busy = 0;
        if (strcmp(W.p_msg, "@image") == 0) {
            char host[96];
            ulk();
            web_url_host(W.p_url, host, sizeof(host));
            if (W.nhist > 0) W.nhist--;                /* the viewer replaces the page */
            open_viewer(W.p_url, "", host, "", -1, 0);
            return;
        }
        free_page();
        W.doc = W.p_doc; W.p_doc = NULL;
        sf_strlcpy(W.title_for, W.page_url, sizeof(W.title_for));     /* 1.4.1: the address asked for */
        sf_strlcpy(W.page_url, W.p_url, sizeof(W.page_url));
        set_status(W.p_msg, W.p_msg[0] != 0);
    } else if (type == J_VIEW) {
        W.busy = 0;
        if (W.v_rgba && r_web_upload(TEX_WEB_VIEW, W.v_w, W.v_h, W.v_rgba) == 0) {
            W.vstate = 1; W.vw = W.v_w; W.vh = W.v_h;
            if (W.v_sw > 0) { W.vsw = W.v_sw; W.vsh = W.v_sh; }
            set_status("", 0);
        } else {
            W.vstate = -1;
            set_status(W.p_msg[0] ? W.p_msg : "The picture couldn't be shown", 1);
        }
        free(W.v_rgba); W.v_rgba = NULL;
    } else if (type == J_SAVE) {
        W.saving = 0;
    }
    ulk();
    if (W.title_for[0]) {                         /* 1.4.1: outside the lock (it may write the file) */
        if (W.doc) sites_title_from_page(W.title_for, W.page_url, W.doc->title);
        W.title_for[0] = '\0';
    }
}

int web_update(double now, float dt, char *arg, size_t cap)
{
    int i, ev = WEB_EV_NONE;
    W.now = now;
    W.dt = dt;
    if (arg && cap) arg[0] = '\0';
    if (!W.ready) return ev;
    if (!W.threaded) worker_step();                 /* no thread (preview): one job a frame */
    /* finished pictures become textures */
    for (i = 0; i < R_WEB_SLOTS; i++) {
        Slot *s = &W.slot[i];
        if (s->state == S_DECODED) {
            __sync_synchronize();
            if (r_web_upload(TEX_WEB0 + i, s->w, s->h, s->rgba) == 0) s->state = S_READY;
            else s->state = S_FAILED;
            free(s->rgba);
            s->rgba = NULL;
        }
    }
    {
        int was_save = 0;
        lk();
        was_save = W.done_type == J_SAVE;             /* even if another picture is shown now */
        ulk();
        if (was_save) {
            char name[128], msg[160];
            lk();
            sf_strlcpy(name, W.save_name, sizeof(name));
            sf_strlcpy(msg, W.p_msg, sizeof(msg));
            W.done_type = J_NONE;
            W.saving = 0;
            ulk();
            if (name[0] && arg) { sf_strlcpy(arg, name, cap); ev = WEB_EV_SET_BG; }
            else if (arg) { sf_strlcpy(arg, msg[0] ? msg : "Couldn't set the background", cap); ev = WEB_EV_TOAST; }
        } else {
            take_results();
        }
    }
    /* the keyboard */
    if (W.osk_on && W.host.osk_poll) {
        char text[QUERY_MAX + 8];
        int r = W.host.osk_poll(text, sizeof(text));
        if (r > 0) keyboard_done(text);
        else if (r < 0) { W.osk_on = 0; sound_play(SND_CLOSE); }
    }
    /* more pictures when the last row comes near */
    if (W.view == WV_IMAGES && !W.busy && !W.img_more_busy && !W.img_done && W.nimg > 0 && W.ifocus >= W.nimg - 8 &&
        W.mode != MODE_ADDR) {
        W.img_more_busy = 1;
        W.img_next++;
        queue_big(J_SEARCH, NULL, W.query, W.mode, W.img_next);
    }
    anim_approach(&W.view_t, 1.0f, 1.0f / 0.25f, dt);
    spring_update(&W.rscroll, dt);
    spring_update(&W.iscroll, dt);
    spring_update(&W.pscroll, dt);
    return ev;
}

/* ------------------------------------------------------------------ */
/* controls                                                            */

#define PAGE_TOP   (0.195f * SH())
#define PAGE_BOT   (0.860f * SH())
#define COLW()     (SW() * 0.62f)

static void page_show_focus(void)
{
    const Line *ln;
    float view_h = PAGE_BOT - PAGE_TOP, top, bot, target = W.pscroll.target;
    if (W.pfocus < 0 || W.pfocus >= W.nfoc) return;
    ln = &W.line[W.foc[W.pfocus].line];
    top = ln->y; bot = ln->y + ln->h;
    if (top < target + view_h * 0.12f) target = top - view_h * 0.12f;
    if (bot > target + view_h * 0.80f) target = bot - view_h * 0.80f;
    target = sf_clampf(target, 0.0f, sf_maxf(0.0f, W.doc_h - view_h * 0.6f));
    spring_set(&W.pscroll, target);
}

static void page_scroll(float by)
{
    float view_h = PAGE_BOT - PAGE_TOP, t = sf_clampf(W.pscroll.target + by, 0.0f, sf_maxf(0.0f, W.doc_h - view_h * 0.6f));
    int i;
    spring_set(&W.pscroll, t);
    /* the focus follows: the first link or picture on screen */
    if (W.pfocus >= 0 && W.pfocus < W.nfoc) {
        const Line *ln = &W.line[W.foc[W.pfocus].line];
        if (ln->y >= t && ln->y + ln->h <= t + view_h) return;
    }
    for (i = 0; i < W.nfoc; i++) {
        const Line *ln = &W.line[W.foc[i].line];
        if (ln->y >= t + view_h * 0.05f) { W.pfocus = i; return; }
    }
}

static void page_input(const Input *in)
{
    float view_h = PAGE_BOT - PAGE_TOP;
    if (!W.doc) return;
    if (in->fired & (SFB_DOWN | SFB_STICK_DOWN)) {
        int nx = W.pfocus + 1;
        if (nx < W.nfoc && W.line[W.foc[nx].line].y < W.pscroll.target + view_h * 1.05f) { W.pfocus = nx; page_show_focus(); sound_play(SND_MOVE); }
        else page_scroll(view_h * 0.45f);
    }
    if (in->fired & (SFB_UP | SFB_STICK_UP)) {
        int pv = W.pfocus - 1;
        if (pv >= 0 && W.line[W.foc[pv].line].y > W.pscroll.target - view_h * 0.45f) { W.pfocus = pv; page_show_focus(); sound_play(SND_MOVE); }
        else page_scroll(-view_h * 0.45f);
    }
    if (in->pressed & SFB_R2) page_scroll(view_h * 0.9f);
    if (in->pressed & SFB_L2) page_scroll(-view_h * 0.9f);
    if ((in->pressed & SFB_CROSS) && W.pfocus >= 0 && W.pfocus < W.nfoc) {
        const Foc *f = &W.foc[W.pfocus];
        sound_play(SND_CONFIRM);
        if (f->kind == FOC_LINK) {
            const char *href = W.doc->str + W.doc->link[f->idx].href;
            if (sf_ends_with_i(href, ".jpg") || sf_ends_with_i(href, ".jpeg") || sf_ends_with_i(href, ".png")) {
                char host[96];
                web_url_host(href, host, sizeof(host));
                open_viewer(href, "", host, W.page_url, -1, 0);
            } else {
                open_page(href, 0);
            }
        } else {
            const WebPic *p = &W.doc->pic[f->idx];
            char host[96];
            web_url_host(W.page_url, host, sizeof(host));
            open_viewer(W.doc->str + p->src, W.doc->str + p->alt, host, W.page_url, -1, 0);
        }
    }
}

static void grid_dims(int *cols) { *cols = 4; }

int web_input(const Input *in, char *arg, size_t cap)
{
    if (arg && cap) arg[0] = '\0';
    if (W.osk_on) return WEB_EV_NONE;                     /* the keyboard has the pad */
    if (in->pressed & SFB_L1) { if (arg) sf_strlcpy(arg, "-1", cap); return WEB_EV_TAB; }
    if (in->pressed & SFB_R1) { if (arg) sf_strlcpy(arg, "1", cap); return WEB_EV_TAB; }
    if (in->pressed & SFB_START) return WEB_EV_SETTINGS;
    switch (W.view) {
    case WV_HOME: {
        /* 1.4.1: a third row, the Saved Sites (left / right between them) */
        int before = W.tile, bsite = W.site_sel, last = W.nsites > 0 ? 2 : 1;
        if (W.tile > last) W.tile = last;
        W.site_sel = sf_clampi(W.site_sel, 0, W.nsites > 0 ? W.nsites - 1 : 0);
        if (in->fired & (SFB_UP | SFB_STICK_UP)) W.tile = W.tile > 0 ? W.tile - 1 : 0;
        if (in->fired & (SFB_DOWN | SFB_STICK_DOWN)) W.tile = W.tile < last ? W.tile + 1 : last;
        if (W.tile == 2) {
            if (in->fired & (SFB_RIGHT | SFB_STICK_RIGHT)) W.site_sel = sf_clampi(W.site_sel + 1, 0, W.nsites - 1);
            if (in->fired & (SFB_LEFT | SFB_STICK_LEFT)) W.site_sel = sf_clampi(W.site_sel - 1, 0, W.nsites - 1);
        }
        if (W.tile != before || W.site_sel != bsite) {
            sound_play(SND_MOVE);
            if (W.del_idx >= 0) { W.del_idx = -1; set_status("", 0); }
        }
        if (W.tile < 2) {
            if (in->pressed & SFB_CROSS) open_keyboard(W.tile == 0 ? MODE_WEB : MODE_IMAGES);
            break;
        }
        if (in->pressed & SFB_CROSS) {
            sound_play(SND_CONFIRM);
            W.del_idx = -1;
            log_printf("web: saved site %s", W.site[W.site_sel].url);
            open_page(W.site[W.site_sel].url, 0);
        } else if (in->pressed & SFB_SQUARE) {
            log_printf("web: %s in the PS3's browser", W.site[W.site_sel].url);
            if (arg) sf_strlcpy(arg, W.site[W.site_sel].url, cap);
            return WEB_EV_BROWSER;
        } else if (in->pressed & SFB_TRIANGLE) {
            char msg[160];
            if (W.del_idx == W.site_sel && W.now - W.del_t < 5.0) {     /* pressed again: gone */
                snprintf(msg, sizeof(msg), "Removed %s", W.site[W.site_sel].title);
                log_printf("web: removed the saved site %s", W.site[W.site_sel].url);
                memmove(&W.site[W.site_sel], &W.site[W.site_sel + 1], sizeof(W.site[0]) * (size_t)(W.nsites - W.site_sel - 1));
                W.nsites--;
                W.del_idx = -1;
                sites_save();
                if (W.site_sel >= W.nsites) W.site_sel = W.nsites > 0 ? W.nsites - 1 : 0;
                if (W.nsites == 0) W.tile = 1;
                sound_play(SND_CLOSE);
                set_status(msg, 0);
            } else {
                W.del_idx = W.site_sel;
                W.del_t = W.now;
                snprintf(msg, sizeof(msg), "Remove %s? Press it again", W.site[W.site_sel].title);
                sound_play(SND_MOVE);
                set_status(msg, 0);
            }
        }
        break;
    }
    case WV_RESULTS: {
        int before = W.rfocus;
        if (in->fired & (SFB_DOWN | SFB_STICK_DOWN)) W.rfocus = sf_clampi(W.rfocus + 1, 0, W.nres > 0 ? W.nres - 1 : 0);
        if (in->fired & (SFB_UP | SFB_STICK_UP)) W.rfocus = sf_clampi(W.rfocus - 1, 0, W.nres > 0 ? W.nres - 1 : 0);
        if (W.rfocus != before) sound_play(SND_MOVE);
        if ((in->pressed & SFB_CROSS) && W.nres > 0) { sound_play(SND_CONFIRM); open_page(W.res[W.rfocus].url, 0); }
        if (in->pressed & SFB_TRIANGLE) open_keyboard(MODE_WEB);
        if (in->pressed & SFB_CIRCLE) go_back();
        break;
    }
    case WV_IMAGES: {
        int cols, before = W.ifocus;
        grid_dims(&cols);
        if (W.nimg > 0) {
            if (in->fired & (SFB_RIGHT | SFB_STICK_RIGHT)) W.ifocus = sf_clampi(W.ifocus + 1, 0, W.nimg - 1);
            if (in->fired & (SFB_LEFT | SFB_STICK_LEFT)) W.ifocus = sf_clampi(W.ifocus - 1, 0, W.nimg - 1);
            if (in->fired & (SFB_DOWN | SFB_STICK_DOWN)) W.ifocus = sf_clampi(W.ifocus + cols, 0, W.nimg - 1);
            if (in->fired & (SFB_UP | SFB_STICK_UP)) W.ifocus = sf_clampi(W.ifocus - cols, 0, W.nimg - 1);
        }
        if (W.ifocus != before) sound_play(SND_MOVE);
        if ((in->pressed & SFB_CROSS) && W.nimg > 0) {
            const WebImage *im = &W.img[W.ifocus];
            sound_play(SND_CONFIRM);
            open_viewer(im->full, im->title, im->site, "", W.ifocus, 0);
        }
        if (in->pressed & SFB_TRIANGLE) open_keyboard(W.mode);
        if (in->pressed & SFB_CIRCLE) go_back();
        break;
    }
    case WV_PAGE:
        page_input(in);
        if (in->pressed & SFB_TRIANGLE) open_keyboard(MODE_ADDR);
        if (in->pressed & SFB_CIRCLE) go_back();
        if ((in->pressed & SFB_SQUARE) && W.page_url[0] && W.doc) {    /* 1.4.1: Save Site */
            char host[96];
            int r;
            web_url_host(W.page_url, host, sizeof(host));
            r = site_add(W.page_url, W.doc->title[0] ? W.doc->title : host);
            if (r == 0) { sites_save(); sound_play(SND_CONFIRM); log_printf("web: saved site %s", W.page_url); }
            if (arg) sf_strlcpy(arg, r == 0 ? "Saved to Saved Sites (on the Search page)" : r > 0 ? "It's in Saved Sites already" :
                                "Saved Sites is full: remove one first", cap);
            return WEB_EV_TOAST;
        }
        break;
    case WV_VIEW:
        if ((in->pressed & SFB_CROSS) && W.vstate == 1 && !W.saving) {
            if (web_bg_ok(W.vsw, W.vsh)) {
                Job j;
                memset(&j, 0, sizeof(j));
                j.type = J_SAVE; j.gen = W.gen;
                sf_strlcpy(j.url, W.vfile, sizeof(j.url));
                sf_strlcpy(j.q, W.vurl, sizeof(j.q));
                lk(); W.big = j; W.big_set = 1; ulk();
                W.saving = 1;
                sound_play(SND_CONFIRM);
            } else {
                if (arg) snprintf(arg, cap, "%dx%d isn't 16:9, so it can't be a background", W.vsw, W.vsh);
                return WEB_EV_TOAST;
            }
        }
        if (W.vidx >= 0 && (in->fired & (SFB_LEFT | SFB_RIGHT))) {
            int nx = W.vidx + ((in->fired & SFB_RIGHT) ? 1 : -1);
            if (nx >= 0 && nx < W.nimg) {
                const WebImage *im = &W.img[nx];
                W.ifocus = nx;
                sound_play(SND_MOVE);
                open_viewer(im->full, im->title, im->site, "", nx, 1);
            }
        }
        if (in->pressed & SFB_CIRCLE) go_back();
        break;
    }
    return WEB_EV_NONE;
}

int web_bar(int *icons, const char **labels, int max)
{
    int n = 0;
#define B(ic, lb) do { if (n < max) { icons[n] = (ic); labels[n] = (lb); n++; } } while (0)
    if (W.osk_on) { B(ICON_CROSS, "Type"); return n; }
    switch (W.view) {
    case WV_HOME:
        if (W.tile == 2 && W.nsites > 0) {        /* 1.4.1: on a saved site */
            B(ICON_CROSS, "Open"); B(ICON_SQUARE, "Open in PS3 Browser");
            B(ICON_TRIANGLE, W.del_idx == W.site_sel ? "Press Again to Remove" : "Remove");
            B(ICON_L1, "Tabs"); B(ICON_CIRCLE, "Exit (Hold)");
        } else {
            B(ICON_CROSS, "Search"); B(ICON_L1, "Tabs"); B(ICON_START, "Flow Settings"); B(ICON_CIRCLE, "Exit (Hold)");
        }
        break;
    case WV_RESULTS:
        B(ICON_CROSS, "Open"); B(ICON_TRIANGLE, "New Search"); B(ICON_CIRCLE, "Back");
        break;
    case WV_IMAGES:
        B(ICON_CROSS, "View"); B(ICON_TRIANGLE, "New Search"); B(ICON_CIRCLE, "Back");
        break;
    case WV_PAGE:
        if (W.nfoc > 0 && W.pfocus < W.nfoc && W.foc[W.pfocus].kind == FOC_PIC) B(ICON_CROSS, "View Picture");
        else B(ICON_CROSS, "Open Link");
        B(ICON_L2, "Page Up/Down"); B(ICON_TRIANGLE, "Address");
        B(ICON_SQUARE, site_find(W.page_url) >= 0 ? "Saved" : "Save Site");   /* 1.4.1 */
        B(ICON_CIRCLE, "Back");
        break;
    case WV_VIEW:
        if (W.vstate == 1 && web_bg_ok(W.vsw, W.vsh)) B(ICON_CROSS, W.saving ? "Saving\xE2\x80\xA6" : "Set as Background");
        if (W.vidx >= 0) B(ICON_DPAD_LR, "Previous / Next");
        B(ICON_CIRCLE, "Back");
        break;
    }
#undef B
    return n;
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */

static uint32_t A(uint32_t c, float a) { return sf_col_alpha(c, a); }

/* a picture fitted into a box, centred */
static void draw_fit(int tex, int tw, int th, float x, float y, float w, float h, float alpha)
{
    float ar = th > 0 ? (float)tw / (float)th : 1.0f, bh = h, bw = d_xu(h * ar);
    if (bw > w) { bh = h * (w / bw); bw = w; }       /* wider than the box: fit the width */
    d_image(tex, x + (w - bw) * 0.5f, y + (h - bh) * 0.5f, bw, bh, A(0xFFFFFFFFu, alpha));
}

static void spinner(float cx, float cy, float r, float alpha, uint32_t accent)
{
    float t = (float)W.now * 4.0f;
    d_arc(cx, cy, r, r * 0.22f, t, t + 4.2f, A(accent, alpha));
}

static void draw_status(float xoff, float y, float alpha, uint32_t accent)
{
    float em = 0.028f * SH();
    if (!W.status[0]) return;
    if (W.busy) {
        float tw = d_text_width(&g_font_main, em, W.status);
        spinner(SW() * 0.5f + xoff - tw * 0.5f - d_xu(em * 1.1f), y, em * 0.45f, alpha, accent);
    }
    d_text(&g_font_main, SW() * 0.5f + xoff, y, em, A(W.status_err ? 0xFFB4A8FFu : TH_TEXT_DIM, alpha), W.status, ALIGN_CENTER);
}

/* the magnifying glass and the picture symbols of the search bars */
static void icon_search(float cx, float cy, float r, uint32_t col)
{
    d_arc(cx - d_xu(r * 0.18f), cy - r * 0.18f, r * 0.55f, r * 0.17f, 0.0f, 6.2832f, col);
    d_line(cx + d_xu(r * 0.22f), cy + r * 0.22f, cx + d_xu(r * 0.70f), cy + r * 0.70f, r * 0.20f, col);
}

static void icon_picture(float cx, float cy, float r, uint32_t col)
{
    float w = d_xu(r * 1.5f), h = r * 1.15f, x = cx - w * 0.5f, y = cy - h * 0.5f;
    d_rrect_stroke(x, y, w, h, r * 0.14f, r * 0.13f, col);
    d_disc(x + w * 0.70f, y + h * 0.32f, r * 0.13f, col);
    {   /* 1.5.1: anti-aliased mountains */
        float ax[3] = { x + w * 0.12f, x + w * 0.40f, x + w * 0.64f }, ay[3] = { y + h * 0.84f, y + h * 0.42f, y + h * 0.84f };
        float bx[3] = { x + w * 0.48f, x + w * 0.68f, x + w * 0.88f }, by[3] = { y + h * 0.84f, y + h * 0.56f, y + h * 0.84f };
        d_poly(ax, ay, 3, col);
        d_poly(bx, by, 3, col);
    }
}

/* 1.4.1: the Saved Sites row: a tile per site (its initial in a disc, its
 * name and host), five at most on screen, the row following the choice */
static void draw_sites(float x, float y, float bw, float alpha, uint32_t accent)
{
    float th = 0.165f * SH(), gap = d_xu(0.022f * SH()), tw = (bw - 4.0f * gap) / 5.0f, total, x0;
    int i, first = 0, n = W.nsites < 5 ? W.nsites : 5, on_row = W.tile == 2;
    d_text(&g_font_main, SW() * 0.5f + (x - (SW() * 0.5f - bw * 0.5f)), y - 0.026f * SH(), 0.024f * SH(), A(TH_TEXT_DIM, alpha),
           "Saved Sites", ALIGN_CENTER);
    if (W.nsites == 0) {
        const char *t0 = "Save a page with", *t1 = "to see it here";
        float em = 0.022f * SH(), bs = em * 1.25f, w0 = d_text_width(&g_font_main, em, t0), w1 = d_text_width(&g_font_main, em, t1);
        float sp = d_xu(em * 0.45f), wb = d_xu(bs), tx = SW() * 0.5f + (x - (SW() * 0.5f - bw * 0.5f)) - (w0 + sp + wb + sp + w1) * 0.5f;
        float cy = y + 0.035f * SH();
        d_text(&g_font_main, tx, cy, em, A(TH_TEXT_FAINT, alpha), t0, ALIGN_LEFT);
        d_badge(ICON_SQUARE, tx + w0 + sp + wb * 0.5f, cy, bs, A(0xFFFFFFFFu, alpha * 0.85f));
        d_text(&g_font_main, tx + w0 + sp + wb + sp, cy, em, A(TH_TEXT_FAINT, alpha), t1, ALIGN_LEFT);
        return;
    }
    if (W.nsites > 5) first = sf_clampi(W.site_sel - 2, 0, W.nsites - 5);
    total = (float)n * tw + (float)(n - 1) * gap;
    x0 = x + (bw - total) * 0.5f;
    for (i = 0; i < n; i++) {
        int k = first + i, sel = on_row && k == W.site_sel;
        float tx = x0 + (float)i * (tw + gap), r = 0.022f * SH(), cx = tx + tw * 0.5f;
        char host[96], ini[8];
        const char *t = W.site[k].title, *h;
        uint32_t disc = sf_col_mix(accent | 0xFFu, 0x1C1F27FFu, 0.15f);
        if (sel) d_rrect_glow(tx, y, tw, th, r, 0.016f * SH(), A(accent, 0.35f * alpha));
        d_glass(tx, y, tw, th, r, sel ? 0xFFFFFF33u : TH_TAB_INACTIVE, alpha, 1.0f);   /* 1.5.0: glass */
        if (sel) d_rrect_stroke(tx, y, tw, th, r, 0.0040f * SH(), A(sf_col_alpha(accent, 0.85f), alpha));
        /* the initial: the name's first letter or digit ("www." skipped) */
        h = t;
        if (sf_strnicmp(h, "www.", 4) == 0) h += 4;
        while (*h && !((*h >= 'a' && *h <= 'z') || (*h >= 'A' && *h <= 'Z') || (*h >= '0' && *h <= '9'))) h++;
        ini[0] = (char)(*h >= 'a' && *h <= 'z' ? *h - 32 : *h ? *h : '?');
        ini[1] = '\0';
        d_disc(cx, y + 0.058f * SH(), 0.034f * SH(), A(disc, alpha));
        d_text(&g_font_big, cx, y + 0.058f * SH(), 0.034f * SH(), A(0xFFFFFFFFu, alpha), ini, ALIGN_CENTER);
        d_text_fit(&g_font_main, cx, y + 0.115f * SH(), 0.021f * SH(), A(TH_TEXT, alpha), t, ALIGN_CENTER, tw * 0.88f);
        web_url_host(W.site[k].url, host, sizeof(host));
        d_text_fit(&g_font_main, cx, y + 0.143f * SH(), 0.017f * SH(), A(TH_TEXT_FAINT, alpha), host, ALIGN_CENTER, tw * 0.88f);
    }
    if (first > 0) d_text(&g_font_main, x0 - gap * 0.9f, y + th * 0.5f, 0.040f * SH(), A(TH_TEXT_DIM, alpha), "\xE2\x80\xB9", ALIGN_CENTER);
    if (first + n < W.nsites)
        d_text(&g_font_main, x0 + total + gap * 0.9f, y + th * 0.5f, 0.040f * SH(), A(TH_TEXT_DIM, alpha), "\xE2\x80\xBA", ALIGN_CENTER);
}

static void draw_home(float xoff, float alpha, uint32_t accent)
{
    float bw = SW() * 0.60f, bh = 0.082f * SH(), x = SW() * 0.5f - bw * 0.5f + xoff, y0 = 0.272f * SH(), gap = 0.030f * SH();
    int i;
    /* 1.4.1: the title from the large font (it was the small one blown up: soft) */
    d_text(&g_font_big, SW() * 0.5f + xoff, 0.180f * SH(), 0.060f * SH(), A(TH_TEXT, alpha), "Search", ALIGN_CENTER);
    for (i = 0; i < 2; i++) {
        float y = y0 + (float)i * (bh + gap), cy = y + bh * 0.5f;
        int sel = W.tile == i;
        /* 1.4.0: filled white (they were see-through), dark writing */
        uint32_t ic = sel ? sf_col_mix(accent | 0xFFu, 0x1C1F27FFu, 0.25f) : 0x5A5F6CFFu;
        if (sel) d_rrect_glow(x, y, bw, bh, bh * 0.5f, 0.016f * SH(), A(accent, 0.35f * alpha));
        d_rrect(x, y, bw, bh, bh * 0.5f, A(sel ? 0xFFFFFFFFu : 0xF2F3F6F0u, alpha));
        d_rrect_rim(x, y, bw, bh, bh * 0.5f, A(0xFFFFFFFFu, alpha), A(0xFFFFFF60u, alpha), A(0x00000014u, alpha), A(0x00000030u, alpha));   /* 1.5.0 */
        if (sel) d_rrect_stroke(x, y, bw, bh, bh * 0.5f, 0.0040f * SH(), A(sf_col_alpha(accent, 0.75f), alpha));
        if (i == 0) icon_search(x + d_xu(bh * 0.55f), cy, bh * 0.30f, A(ic, alpha));
        else icon_picture(x + d_xu(bh * 0.55f), cy, bh * 0.30f, A(ic, alpha));
        d_text_fit(&g_font_main, x + d_xu(bh * 1.05f), cy, 0.030f * SH(), A(sel ? 0x1C1F27FFu : 0x5A5F6CFFu, alpha), k_bar_hint[i],
                   ALIGN_LEFT, bw - d_xu(bh * 1.5f));
    }
    d_text(&g_font_main, SW() * 0.5f + xoff, y0 + 2.0f * (bh + gap) + 0.004f * SH(), 0.021f * SH(), A(TH_TEXT_FAINT, alpha),
           "Pictures in 16:9 can become your background", ALIGN_CENTER);
    draw_sites(x, 0.585f * SH(), bw, alpha, accent);     /* 1.4.1 */
    draw_status(xoff, 0.808f * SH(), alpha, accent);
}

static void draw_results(float xoff, float alpha, uint32_t accent)
{
    float cw = SW() * 0.66f, ch = 0.118f * SH(), gap = 0.016f * SH(), top = 0.21f * SH(), bot = 0.86f * SH();
    float x = SW() * 0.5f - cw * 0.5f + xoff, sc, y;
    int i;
    char hdr[QUERY_MAX + 32];
    snprintf(hdr, sizeof(hdr), "\xE2\x80\x9C%s\xE2\x80\x9D", W.query);
    d_text_fit(&g_font_main, x, 0.170f * SH(), 0.036f * SH(), A(TH_TEXT, alpha), hdr, ALIGN_LEFT, cw * 0.7f);
    d_text(&g_font_main, x + cw, 0.170f * SH(), 0.022f * SH(), A(TH_TEXT_FAINT, alpha), "Web results", ALIGN_RIGHT);
    {   /* keep the focused card on screen */
        float want = (float)W.rfocus * (ch + gap) - (bot - top) * 0.35f;
        want = sf_clampf(want, 0.0f, sf_maxf(0.0f, (float)W.nres * (ch + gap) - (bot - top)));
        spring_set(&W.rscroll, want);
    }
    sc = W.rscroll.x;
    for (i = 0; i < W.nres; i++) {
        const WebResult *r = &W.res[i];
        float a;
        y = top + (float)i * (ch + gap) - sc;
        if (y + ch < top - 0.02f * SH() || y > bot) continue;
        a = alpha * sf_clampf((y + ch - (top - 0.02f * SH())) / (0.05f * SH()), 0.0f, 1.0f) * sf_clampf((bot - y) / (0.05f * SH()), 0.0f, 1.0f);
        d_rrect(x, y, cw, ch, 0.020f * SH(), A(i == W.rfocus ? 0xFFFFFF24u : 0xFFFFFF0Eu, a));
        if (i == W.rfocus) d_rrect_stroke(x, y, cw, ch, 0.020f * SH(), 0.0035f * SH(), A(accent, a));
        d_text_fit(&g_font_main, x + d_xu(0.022f * SH()), y + ch * 0.26f, 0.030f * SH(), A(sf_col_mix(accent, 0xFFFFFFFFu, 0.55f), a), r->title, ALIGN_LEFT, cw - d_xu(0.044f * SH()));
        d_text_fit(&g_font_main, x + d_xu(0.022f * SH()), y + ch * 0.52f, 0.021f * SH(), A(TH_TEXT_FAINT, a), r->host, ALIGN_LEFT, cw - d_xu(0.044f * SH()));
        d_text_fit(&g_font_main, x + d_xu(0.022f * SH()), y + ch * 0.77f, 0.023f * SH(), A(TH_TEXT_DIM, a), r->snippet, ALIGN_LEFT, cw - d_xu(0.044f * SH()));
    }
    if (W.nres == 0) draw_status(xoff, 0.45f * SH(), alpha, accent);
}

static void draw_images(float xoff, float alpha, uint32_t accent)
{
    int cols, i;
    float gw = SW() * 0.84f, gap = d_xu(0.018f * SH()), cw, ch, top = 0.21f * SH(), bot = 0.85f * SH(), x0, sc, rowh;
    char hdr[QUERY_MAX + 48];
    grid_dims(&cols);
    cw = (gw - gap * (float)(cols - 1)) / (float)cols;
    ch = sf_minf(cw / d_xu(1.0f) * 0.62f, 0.20f * SH());
    rowh = ch + 0.050f * SH();
    x0 = SW() * 0.5f - gw * 0.5f + xoff;
    if (!W.query[0]) snprintf(hdr, sizeof(hdr), "Popular wallpapers");
    else snprintf(hdr, sizeof(hdr), "\xE2\x80\x9C%s\xE2\x80\x9D", W.query);
    d_text_fit(&g_font_main, x0, 0.170f * SH(), 0.036f * SH(), A(TH_TEXT, alpha), hdr, ALIGN_LEFT, gw * 0.7f);
    d_text(&g_font_main, x0 + gw, 0.170f * SH(), 0.022f * SH(), A(TH_TEXT_FAINT, alpha), "Bing \xC2\xB7 Wallhaven \xC2\xB7 Wikimedia \xC2\xB7 Openverse", ALIGN_RIGHT);
    {
        float want = (float)(W.ifocus / cols) * rowh - (bot - top) * 0.30f;
        int rows = (W.nimg + cols - 1) / cols;
        want = sf_clampf(want, 0.0f, sf_maxf(0.0f, (float)rows * rowh - (bot - top)));
        spring_set(&W.iscroll, want);
    }
    sc = W.iscroll.x;
    for (i = 0; i < W.nimg; i++) {
        const WebImage *im = &W.img[i];
        float x = x0 + (float)(i % cols) * (cw + gap), y = top + (float)(i / cols) * rowh - sc, a;
        int tex, tw = 0, th = 0, ok = web_bg_ok(im->w, im->h), sel = i == W.ifocus;
        char dims[48];
        if (y + rowh < top - 0.03f * SH() || y > bot) continue;
        /* a whole cell (picture and its size line) fades as it leaves the area */
        a = alpha * sf_clampf(1.0f - (top - y) / (0.08f * SH()), 0.0f, 1.0f) *
            sf_clampf(1.0f - (y + ch + 0.035f * SH() - bot) / (0.08f * SH()), 0.0f, 1.0f);
        if (a <= 0.003f) continue;
        d_rrect(x, y, cw, ch, 0.012f * SH(), A(0xFFFFFF10u, a));
        tex = pic_tex(im->thumb, NULL, &tw, &th);
        if (tex >= 0) draw_fit(tex, tw, th, x, y, cw, ch, a);
        else if (!pic_failed(im->thumb)) spinner(x + cw * 0.5f, y + ch * 0.5f, 0.014f * SH(), a * 0.7f, 0xFFFFFFFFu);
        if (sel) {
            d_rrect_glow(x, y, cw, ch, 0.012f * SH(), 0.016f * SH(), A(accent, 0.45f * a));
            d_rrect_stroke(x, y, cw, ch, 0.012f * SH(), 0.0045f * SH(), A(accent, a));
        }
        if (im->w > 0) snprintf(dims, sizeof(dims), "%d\xC3\x97%d", im->w, im->h); else sf_strlcpy(dims, "size unknown", sizeof(dims));
        d_text(&g_font_main, x + d_xu(0.004f * SH()), y + ch + 0.022f * SH(), 0.020f * SH(), A(sel ? TH_TEXT : TH_TEXT_DIM, a), dims, ALIGN_LEFT);
        if (ok) {
            float bw = d_text_width(&g_font_main, 0.018f * SH(), "16:9") + d_xu(0.016f * SH());
            d_rrect(x + cw - bw, y + ch + 0.010f * SH(), bw, 0.024f * SH(), 0.012f * SH(), A(accent, 0.85f * a));
            d_text(&g_font_main, x + cw - bw * 0.5f, y + ch + 0.022f * SH(), 0.018f * SH(), A(0xFFFFFFFFu, a), "16:9", ALIGN_CENTER);
        }
    }
    if (W.nimg == 0) draw_status(xoff, 0.45f * SH(), alpha, accent);
    else if (W.img_more_busy) spinner(SW() * 0.5f + xoff, bot + 0.015f * SH(), 0.012f * SH(), alpha, accent);
}

static void draw_page(float xoff, float alpha, uint32_t accent)
{
    float colw = COLW(), x0 = SW() * 0.5f - colw * 0.5f + xoff, top = PAGE_TOP, bot = PAGE_BOT, sc;
    int l, li = 0, flink = -1, fpic = -1;
    const WebDoc *d = W.doc;
    char host[96];
    web_url_host(W.page_url, host, sizeof(host));
    /* the reading card */
    d_rrect(x0 - d_xu(0.035f * SH()), top - 0.025f * SH(), colw + d_xu(0.07f * SH()), bot - top + 0.05f * SH(), 0.025f * SH(), A(0x0A0C12C8u, alpha));
    {   /* the address line */
        float em = 0.021f * SH();
        d_text_fit(&g_font_main, x0, top - 0.052f * SH(), 0.026f * SH(), A(TH_TEXT, alpha), d && d->title[0] ? d->title : host,
                   ALIGN_LEFT, colw * 0.70f);
        d_text_fit(&g_font_main, x0 + colw, top - 0.052f * SH(), em, A(TH_TEXT_FAINT, alpha), host, ALIGN_RIGHT, colw * 0.28f);
    }
    if (!d) { draw_status(xoff, (top + bot) * 0.5f, alpha, accent); return; }
    if (W.layout_w != colw) layout_page(colw);
    if (W.nlines == 0) { draw_status(xoff, (top + bot) * 0.5f, alpha, accent); return; }
    if (W.pfocus >= 0 && W.pfocus < W.nfoc) {
        if (W.foc[W.pfocus].kind == FOC_LINK) flink = W.foc[W.pfocus].idx; else fpic = W.foc[W.pfocus].idx;
    }
    sc = W.pscroll.x;
    for (l = 0; l < W.nlines; l++) {
        const Line *ln = &W.line[l];
        const WebBlock *b = &d->block[ln->block];
        float y = top + ln->y - sc, a, em, ind;
        if (y + ln->h < top) continue;
        if (y > bot) break;
        a = alpha * sf_clampf((y + ln->h - top) / (0.03f * SH()), 0.0f, 1.0f) * sf_clampf((bot - y) / (0.03f * SH()), 0.0f, 1.0f);
        if (a <= 0.003f) continue;
        if (b->kind == WB_PIC) {
            const WebPic *p = &d->pic[b->pic];
            float bw, bh, bx;
            int tex, tw = 0, th = 0;
            /* a picture fades as it leaves the card (it can't be cut) */
            a = alpha * sf_clampf(1.0f - (top - y) / (0.10f * SH()), 0.0f, 1.0f) *
                sf_clampf(1.0f - (y + ln->h - bot) / (0.10f * SH()), 0.0f, 1.0f);
            if (a <= 0.003f) continue;
            pic_box(d, b->pic, colw, &bw, &bh);
            bx = x0 + (colw - bw) * 0.5f;
            tex = pic_tex(d->str + p->src, W.page_url, &tw, &th);
            if (tex >= 0) draw_fit(tex, tw, th, bx, y, bw, bh, a);
            else {
                d_rrect(bx, y, bw, bh, 0.010f * SH(), A(0xFFFFFF10u, a));
                if (pic_failed(d->str + p->src)) d_text_fit(&g_font_main, bx + bw * 0.5f, y + bh * 0.5f, 0.020f * SH(), A(TH_TEXT_FAINT, a),
                                                            d->str[p->alt] ? d->str + p->alt : "Picture", ALIGN_CENTER, bw * 0.9f);
                else spinner(bx + bw * 0.5f, y + bh * 0.5f, 0.014f * SH(), a * 0.7f, 0xFFFFFFFFu);
            }
            if (b->pic == fpic) {
                d_rrect_glow(bx, y, bw, bh, 0.010f * SH(), 0.016f * SH(), A(accent, 0.45f * a));
                d_rrect_stroke(bx, y, bw, bh, 0.010f * SH(), 0.0045f * SH(), A(accent, a));
            }
            continue;
        }
        if (b->kind == WB_RULE) { d_rect(x0, y + ln->h * 0.5f, colw, 0.0018f * SH(), A(0xFFFFFF30u, a)); continue; }
        em = block_em(b->kind);
        ind = block_indent(b->kind);
        {
            float x = x0 + ind, cy = y + ln->h * 0.5f;
            uint32_t pos = ln->s;
            uint32_t base = b->kind == WB_QUOTE ? TH_TEXT_DIM : TH_TEXT;
            if (b->kind == WB_ITEM && ln->s == b->off)
                d_text(&g_font_main, x0 + ind * 0.35f, cy, em, A(TH_TEXT_DIM, a), "\xE2\x80\xA2", ALIGN_LEFT);
            if (b->kind == WB_QUOTE) d_rect(x0 + ind * 0.30f, y, d_xu(0.004f * SH()), ln->h, A(accent, 0.6f * a));
            while (li < d->nlinks && d->link[li].end <= ln->s) li++;
            {
                int k = li;
                while (pos < ln->e) {
                    uint32_t seg_end = ln->e;
                    int is_link = 0, lk_i = -1;
                    while (k < d->nlinks && d->link[k].end <= pos) k++;
                    if (k < d->nlinks && d->link[k].start <= pos) { is_link = 1; lk_i = k; seg_end = d->link[k].end < ln->e ? d->link[k].end : ln->e; }
                    else if (k < d->nlinks && d->link[k].start < ln->e) seg_end = d->link[k].start;
                    {
                        float w = d_text_width_n(&g_font_main, em, d->text + pos, seg_end - pos);
                        uint32_t col = base;
                        if (is_link) {
                            col = sf_col_mix(accent | 0xFFu, 0xFFFFFFFFu, 0.45f);
                            if (lk_i == flink) {
                                d_rrect(x - d_xu(0.004f * SH()), cy - em * 0.72f, w + d_xu(0.008f * SH()), em * 1.44f, 0.008f * SH(), A(accent, 0.85f * a));
                                col = 0xFFFFFFFFu;
                            } else {
                                d_rect(x, cy + em * 0.58f, w, 0.0016f * SH(), A(col, 0.55f * a));
                            }
                        }
                        d_text_n(&g_font_main, x, cy, em, A(col, a), d->text + pos, seg_end - pos);
                        x += w;
                    }
                    pos = seg_end;
                }
            }
        }
    }
    {   /* where in the page */
        float view_h = bot - top, frac = W.doc_h > view_h ? view_h / W.doc_h : 1.0f, th = sf_maxf(0.04f * SH(), view_h * frac);
        if (frac < 1.0f) {
            float ty = top + (view_h - th) * sf_clampf(sc / (W.doc_h - view_h * 0.6f), 0.0f, 1.0f), tx = x0 + colw + d_xu(0.022f * SH());
            d_rrect(tx, top, d_xu(0.006f * SH()), view_h, 0.003f * SH(), A(TH_SCROLL_TRACK, alpha));
            d_rrect(tx, ty, d_xu(0.006f * SH()), th, 0.003f * SH(), A(TH_SCROLL_THUMB, alpha));
        }
    }
    if (W.busy || W.status_err) draw_status(xoff, bot + 0.020f * SH(), alpha, accent);
}

static void draw_viewer(float xoff, float alpha, uint32_t accent)
{
    float top = 0.13f * SH(), bot = 0.79f * SH(), w = SW() * 0.90f, x = SW() * 0.5f - w * 0.5f + xoff;
    int ok = web_bg_ok(W.vsw, W.vsh);
    d_rect(0, 0, SW(), SH(), A(0x000000FFu, 0.55f * alpha));
    if (W.vstate == 1) draw_fit(TEX_WEB_VIEW, W.vw, W.vh, x, top, w, bot - top, alpha);
    else {
        /* the thumbnail while the full picture comes */
        int tex = -1, tw = 0, th = 0;
        if (W.vidx >= 0 && W.vidx < W.nimg) tex = pic_tex(W.img[W.vidx].thumb, NULL, &tw, &th);
        if (tex >= 0) draw_fit(tex, tw, th, x, top, w, bot - top, alpha * 0.6f);
        if (W.vstate == 0) spinner(SW() * 0.5f + xoff, (top + bot) * 0.5f, 0.03f * SH(), alpha, accent);
    }
    {
        float y = bot + 0.035f * SH();
        char info[200];
        d_text_fit(&g_font_main, SW() * 0.5f + xoff, y, 0.028f * SH(), A(TH_TEXT, alpha), W.vtitle[0] ? W.vtitle : W.vsite, ALIGN_CENTER, w * 0.9f);
        if (W.vsw > 0) snprintf(info, sizeof(info), "%d\xC3\x97%d \xC2\xB7 %s \xC2\xB7 %s", W.vsw, W.vsh, W.vsite,
                                ok ? "16:9: can be your background" : "not 16:9: can't be a background");
        else snprintf(info, sizeof(info), "%s", W.vsite);
        d_text_fit(&g_font_main, SW() * 0.5f + xoff, y + 0.036f * SH(), 0.022f * SH(), A(ok ? sf_col_mix(accent | 0xFFu, 0xFFFFFFFFu, 0.4f) : TH_TEXT_DIM, alpha),
                   info, ALIGN_CENTER, w * 0.9f);
        if (W.status[0] && W.vstate != 1) d_text_fit(&g_font_main, SW() * 0.5f + xoff, y + 0.070f * SH(), 0.022f * SH(),
                                                      A(W.status_err ? 0xFFB4A8FFu : TH_TEXT_DIM, alpha), W.status, ALIGN_CENTER, w * 0.9f);
    }
}

void web_draw(float xoff, float alpha, uint32_t accent)
{
    float a = alpha * ease_in_out(W.view_t);
    if (alpha <= 0.003f) return;
    switch (W.view) {
    case WV_HOME: draw_home(xoff, a, accent); break;
    case WV_RESULTS: draw_results(xoff, a, accent); break;
    case WV_IMAGES: draw_images(xoff, a, accent); break;
    case WV_PAGE: draw_page(xoff, a, accent); break;
    case WV_VIEW: draw_viewer(xoff, a, accent); break;
    }
    if (W.osk_on) d_rect(0, 0, SW(), SH(), A(0x000000FFu, 0.35f * alpha));
}

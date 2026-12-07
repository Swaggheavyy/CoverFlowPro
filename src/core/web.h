/* web.h - the Web tab (1.3.0): web search, a reader for web pages, picture
 * search and HD wallpapers that can become the background.
 *
 * The PS3's own browser can't open most of today's web (old TLS, no modern
 * JavaScript), so Cover Flow Pro fetches pages itself (HTTPS through mbedTLS)
 * and shows them in reader form: headings, text, links and pictures.
 *   Web Search  DuckDuckGo's HTML results (html.duckduckgo.com)
 *   Images      one search over Bing, Wallhaven (16:9 HD wallpapers, SFW),
 *               Wikimedia Commons and Openverse: one failing doesn't empty it
 * Network and decoding run on the module's own thread; the main thread only
 * turns finished pictures into textures and draws. */
#ifndef SF_WEB_H
#define SF_WEB_H

#include <stddef.h>
#include <stdint.h>
#include "input.h"

#define WEB_URL_MAX      768
#define WEB_MAX_RESULTS  30
#define WEB_MAX_IMAGES   72
#define WEB_PAGE_MAX     (3u * 1024u * 1024u)    /* a page's HTML */
#define WEB_IMAGE_MAX    (16u * 1024u * 1024u)   /* a full-size picture */
#define WEB_THUMB_MAX    (2u * 1024u * 1024u)    /* a thumbnail / a page's picture */

/* A picture can be a background when it is 16:9 (give or take: 4K DCI is
 * cropped to fit) and big enough not to look soft on the TV. */
#define WEB_BG_RATIO_MIN 1.70f
#define WEB_BG_RATIO_MAX 1.90f
#define WEB_BG_MIN_W     1280

enum { WEB_E_NET = -1, WEB_E_TLS = -2, WEB_E_BIG = -3, WEB_E_DNS = -4 };

typedef struct {
    /* GET (on the web thread). Follows redirects. headers: extra request
     * lines ("Accept: ...
Referer: ...
", may be NULL). Returns the HTTP
     * status or WEB_E_*. final_url: the address after redirects; ctype: Content-Type. */
    int (*get)(const char *url, const char *headers, uint8_t *buf, uint32_t cap, uint32_t *len,
               char *final_url, size_t fu_cap, char *ctype, size_t ct_cap);
    /* decode a JPEG/PNG file into RGBA (malloc'd, caller frees) no bigger than
     * max_w x max_h (aspect kept). 0 = done. */
    int (*decode)(const char *path, int max_w, int max_h, int *w, int *h, uint8_t **rgba);
    int (*write_file)(const char *path, const void *data, uint32_t len);   /* 0 = written */
    int (*read_file)(const char *path, uint8_t *buf, uint32_t cap);        /* bytes, -1 */
    int (*start_thread)(void (*fn)(void *), void *arg);                    /* 0 = started */
    void (*sleep_ms)(int ms);
    /* the system keyboard: open it (0 = shown); poll: 0 still open, 1 text
     * entered (in out, UTF-8), -1 cancelled */
    int (*osk_open)(const char *title, const char *initial);
    int (*osk_poll)(char *out, size_t cap);
    const char *dir;          /* temp files (APP_DATA_DIR/web) */
    const char *bg_dir;       /* the backgrounds folder */
    const char *sites_path;   /* 1.4.1: the Saved Sites list (NULL: none kept) */
} WebHost;

/* 1.4.1: Saved Sites, under the search bars of the start page */
#define WEB_SITES_MAX 12

/* what web_input / web_update ask the app to do */
enum {
    WEB_EV_NONE = 0,
    WEB_EV_TAB,              /* L1 / R1: arg = "-1" / "1" */
    WEB_EV_SETTINGS,         /* START: Flow Settings */
    WEB_EV_SET_BG,           /* a picture was saved to the backgrounds folder: arg = its file name */
    WEB_EV_TOAST,            /* show arg as a toast */
    WEB_EV_BROWSER           /* 1.4.1: open arg (an address) in the PS3's own web browser */
};

void web_init(const WebHost *host);     /* once, starts the web thread */
void web_shutdown(void);
/* every frame (main thread): finished jobs, textures, the keyboard */
int  web_update(double now, float dt, char *arg, size_t cap);
/* the Web tab's controls (only while it is shown, no panel open) */
int  web_input(const Input *in, char *arg, size_t cap);
int  web_at_home(void);                 /* the start page: hold ◯ exits as elsewhere */
/* draw the tab, shifted by xoff, at alpha; accent = the UI colour (0xRRGGBBAA) */
void web_draw(float xoff, float alpha, uint32_t accent);
/* the controls bar for what is shown: up to max (icon, label) pairs */
int  web_bar(int *icons, const char **labels, int max);
/* 1.4.1: the Saved Sites (for tests): how many, and site i's address / name */
int  web_sites(void);
const char *web_site_url(int i);
const char *web_site_title(int i);
/* 1.4.1: the start page's row (0 web bar, 1 picture bar, 2 Saved Sites) and site */
void web_home_focus(int row, int site);

/* ---- pure helpers (unit tested) ---------------------------------------- */
typedef struct {
    char title[160];
    char url[WEB_URL_MAX];
    char host[96];
    char snippet[320];
} WebResult;

typedef struct {
    char thumb[WEB_URL_MAX];
    char full[WEB_URL_MAX];
    char title[128];
    char site[96];
    int w, h;                 /* the full picture's size, 0 = unknown */
} WebImage;

int  web_parse_ddg(const char *html, size_t len, WebResult *out, int max);
int  web_parse_ddg_lite(const char *html, size_t len, WebResult *out, int max);
int  web_parse_bing_web(const char *html, size_t len, WebResult *out, int max);
int  web_parse_bing(const char *html, size_t len, WebImage *out, int max);
int  web_parse_wallhaven(const char *json, size_t len, WebImage *out, int max);
int  web_parse_commons(const char *json, size_t len, WebImage *out, int max);
int  web_parse_openverse(const char *json, size_t len, WebImage *out, int max);
/* "a b&c" -> "a+b%26c" */
void web_query_encode(const char *in, char *out, size_t cap);
/* resolve a link against the page's address; 0 = done */
int  web_url_resolve(const char *base, const char *rel, char *out, size_t cap);
void web_url_host(const char *url, char *out, size_t cap);
/* typed text -> an address to open, or "" when it is a search */
void web_typed_url(const char *typed, char *out, size_t cap);
/* decode HTML entities in place (UTF-8 out) */
void web_entities(char *s);
int  web_bg_ok(int w, int h);           /* 1: can be the background */

/* ---- a page in reader form ---------------------------------------------- */
enum { WB_PARA = 0, WB_H1, WB_H2, WB_H3, WB_ITEM, WB_QUOTE, WB_PRE, WB_PIC, WB_RULE };
typedef struct { uint8_t kind; uint32_t off, len; int pic; } WebBlock;      /* text = doc->text + off */
typedef struct { uint32_t start, end; uint32_t href; } WebLink;             /* text offsets; href in doc->str */
typedef struct { uint32_t src, alt; uint16_t w, h; } WebPic;                 /* src, alt in doc->str */
#define WEB_MAX_PICS 48
typedef struct {
    char *text;  uint32_t text_len, text_cap;    /* the blocks' text */
    char *str;   uint32_t str_len, str_cap;      /* addresses and picture names */
    WebBlock *block; int nblocks, cap_blocks;
    WebLink *link;   int nlinks, cap_links;
    WebPic pic[WEB_MAX_PICS]; int npics;
    char title[160];
    char url[WEB_URL_MAX];
    int nbuttons;             /* 1.4.1: links made from buttons (onclick="location.href=...") */
} WebDoc;

WebDoc *web_parse_html(const char *html, size_t len, const char *base_url);
void    web_doc_free(WebDoc *d);

#endif

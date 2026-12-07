/* coverart.h - real cover art: find, decode, fit, cache and stream covers.
 *
 * Lookup order (same folders and names webMAN MOD uses, so a webMAN /
 * multiMAN cover pack works as-is):
 *   1. next to the game:      <game path without extension>.JPG/.PNG/.jpg/.png
 *   2. webMAN's temp covers:  /dev_hdd0/tmp/wmtmp/<game file name>.*
 *   by title ID (from the file name, else read from the disc image):
 *   3. PS1/PS2: <mm>/covers_retro/psx/SLUS_209.14_COV.*   (mm = multiMAN roots)
 *   4. <mm>/covers/<ID>.*, also /dev_hdd0/GAMES/covers, /dev_hdd0/GAMEZ/covers
 *   5. /dev_hdd0/tmp/wmtmp/covers/<ID>.*
 *   6. the game's own folder: <folder>/<ID>.*
 *   (1.2: downloaded covers, COVER_DL_DIR/<ID>.*, come right after 2: Download
 *   Missing Covers also replaces multiMAN's small retro-pack covers of 3)
 *
 * A found cover is fitted to the case's art area (never cropped), resized smoothly to the
 * slot texture size, dithered to 16-bit and saved as a small cache file
 * (<cache>/<ps1|ps2|ps3>/<key>.cvr) so the next time it is one file read.
 * Games without a cover get a "<key>.none" marker so the folders are only
 * searched once; "Rescan Library" clears the cache.
 *
 * Threading: one worker thread (cover_worker_main) does all file and decode
 * work. The main thread only posts requests and polls results; the two
 * share a small job table guarded by a spinlock. */
#ifndef SF_COVERART_H
#define SF_COVERART_H

#include <stddef.h>
#include <stdint.h>
#include "cover_cache.h"
#include "discid.h"
#include "scanner.h"   /* FsListFn */
#include "paths.h"

#define COVER_PATH_MAX   512
#define COVER_MAX_CANDS  24
#define COVER_SRC_MAX_DIM 2048     /* larger (decoded) images are skipped: memory stays bounded */
#define COVER_STRETCH_MAX 1.20f  /* shape difference stretched to fill; more is letterboxed */
#define COVER_LOG_LINES  400       /* per-cover log lines (then only a summary) */

typedef struct {
    ReadAtFn read_at;
    int (*is_file)(void *ctx, const char *path);
    int (*is_dir)(void *ctx, const char *path);
    /* Decode a .jpg/.png into malloc'd RGBA bytes (R,G,B,A). 0 = ok. */
    int (*decode)(void *ctx, const char *path, int *w, int *h, uint8_t **rgba);
    /* Create/replace path with a then b. 0 = ok. */
    int (*write_file)(void *ctx, const char *path, const void *a, uint32_t alen, const void *b, uint32_t blen);
    int (*remove)(void *ctx, const char *path);
    int (*mkdir)(void *ctx, const char *path);
    FsListFn list;
    void (*sleep_ms)(void *ctx, int ms);
    void *ctx;
    const char *cache_dir;        /* NULL = no disk cache */
    uint16_t *(*pixels)(int slot);   /* slot texture memory (render.h r_cover_pixels) */
    uint16_t *(*spine_pixels)(int slot);   /* 1.5.4: the slot's spine memory (r_spine_pixels), NULL = none */
} CoverIO;

typedef struct {
    volatile int req_gen;   /* bumped by the main thread for every request */
    volatile int done_gen;  /* set by the worker when that request finished */
    volatile int done_ok;
    int done_year;          /* release year found for the game (0 = unknown) */
    int done_spine_tex;     /* 1.5.4: its own spine (from its cover scan) is in the slot's spine memory */
    uint32_t done_spine;    /* 1.5.3: the cover's left edge, averaged (RGBA), 0 = none */
    int plat, tab, index, is_dir, w, h;
    int kind;               /* 1.4.1: the console it was found as (plat: the case its cover is made for) */
    uint64_t size;
    char path[COVER_PATH_MAX];
    char id[16];
} CoverJob;

typedef struct {
    CoverIO io;
    CoverJob job[CC_MAX_SLOTS];
    volatile int lock;
    volatile int focus_tab, focus_index;
    volatile int quit, running, wipe;
    int probed;             /* which cover folders exist (worker only) */
    unsigned char dir_ok[16];
    uint8_t *scratch;       /* worker: processed pixels before the copy into the slot */
    /* main thread: called by cover_poll for each finished slot (year may be 0) */
    void (*on_result)(void *user, int tab, int index, int year);
    void *on_result_user;
    /* 1.5.3: main thread, cover_poll: the colour of a loaded cover's left edge (its spine's) */
    void (*on_spine)(void *user, int tab, int index, uint32_t rgba);
    /* worker statistics (logged) */
    int n_cache, n_art, n_none, n_logged;
} CoverLoader;

/* ---- pure helpers (unit tested) ---- */
/* 1.5.3: the average colour of the left 6% of a w x h A1R5G5B5 picture
 * (opaque pixels only) as RGBA with alpha 255; 0 = none */
uint32_t cover_edge_color(const uint16_t *px, int w, int h);

/* Texture size for a platform's cover slot (fits R_COVER_MAX_W/H). */
void  cover_tex_size(int plat, int *w, int *h);
/* Width / height of the case's art area (physical proportions). */
float cover_art_aspect(int plat);

typedef struct { char base[COVER_PATH_MAX]; } CoverCand;   /* path without extension */
/* Fill candidate base paths in lookup order. dir_ok (may be NULL = all
 * folders exist) skips multiMAN/webMAN folders known to be missing.
 * Returns the count. */
int   cover_candidates(int plat, const char *game_path, int is_dir, const char *id,
                       const unsigned char *dir_ok, CoverCand *out, int max);
/* The webMAN/multiMAN cover folders (index = dir_ok index). */
int   cover_folder_count(void);
const char *cover_folder(int i);

/* Crop/fit src (w x h RGBA) to `aspect`, resize to tw x th, composite over
 * a dark backdrop and write dithered A1R5G5B5 (opaque). */
void  cover_process(const uint8_t *rgba, int w, int h, float aspect, uint16_t *dst, int tw, int th);

/* Cache file name stem for a game: <cache>/<plat>/<16 hex>. */
void  cover_cache_stem(const char *cache_dir, int plat, const char *game_path, uint64_t size, char *out, size_t cap);

/* ---- Download Missing Covers (0.9.2) ----------------------------------
 * For every game with no cover in any of the folders above, the cover is
 * fetched by title ID and saved as COVER_DL_DIR/<ID>.jpg (or .png), where
 * the normal lookup finds it. Sources, in order:
 *   all:     ManaGunZ's       http://gamecovers.free.fr/download.php?file=<BLUS30177|SLUS_209.14>.jpg
 *   PS3:     GameTDB          http://art.gametdb.com/ps3/cover/<region>/<ID>.jpg
 *   PS1/PS2: RPDB (rom-properties' mirror of the xlenore collections)
 *                             https://rpdbs3.gerbilsoft.com/<ps1|ps2>/cover/<SLUS>/<SLUS-20914>.jpg
 *                             (http://rpdb.gerbilsoft.com/... redirects there)
 *            the xlenore collections on GitHub (HTTPS only)
 * The PS3's own SSL is too old for most sites, so HTTPS needs a build with
 * its own TLS; a source that only answers over HTTPS is reported once. */
#define COVER_DL_DIR       APP_DATA_DIR "/downloaded"
#define COVER_URL_MAX      200
#define COVER_DL_MAX_BYTES (3u * 1024u * 1024u)
#define COVER_DL_URLS      8
/* 1.2.6: a PS3 game no source has a cover for by its own ID: the same game
 * under its other IDs (other regions, the disc version of a PSN game...),
 * found by its name in webMAN MOD's list of PS3 title IDs (~17k lines,
 * "BLES00503 Batman: Arkham Asylum\xE2\x84\xA2"), downloaded once. */
#define COVER_DL_TITLES_URL  "https://raw.githubusercontent.com/aldostools/resources/main/titleid.txt"
#define COVER_DL_TITLES_FILE APP_DATA_DIR "/titleid.txt"
#define COVER_DL_TITLES_MAX  (4u * 1024u * 1024u)
#define COVER_TITLE_ALTS     8   /* 1.3.0: was 4 */
/* lower-case letters and digits only, without [tags], (notes) and anything
 * not ASCII (\xE2\x84\xA2...): "Batman: Arkham Asylum\xE2\x84\xA2" -> "batmanarkhamasylum" */
void cover_title_norm(const char *in, char *out, size_t cap);
/* other PS3 IDs with the same name in list (titleid.txt): disc IDs (B...)
 * first, then PSN ones (NP...); never id itself, other consoles, demos,
 * themes or add-ons. Returns how many (<= max). */
int  cover_title_alts(const char *list, size_t len, const char *id, const char *title, char out[][16], int max);

/* 1.2.4: webMAN MOD's cover set (PS3, by title ID, PSN titles included; HTTPS) */
#define COVER_DL_WMM_FMT   "https://raw.githubusercontent.com/aldostools/resources/main/COV/%s.JPG"

/* GET url. The body goes to buf (at most cap bytes), *len = its size;
 * loc = the Location header (redirects). Returns the HTTP status (200,
 * 404, 301...) or one of COVER_HTTP_* (< 0). */
typedef int (*CoverHttpFn)(void *ctx, const char *url, uint8_t *buf, uint32_t cap, uint32_t *len, char *loc, size_t loc_cap);
enum { COVER_HTTP_NET = -1, COVER_HTTP_TLS = -2, COVER_HTTP_BIG = -3, COVER_HTTP_DNS = -4 };

enum { DL_PENDING = 0, DL_HAVE, DL_NOID, DL_GOT, DL_MISSING, DL_ERROR };
typedef struct {
    int plat, is_dir;
    int shape;                   /* 1.4.1: 1 + the console whose case its cover is made for (0: plat) */
    uint64_t size;
    char path[COVER_PATH_MAX];
    char id[16];
    volatile int state;          /* DL_* */
    int replacing;               /* 1.2: only a multiMAN retro-pack cover so far */
    char title[128];             /* 1.2.6: its name, for the same-title lookup ("" = none) */
    int spine_got;               /* 1.5.4: its spine was cut from a cover scan just now */
} CoverDlItem;

typedef struct {
    CoverDlItem *item;
    int n;
    const CoverIO *io;
    CoverHttpFn http;
    void *http_ctx;
    volatile int pos;            /* games looked at so far (item[0..pos) are final) */
    volatile int cancel, finished;
    int n_have, n_noid, n_got, n_missing, n_error;
    int n_replaced;              /* 1.2: of n_got, games whose only cover was a multiMAN retro-pack one */
    int tls_needed;              /* a source answered only over HTTPS */
    char note[96];               /* why it stopped early ("" = it didn't) */
    /* 1.2.6: the same-title lookup (webMAN's titleid.txt, loaded once) */
    char *titles;
    uint32_t titles_len;
    int titles_tried;
    int n_by_title;              /* of n_got, covers found through another ID with the same title */
    int only_missing;            /* 1.4.1: start-up check: only games with no cover at all, and not
                                  * ones looked for before (their ID.miss marker), no HD pass */
    /* 1.4.2: the PS1 / PS2 name lists (games shown as another console) */
    char *clist[PLAT_COUNT];
    uint32_t clist_len[PLAT_COUNT];
    int clist_tried[PLAT_COUNT];
    int n_console;               /* of n_got, covers of the console a game is shown as */
    const char *save_as;         /* dl_try_urls: this file name instead of the item's ID */
    int n_spines;                /* 1.5.4: PS3 spines cut from full cover scans */
} CoverDl;

/* 1.4.2: a game shown as another console (Game Settings > Category) gets
 * that console's box art: its name is looked up in the console's list
 * (serials and names, downloaded once and kept), the cover downloaded by
 * serial and saved as COVER_DL_DIR/<ID>_<ps1|ps2>.jpg, used first for it. */
#define COVER_PS2_INDEX_URL  "https://raw.githubusercontent.com/xlenore/ps2-covers/main/tools/GameIndex.yaml"
#define COVER_PS1_INDEX_URL  "https://raw.githubusercontent.com/xlenore/psx-covers/main/tools/gamedb.json"
#define COVER_PS2_INDEX_FILE APP_DATA_DIR "/ps2_index.yaml"
#define COVER_PS1_INDEX_FILE APP_DATA_DIR "/ps1_index.json"
#define COVER_INDEX_MAX      (6u * 1024u * 1024u)
/* serials ("SCES50916") of the games named `title` in a PS2 index (PCSX2's
 * GameIndex.yaml) or a PS1 list (JSON: name, codes); demos and trials left
 * out; `region` ('E' Europe, 'U' America, 'J' Japan...) first, then American,
 * then European ones. Returns how many (<= max). */
int  cover_console_ids(int plat, const char *list, size_t len, const char *title, char region, char out[][16], int max);

/* 1.4.1: COVER_DL_DIR/<ID>.miss: no source had a cover for it (the start-up
 * check skips it; Rescan Library looks again) */
#define COVER_MISS_EXT ".miss"

/* ---- 1.5.4: the PS3 games' own spines ---------------------------------
 * GameTDB's full cover scans (http://art.gametdb.com/ps3/coverfullHQ/<region>/
 * <ID>.jpg, about 2000 x 1080: the back, the spine, the front) have the
 * spine as printed. Download Missing Covers fetches a PS3 game's scan (its
 * own disc ID, else the disc releases of the same name: PSN games have no
 * box), cuts the spine out and keeps it as COVER_DL_DIR/<ID>.spine (a small
 * raw picture); none found: <ID>.nospine (the start-up check doesn't ask
 * again, Download Missing Covers does). The cover worker loads it beside the
 * game's cover (TEX_SPINE0 + slot) and the 3D cases print it on their spine. */
#define COVER_SPINE_EXT    ".spine"
#define COVER_NOSPINE_EXT  ".nospine2"   /* 1.5.8: more places looked in: games marked before are looked for again */
#define COVER_SPINE_URL    "http://art.gametdb.com/ps3/%s/%s/%s.jpg"   /* coverfullHQ / coverfull, region, ID */
/* find the spine in a full scan (w x h RGBA: back | spine | front) and cut
 * it out, resized to sw x sh A1R5G5B5 (its back's side on the left, as on
 * the scan). 1.5.8: the back and the front are the same width, so the spine
 * is in the scan's middle: only its width is looked for (its two edges the
 * same distance either side), each edge then a pixel or two either way.
 * 0 = done; -1 = not a full scan (not wide enough) */
int  cover_spine_cut(const uint8_t *rgba, int w, int h, uint16_t *out, int sw, int sh);
/* the .spine file: "SPN2" (1.5.8: centred cuts; "SPN1" files are cut again),
 * width and height (2 bytes each, big end first), then the pixels.
 * write: 0 = done; read: 1 = read (sw x sh) into out */
int  cover_spine_write(const CoverIO *io, const char *path, const uint16_t *px, int sw, int sh);
int  cover_spine_read(const CoverIO *io, const char *path, uint16_t *out, int sw, int sh);

/* The URLs to try for a game, best first. Returns the count. */
int  cover_dl_urls(int plat, const char *id, char out[][COVER_URL_MAX], int max);
/* 1.3.0: a JPEG's / PNG's width and height from its first bytes (1 = found) */
int  cover_image_dims(const uint8_t *b, uint32_t len, int *w, int *h);
/* 1.3.0: 1 = a CMYK / YCCK JPEG (the PS3 decoder can't read it) */
int  cover_image_cmyk(const uint8_t *b, uint32_t len);
/* 1.3.0: covers shorter than this are looked for again in HD (Rescan Library) */
#define COVER_HD_MIN_H 480
/* 1 if the game already has a cover (cache or any lookup folder). */
/* 1.2: what cover a game has: none; only one of multiMAN's retro packs
 * (covers_retro/psx: small, some tinted), which Download Missing Covers
 * replaces; or a good one (anything else, or a cover already made). */
enum { COVER_ART_NONE = 0, COVER_ART_PACK = 1, COVER_ART_GOOD = 2 };
int  cover_art_kind(const CoverIO *io, int plat, const char *path, int is_dir, uint64_t size, const char *id);
int  cover_has_art(const CoverIO *io, int plat, const char *path, int is_dir, uint64_t size, const char *id);
/* Thread body: goes through d->item, sets d->finished at the end. */
void cover_dl_run(CoverDl *d);

/* ---- loader (main thread) ---- */

void cover_loader_init(CoverLoader *L, const CoverIO *io);
/* Queue slot for (plat, path). id may be "" (read from the image). */
void cover_request(CoverLoader *L, int slot, int plat, int tab, int index, const char *path,
                   int is_dir, uint64_t size, const char *id);
/* 1.4.1: the same for a game shown as another console (Category): looked up
 * as kind, made for plat's case */
void cover_request_kind(CoverLoader *L, int slot, int plat, int kind, int tab, int index, const char *path,
                        int is_dir, uint64_t size, const char *id);
/* Forget every queued request (library changed). */
void cover_cancel_all(CoverLoader *L);
/* Tell the worker which game is selected (nearest covers are loaded first). */
void cover_set_focus(CoverLoader *L, int tab, int index);
/* Mark finished slots in cc (defines their textures). Call once per frame. */
void cover_poll(CoverLoader *L, CoverCache *cc);
/* Delete the disk cache (worker does it before its next job). */
void cover_wipe_cache(CoverLoader *L);
/* Ask the worker to stop and wait for it (up to ~2 s). */
void cover_loader_stop(CoverLoader *L);

/* ---- worker ---- */

/* Thread body: loops until cover_loader_stop(). */
void cover_worker_main(void *loader);
/* One unit of work (wipe or one job). Returns 1 if it did something.
 * Host tests call this directly instead of running a thread. */
int  cover_worker_step(CoverLoader *L);

#endif

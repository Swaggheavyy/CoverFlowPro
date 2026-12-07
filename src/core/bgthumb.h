/* bgthumb.h - 1.4.0: small pictures of the user's backgrounds for the
 * Background carousel (Flow Settings > Background).
 *
 * Each picture gets a BGT_W x BGT_H thumbnail, cropped to 16:9 like the
 * background itself. A worker thread makes them (nearest to the carousel's
 * position first) and keeps them next to the picture as ".<name>.thumb", so
 * the next start reads them back instead of decoding the picture again.
 * Only the ones on screen take a texture (R_BGT_SLOTS, render.h). */
#ifndef SF_BGTHUMB_H
#define SF_BGTHUMB_H

#include <stdint.h>
#include "discid.h"

#define BGT_W 192
#define BGT_H 108
#define BGT_MAX 96

enum { BGT_NONE = 0, BGT_WORKING = 1, BGT_READY = 2, BGT_FAILED = -1 };

typedef struct {
    /* thread-safe: decode the picture at path into w x h RGBA, cropped to 16:9; 0 = done */
    int (*decode)(const char *path, int w, int h, unsigned char *rgba);
    int (*run_async)(void (*fn)(void *), void *arg);
    ReadAtFn read_at;               /* the cache (optional) */
    void *fs_ctx;
    int (*write_file)(const char *path, const void *data, uint32_t len);
    const char *dir;                /* the backgrounds folder */
} BgtHost;

void bgt_setup(const BgtHost *h);
/* the pictures, in the carousel's order (main thread) */
void bgt_set_files(const char (*names)[128], int n);
/* the picture the carousel is at: its neighbours are made first */
void bgt_focus(int idx);
/* once a frame (main thread): starts the worker when there's work */
void bgt_tick(void);
/* the texture to draw picture idx with, or -1 (not made yet); main thread */
int  bgt_tex(int idx);
int  bgt_state(int idx);
/* tests: run the worker's loop on this thread until nothing is left */
void bgt_run_now(void);
/* 1 while the worker thread runs */
int  bgt_busy(void);

#endif

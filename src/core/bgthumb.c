/* bgthumb.c - 1.4.0: background thumbnails (see bgthumb.h). */
#include "bgthumb.h"
#include "log.h"
#include "render.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BGT_BYTES ((uint32_t)BGT_W * BGT_H * 4u)

typedef struct {
    char name[128];
    volatile int state;      /* BGT_* */
    unsigned char *px;       /* BGT_READY: the pixels */
    int slot;                /* texture slot holding it, or -1 */
} Thumb;

static BgtHost g_h;
static Thumb g_t[BGT_MAX];
static int g_n;
static volatile int g_focus;
static volatile int g_lock;
static volatile int g_running;          /* the worker thread is alive */
static int g_slot_owner[R_BGT_SLOTS];  /* picture index in each texture slot, -1 = free */
static unsigned g_slot_used[R_BGT_SLOTS];
static unsigned g_frame;
static int g_uploads;                   /* this frame (a few at most: no hitch) */

static void lock(void)   { while (__sync_lock_test_and_set(&g_lock, 1)) { } }
static void unlock(void) { __sync_lock_release(&g_lock); }

void bgt_setup(const BgtHost *h)
{
    int i;
    g_h = *h;
    for (i = 0; i < R_BGT_SLOTS; i++) g_slot_owner[i] = -1;
}

void bgt_set_files(const char (*names)[128], int n)
{
    static Thumb old[BGT_MAX];
    int on, i, j;
    if (n > BGT_MAX) n = BGT_MAX;
    lock();
    on = g_n;
    memcpy(old, g_t, sizeof(old));
    for (i = 0; i < n; i++) {
        sf_strlcpy(g_t[i].name, names[i], sizeof(g_t[i].name));
        g_t[i].state = BGT_NONE; g_t[i].px = NULL; g_t[i].slot = -1;
        for (j = 0; j < on; j++) {
            if (old[j].name[0] && strcmp(old[j].name, names[i]) == 0) {
                g_t[i].state = old[j].state; g_t[i].px = old[j].px;
                old[j].name[0] = '\0'; old[j].px = NULL;
                break;
            }
        }
    }
    g_n = n;
    /* pictures that are gone: their pixels go (one being made: the worker frees it) */
    for (j = 0; j < on; j++) if (old[j].name[0] && old[j].state != BGT_WORKING) free(old[j].px);
    for (i = 0; i < R_BGT_SLOTS; i++) g_slot_owner[i] = -1;     /* textures are filled again as needed */
    unlock();
}

void bgt_focus(int idx) { g_focus = idx; }

int bgt_state(int idx) { return (idx >= 0 && idx < g_n) ? g_t[idx].state : BGT_FAILED; }
int bgt_busy(void) { return g_running; }

static void cache_path(const char *name, char *out, size_t cap)
{
    snprintf(out, cap, "%s/.%s.thumb", g_h.dir ? g_h.dir : ".", name);
}

/* make the next one (nearest to the carousel); 0 = nothing left */
static int work_one(void)
{
    char name[128], path[512], cpath[600];
    unsigned char *px;
    int i, best = -1, bd = 1 << 30, ok = 0, from_cache = 0;
    lock();
    for (i = 0; i < g_n; i++) {
        int d = i - g_focus;
        if (d < 0) d = -d;
        if (g_t[i].state == BGT_NONE && d < bd) { bd = d; best = i; }
    }
    if (best < 0) { unlock(); return 0; }
    g_t[best].state = BGT_WORKING;
    sf_strlcpy(name, g_t[best].name, sizeof(name));
    unlock();

    px = (unsigned char *)malloc(BGT_BYTES);
    if (px) {
        cache_path(name, cpath, sizeof(cpath));
        if (g_h.read_at && g_h.read_at(g_h.fs_ctx, cpath, 0, px, BGT_BYTES) == (int)BGT_BYTES) {
            ok = 1; from_cache = 1;
        } else if (g_h.decode) {
            snprintf(path, sizeof(path), "%s/%s", g_h.dir ? g_h.dir : ".", name);
            ok = g_h.decode(path, BGT_W, BGT_H, px) == 0;
            if (ok && g_h.write_file) g_h.write_file(cpath, px, BGT_BYTES);
        }
    }
    if (!from_cache) log_printf("backgrounds: thumbnail of %s %s", name, ok ? "made" : "failed");
    lock();
    for (i = 0; i < g_n; i++) {
        if (g_t[i].state == BGT_WORKING && strcmp(g_t[i].name, name) == 0) {
            if (ok) { g_t[i].px = px; px = NULL; g_t[i].state = BGT_READY; }
            else g_t[i].state = BGT_FAILED;
            break;
        }
    }
    unlock();
    free(px);           /* gone from the list meanwhile, or failed */
    return 1;
}

static void worker(void *arg)
{
    (void)arg;
    while (work_one()) { }
    __sync_synchronize();
    g_running = 0;
}

void bgt_run_now(void) { while (work_one()) { } }

void bgt_tick(void)
{
    int i, todo = 0;
    g_frame++;
    g_uploads = 0;
    if (g_running) return;
    for (i = 0; i < g_n && !todo; i++) todo = g_t[i].state == BGT_NONE;
    if (!todo || !g_h.run_async) return;
    g_running = 1;
    __sync_synchronize();
    if (g_h.run_async(worker, NULL) != 0) g_running = 0;
}

int bgt_tex(int idx)
{
    Thumb *t;
    int s, pick = -1;
    unsigned oldest = 0xFFFFFFFFu;
    if (idx < 0 || idx >= g_n) return -1;
    t = &g_t[idx];
    if (t->state != BGT_READY) return -1;
    __sync_synchronize();                              /* the worker wrote px before READY */
    if (!t->px) return -1;
    if (t->slot >= 0 && g_slot_owner[t->slot] == idx) { g_slot_used[t->slot] = g_frame; return TEX_BGT0 + t->slot; }
    if (g_uploads >= 2) return -1;                     /* the rest next frame */
    for (s = 0; s < R_BGT_SLOTS; s++) {
        if (g_slot_owner[s] < 0) { pick = s; break; }
        if (g_slot_used[s] != g_frame && g_slot_used[s] < oldest) { oldest = g_slot_used[s]; pick = s; }
    }
    if (pick < 0) return -1;
    if (r_web_upload(TEX_BGT0 + pick, BGT_W, BGT_H, t->px) != 0) return -1;
    if (g_slot_owner[pick] >= 0 && g_slot_owner[pick] < g_n) g_t[g_slot_owner[pick]].slot = -1;
    g_slot_owner[pick] = idx;
    g_slot_used[pick] = g_frame;
    t->slot = pick;
    g_uploads++;
    return TEX_BGT0 + pick;
}

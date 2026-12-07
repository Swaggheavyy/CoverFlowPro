/* library.h - per-platform game lists, sorting, letter table. Fixed memory. */
#ifndef SF_LIBRARY_H
#define SF_LIBRARY_H

#include <stddef.h>
#include <stdint.h>
#include "layout.h"   /* PLAT_* */

#define LIB_MAX_GAMES   2000          /* per platform tab */
#define LIB_POOL_SIZE   (640 * 1024)  /* shared string pool */
#define LIB_BUCKETS     27            /* 0 = '#', 1..26 = A..Z */
#define LIB_MAX_DISCS   1024          /* discs of multi-disc games (all tabs) */
#define LIB_DISCS_PER_GAME 8

enum { GAME_DEMO = 1, GAME_DIR = 2 /* a game folder, not an image file */, GAME_HIDDEN = 4 /* 1.1: hidden in Game Settings */,
       GAME_PKG = 8 /* 1.2: installed from a PKG (/dev_hdd0/game/<ID>) */ };

typedef struct {
    uint32_t title;     /* pool offset: cleaned display title */
    uint32_t path;      /* pool offset: full path (or demo file name) */
    uint32_t id;        /* pool offset: title ID ("" if unknown) */
    uint64_t size;      /* bytes, 0 = unknown */
    const char *genre;  /* static string or NULL */
    uint8_t pmin, pmax; /* players, 0 = unknown */
    uint8_t bucket;
    uint8_t flags;
    uint8_t ndisc;      /* >1: a multi-disc game, its discs are lib->disc[disc0 ..] */
    uint16_t year;      /* release year (GameDB by title ID), 0 = unknown */
    uint16_t disc0;
    uint8_t plat;       /* 1.2: its console (PLAT_*), the same as its tab except in the All Consoles flow */
    uint32_t spine;     /* 1.5.3: its spine's colour (its cover's left edge, RGBA), 0 = not known yet */
    uint8_t kind;       /* 1.4.1: the console it was found as (how it starts, where its cover is looked
                         * for); plat differs when Game Settings > Category moved it to another tab */
} Game;

typedef struct {
    uint32_t path, id;  /* pool offsets */
    uint64_t size;
    uint8_t num;        /* disc number from the name, 1..; 0 = none (see label) */
    uint32_t label;     /* pool offset: name for a disc without a number ("USA, Bonus Disc") */
} Disc;

typedef struct {
    Game games[LIB_MAX_GAMES];
    int count;
    int nhidden;              /* 1.1: hidden games, kept after the shown ones (games[count .. count + nhidden)) */
    int first[LIB_BUCKETS];   /* first index of each bucket, -1 if empty */
    int demo;                 /* 1 if this tab shows the built-in demo list */
    int dropped;              /* games skipped because the tab was full */
} GameList;

typedef struct {
    GameList tab[TAB_COUNT];      /* 1.2: [TAB_ALL] = every console's shown games (lib_build_all) */
    Disc disc[LIB_MAX_DISCS];
    int ndiscs;
    char pool[LIB_POOL_SIZE];
    uint32_t pool_used;
    int pool_full;
} Library;

void lib_clear(Library *lib);
void lib_clear_tab(Library *lib, int plat);
/* Add a game. raw_name is the file/folder name used for the display title
 * and ID. Returns its index or -1 when full. */
int  lib_add(Library *lib, int plat, const char *path, const char *raw_name, uint64_t size,
             const char *genre, int pmin, int pmax, int flags);
const char *lib_str(const Library *lib, uint32_t off);
const char *lib_title(const Library *lib, const Game *g);
const char *lib_path(const Library *lib, const Game *g);
const char *lib_id(const Library *lib, const Game *g);
/* Key for per-game settings: title ID if known, else the file name. */
const char *lib_key(const Library *lib, const Game *g);

/* Sort a tab alphabetically (case-insensitive, '#' bucket first) and rebuild first[]. */
void lib_sort(Library *lib, int plat, int ignore_the);
/* 1.1: move the games hidden(ctx, game) says to hide behind the shown ones
 * (order kept), count = the shown ones; show_all keeps them all shown, only
 * marked GAME_HIDDEN. Letters are rebuilt for what's shown. Returns how
 * many are hidden. lib_sort shows every game again (call this after it). */
int  lib_apply_hidden(Library *lib, int plat, int (*hidden)(void *ctx, const Library *lib, const Game *g), void *ctx,
                      int show_all);
/* 1.2: tab[TAB_ALL] = the shown games of every console (not hidden ones,
 * and no demo tab unless all three are), sorted A-Z as lib_sort does; at most
 * LIB_MAX_GAMES (the rest counted in dropped). Call after lib_sort and
 * lib_apply_hidden of each console. Returns the count. */
int  lib_build_all(Library *lib, int ignore_the);
/* 1.4.1: move game idx (shown or hidden) of console tab `from` to the end of
 * console tab `to` (Game Settings > Category). A demo list in `to` is
 * cleared first. Re-sort both tabs (lib_sort) afterwards. Returns its index
 * in `to`, or -1. */
int  lib_move(Library *lib, int from, int idx, int to);
/* 1.5.0: a list of copies (TAB_FAV, TAB_SEARCH) from the consoles' shown
 * games: rank(ctx, lib, g) >= 0 puts g in it (-1 leaves it out); in rank
 * order, the same rank A-Z. Returns the count. */
int  lib_build_ranked(Library *lib, int tab, int (*rank)(void *ctx, const Library *lib, const Game *g), void *ctx, int ignore_the);
/* Find a game by key in a tab, -1 if absent. */
int  lib_find_key(const Library *lib, int plat, const char *key);

/* Letter jumps. They stop at the first/last letter (no wrap): return sel. */
int  lib_letter_prev(const GameList *gl, int sel);
int  lib_letter_next(const GameList *gl, int sel);

/* Merge games that share a title once disc numbers are left out --
 * "Name (Disc 1)", "Name (Disc 2)", "Name CD3", and also "Name (USA)" with
 * "Name (USA) (Bonus Disc)" -- into one game "Name" (path/ID of its first
 * disc, sizes added) whose discs are listed in lib->disc. Call once after
 * scanning. Returns the number of games merged away. */
int  lib_group_discs(Library *lib, int plat);
/* Disc i (0..ndisc-1, in disc order) of a multi-disc game, NULL otherwise. */
const Disc *lib_game_disc(const Library *lib, const Game *g, int i);
/* "Disc 2", or the disc's own label ("USA, Bonus Disc"). */
void lib_disc_name(const Library *lib, const Disc *d, int i, char *out, size_t cap);

/* Built-in demo library (demo.c). Fills a tab with demo games. */
void demo_fill(Library *lib, int plat);
int  demo_count(int plat);

#endif

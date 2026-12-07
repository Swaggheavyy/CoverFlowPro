/* library.c - per-platform game lists, sorting, letter table. */
#include "library.h"
#include "title.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void lib_clear(Library *lib)
{
    int p;
    lib->pool[0] = '\0';
    lib->pool_used = 1;           /* offset 0 is the empty string */
    lib->pool_full = 0;
    lib->ndiscs = 0;
    for (p = 0; p < TAB_COUNT; p++) lib_clear_tab(lib, p);
}

void lib_clear_tab(Library *lib, int plat)
{
    int b;
    GameList *gl = &lib->tab[plat];
    gl->count = 0; gl->nhidden = 0; gl->demo = 0; gl->dropped = 0;
    for (b = 0; b < LIB_BUCKETS; b++) gl->first[b] = -1;
}

static uint32_t pool_add(Library *lib, const char *s)
{
    size_t n = strlen(s) + 1;
    uint32_t off;
    if (n == 1) return 0;
    if (lib->pool_used + n > LIB_POOL_SIZE) { lib->pool_full = 1; return 0; }
    off = lib->pool_used;
    memcpy(lib->pool + off, s, n);
    lib->pool_used += (uint32_t)n;
    return off;
}

int lib_add(Library *lib, int plat, const char *path, const char *raw_name, uint64_t size,
            const char *genre, int pmin, int pmax, int flags)
{
    GameList *gl;
    Game *g;
    char title[TITLE_MAX], id[TITLEID_MAX];
    if (plat < 0 || plat >= PLAT_COUNT) return -1;
    gl = &lib->tab[plat];
    if (gl->count >= LIB_MAX_GAMES) { gl->dropped++; return -1; }
    title_clean(raw_name, title, sizeof(title));
    title_extract_id(raw_name, id, sizeof(id));
    g = &gl->games[gl->count];
    memset(g, 0, sizeof(*g));
    g->title = pool_add(lib, title);
    g->path = pool_add(lib, path);
    g->id = pool_add(lib, id);
    if (lib->pool_full) { gl->dropped++; return -1; }
    g->size = size;
    g->genre = genre;
    g->pmin = (uint8_t)sf_clampi(pmin, 0, 255);
    g->pmax = (uint8_t)sf_clampi(pmax, 0, 255);
    g->flags = (uint8_t)flags;
    g->bucket = (uint8_t)title_bucket(title, 0);
    g->year = 0;                            /* no release-year source for now */
    g->plat = (uint8_t)plat;                /* 1.2 */
    g->kind = (uint8_t)plat;                /* 1.4.1 */
    return gl->count++;
}

int lib_move(Library *lib, int from, int idx, int to)
{
    GameList *a, *b;
    Game g;
    int total;
    if (from < 0 || from >= PLAT_COUNT || to < 0 || to >= PLAT_COUNT || from == to) return -1;
    a = &lib->tab[from];
    b = &lib->tab[to];
    total = a->count + a->nhidden;
    if (a->demo || idx < 0 || idx >= total) return -1;
    if (b->demo) lib_clear_tab(lib, to);
    if (b->count + b->nhidden >= LIB_MAX_GAMES) return -1;
    g = a->games[idx];
    memmove(&a->games[idx], &a->games[idx + 1], sizeof(Game) * (size_t)(total - idx - 1));
    if (idx < a->count) a->count--; else a->nhidden--;
    b->count += b->nhidden;                 /* every game shown again: lib_apply_hidden sorts them out */
    b->nhidden = 0;
    g.plat = (uint8_t)to;
    g.flags &= (uint8_t)~GAME_HIDDEN;
    b->games[b->count] = g;
    return b->count++;
}

const char *lib_str(const Library *lib, uint32_t off)
{
    if (off >= lib->pool_used) return "";
    return lib->pool + off;
}
const char *lib_title(const Library *lib, const Game *g) { return lib_str(lib, g->title); }
const char *lib_path(const Library *lib, const Game *g)  { return lib_str(lib, g->path); }
const char *lib_id(const Library *lib, const Game *g)    { return lib_str(lib, g->id); }

const char *lib_key(const Library *lib, const Game *g)
{
    const char *id = lib_id(lib, g), *p, *base;
    if (id[0]) return id;
    base = lib_path(lib, g);
    for (p = base; *p; p++) if (*p == '/') base = p + 1;
    return base;
}

/* qsort has no context argument; sorting runs on one thread only. */
static const Library *s_sort_lib;
static int s_sort_ignore_the;

static int cmp_games(const void *a, const void *b)
{
    const Game *ga = (const Game *)a, *gb = (const Game *)b;
    int c = title_compare(lib_title(s_sort_lib, ga), lib_title(s_sort_lib, gb), s_sort_ignore_the);
    if (c) return c;
    c = strcmp(lib_path(s_sort_lib, ga), lib_path(s_sort_lib, gb));
    if (c) return c;
    return (ga->path > gb->path) - (ga->path < gb->path);
}

void lib_sort(Library *lib, int plat, int ignore_the)
{
    GameList *gl = &lib->tab[plat];
    int i, b;
    gl->count += gl->nhidden;            /* 1.1: every game again (lib_apply_hidden hides them after) */
    gl->nhidden = 0;
    for (i = 0; i < gl->count; i++) gl->games[i].flags &= (uint8_t)~GAME_HIDDEN;
    s_sort_lib = lib;
    s_sort_ignore_the = ignore_the;
    if (gl->count > 1) qsort(gl->games, (size_t)gl->count, sizeof(Game), cmp_games);
    for (b = 0; b < LIB_BUCKETS; b++) gl->first[b] = -1;
    for (i = 0; i < gl->count; i++) {
        Game *g = &gl->games[i];
        g->bucket = (uint8_t)title_bucket(lib_title(lib, g), ignore_the);
        if (gl->first[g->bucket] < 0) gl->first[g->bucket] = i;
    }
}

static void rebuild_letters(GameList *gl);
static int cmp_games(const void *a, const void *b);

/* 1.5.4: All in One Flow: the PS3's games first, then the PS2's, then the
 * PS1's, each console's by name (1.2 to 1.5.3: every game by name, the
 * consoles' cases mixed along the row) */
static int plat_rank(int plat) { return plat == PLAT_PS3 ? 0 : plat == PLAT_PS2 ? 1 : 2; }
static int cmp_all(const void *a, const void *b)
{
    int ra = plat_rank(((const Game *)a)->plat), rb = plat_rank(((const Game *)b)->plat);
    if (ra != rb) return ra < rb ? -1 : 1;
    return cmp_games(a, b);
}

int lib_build_all(Library *lib, int ignore_the)
{
    GameList *all = &lib->tab[TAB_ALL];
    int t, i, n = 0, real = 0, dropped = 0;
    for (t = 0; t < PLAT_COUNT; t++) if (!lib->tab[t].demo && lib->tab[t].count > 0) real = 1;
    for (t = 0; t < PLAT_COUNT; t++) {
        const GameList *gl = &lib->tab[t];
        if (real && gl->demo) continue;            /* a console without games doesn't bring its demo list */
        for (i = 0; i < gl->count; i++) {
            if (n >= LIB_MAX_GAMES) { dropped++; continue; }
            all->games[n] = gl->games[i];
            all->games[n].plat = (uint8_t)t;
            n++;
        }
    }
    all->count = n; all->nhidden = 0; all->demo = !real; all->dropped = dropped;
    s_sort_lib = lib;
    s_sort_ignore_the = ignore_the;
    if (n > 1) qsort(all->games, (size_t)n, sizeof(Game), cmp_all);
    rebuild_letters(all);
    return n;
}

typedef struct { Game g; int rank; } RankedGame;
static int cmp_ranked(const void *x, const void *y)
{
    const RankedGame *a = (const RankedGame *)x, *b = (const RankedGame *)y;
    if (a->rank != b->rank) return a->rank < b->rank ? -1 : 1;
    return cmp_games(&a->g, &b->g);
}

int lib_build_ranked(Library *lib, int tab, int (*rank)(void *ctx, const Library *lib, const Game *g), void *ctx, int ignore_the)
{
    static RankedGame tmp[LIB_MAX_GAMES];   /* main thread only */
    GameList *out = &lib->tab[tab];
    int t, i, n = 0, dropped = 0, real = 0;
    if (tab < TAB_ALL || tab >= TAB_COUNT || !rank) return 0;
    for (t = 0; t < PLAT_COUNT; t++) if (!lib->tab[t].demo && lib->tab[t].count > 0) real = 1;
    for (t = 0; t < PLAT_COUNT; t++) {
        const GameList *gl = &lib->tab[t];
        if (real && gl->demo) continue;            /* as All Consoles: no demo list next to real games */
        for (i = 0; i < gl->count; i++) {
            int r = rank(ctx, lib, &gl->games[i]);
            if (r < 0) continue;
            if (n >= LIB_MAX_GAMES) { dropped++; continue; }
            tmp[n].g = gl->games[i];
            tmp[n].g.plat = (uint8_t)t;
            tmp[n].rank = r;
            n++;
        }
    }
    s_sort_lib = lib;
    s_sort_ignore_the = ignore_the;
    if (n > 1) qsort(tmp, (size_t)n, sizeof(RankedGame), cmp_ranked);
    for (i = 0; i < n; i++) {
        out->games[i] = tmp[i].g;
        out->games[i].bucket = (uint8_t)title_bucket(lib_title(lib, &out->games[i]), ignore_the);
    }
    out->count = n; out->nhidden = 0; out->demo = 0; out->dropped = dropped;
    rebuild_letters(out);
    return n;
}

static void rebuild_letters(GameList *gl)
{
    int i, b;
    for (b = 0; b < LIB_BUCKETS; b++) gl->first[b] = -1;
    for (i = 0; i < gl->count; i++)
        if (gl->first[gl->games[i].bucket] < 0) gl->first[gl->games[i].bucket] = i;
}

int lib_apply_hidden(Library *lib, int plat, int (*hidden)(void *ctx, const Library *lib, const Game *g), void *ctx,
                     int show_all)
{
    GameList *gl = &lib->tab[plat];
    static Game tmp[LIB_MAX_GAMES];      /* one thread (the main one) */
    int total = gl->count + gl->nhidden, i, nv = 0, nh = 0;
    if (!hidden || gl->demo) return 0;
    for (i = 0; i < total; i++) {
        Game *g = &gl->games[i];
        if (hidden(ctx, lib, g)) g->flags |= GAME_HIDDEN; else g->flags &= (uint8_t)~GAME_HIDDEN;
        if (g->flags & GAME_HIDDEN) nh++;
    }
    if (show_all || nh == 0) {
        gl->count = total; gl->nhidden = 0;
    } else {
        int k = 0;
        for (i = 0; i < total; i++) if (!(gl->games[i].flags & GAME_HIDDEN)) tmp[k++] = gl->games[i];
        nv = k;
        for (i = 0; i < total; i++) if (gl->games[i].flags & GAME_HIDDEN) tmp[k++] = gl->games[i];
        nh = total - nv;
        memcpy(gl->games, tmp, sizeof(Game) * (size_t)total);
        gl->count = nv; gl->nhidden = nh;
    }
    rebuild_letters(gl);
    return show_all ? 0 : gl->nhidden;
}

int lib_find_key(const Library *lib, int plat, const char *key)
{
    const GameList *gl = &lib->tab[plat];
    int i;
    if (!key || !key[0]) return -1;
    for (i = 0; i < gl->count; i++)
        if (strcmp(lib_key(lib, &gl->games[i]), key) == 0) return i;
    return -1;
}

/* 1.5.4: by runs of one letter along the list, not by the letters' first
 * games: All in One Flow has A..Z once per console (the same on a list in
 * name order) */
int lib_letter_prev(const GameList *gl, int sel)
{
    int j;
    if (gl->count <= 0) return 0;
    sel = sf_clampi(sel, 0, gl->count - 1);
    if (sel > 0 && gl->games[sel - 1].bucket == gl->games[sel].bucket) {   /* go to start of this letter */
        for (j = sel; j > 0 && gl->games[j - 1].bucket == gl->games[sel].bucket; j--) {}
        return j;
    }
    if (sel == 0) return 0;                                                 /* no wrap: stops at the first letter */
    for (j = sel - 1; j > 0 && gl->games[j - 1].bucket == gl->games[sel - 1].bucket; j--) {}
    return j;
}

int lib_letter_next(const GameList *gl, int sel)
{
    int j;
    if (gl->count <= 0) return 0;
    sel = sf_clampi(sel, 0, gl->count - 1);
    for (j = sel + 1; j < gl->count && gl->games[j].bucket == gl->games[sel].bucket; j++) {}
    return j < gl->count ? j : sel;                                         /* no wrap: stops at the last letter */
}

const Disc *lib_game_disc(const Library *lib, const Game *g, int i)
{
    if (!g || g->ndisc < 2 || i < 0 || i >= g->ndisc || g->disc0 + i >= lib->ndiscs) return NULL;
    return &lib->disc[g->disc0 + i];
}

/* Name for a disc without a number: the bracket tags of its file name,
 * e.g. ".../Mortal Kombat - Deception (USA) (Bonus Disc).iso" -> "USA, Bonus Disc". */
static void disc_label(const char *path, char *out, size_t cap)
{
    const char *base = path, *p;
    size_t o = 0;
    int depth = 0;
    for (p = path; *p; p++) if (*p == '/') base = p + 1;
    out[0] = '\0';
    for (p = base; *p && o + 3 < cap; p++) {
        if (*p == '(' || *p == '[') {
            if (depth++ == 0 && o > 0) { out[o++] = ','; out[o++] = ' '; }
            continue;
        }
        if (*p == ')' || *p == ']') { if (depth > 0) depth--; continue; }
        if (depth > 0) out[o++] = *p;
    }
    out[o] = '\0';
    if (!out[0]) {                                   /* no tags: the file name */
        sf_strlcpy(out, base, cap);
        p = strrchr(out, '.');
        if (p && p != out) out[p - out] = '\0';
    }
}

void lib_disc_name(const Library *lib, const Disc *d, int i, char *out, size_t cap)
{
    if (d && d->num > 0) snprintf(out, cap, "Disc %d", d->num);
    else if (d && d->label) sf_strlcpy(out, lib_str(lib, d->label), cap);
    else snprintf(out, cap, "Disc %d", i + 1);
}

static int disc_after(const Library *lib, const Disc *x, const Disc *y)
{
    int kx = x->num ? x->num : 255, ky = y->num ? y->num : 255;
    size_t lx, ly;
    if (kx != ky) return kx > ky;
    lx = strlen(lib_str(lib, x->path)); ly = strlen(lib_str(lib, y->path));
    if (lx != ly) return lx > ly;
    return strcmp(lib_str(lib, x->path), lib_str(lib, y->path)) > 0;
}

int lib_group_discs(Library *lib, int plat)
{
    GameList *gl;
    int i, merged = 0;
    char base[TITLE_MAX], base2[TITLE_MAX], lab[TITLE_MAX];
    if (plat < 0 || plat >= PLAT_COUNT) return 0;
    gl = &lib->tab[plat];
    if (gl->count < 2) return 0;
    lib_sort(lib, plat, 0);              /* discs of one game end up next to each other */
    for (i = 0; i < gl->count; i++) {
        int num, j, a, b, n = 1, members[LIB_DISCS_PER_GAME];
        Disc tmp[LIB_DISCS_PER_GAME];
        uint64_t total = 0;
        uint32_t t;
        title_disc_split(lib_title(lib, &gl->games[i]), base, sizeof(base), &num);
        members[0] = i;
        for (j = i + 1; j < gl->count && j <= i + 2 * LIB_DISCS_PER_GAME && n < LIB_DISCS_PER_GAME; j++) {
            int num2;
            title_disc_split(lib_title(lib, &gl->games[j]), base2, sizeof(base2), &num2);
            if (sf_stricmp(base, base2) == 0) members[n++] = j;
            else if (sf_strnicmp(lib_title(lib, &gl->games[j]), base, strlen(base)) != 0) break;
        }
        if (n < 2 || lib->ndiscs + n > LIB_MAX_DISCS) continue;
        for (a = 0; a < n; a++) {
            const Game *m = &gl->games[members[a]];
            int dn;
            title_disc_split(lib_title(lib, m), base2, sizeof(base2), &dn);
            tmp[a].path = m->path; tmp[a].id = m->id; tmp[a].size = m->size; tmp[a].num = (uint8_t)dn;
            tmp[a].label = 0;
            if (dn == 0) { disc_label(lib_path(lib, m), lab, sizeof(lab)); tmp[a].label = pool_add(lib, lab); }
            total += m->size;
        }
        /* numbered discs in order, then the others (the plainest name first,
         * so "Game (USA)" comes before "Game (USA) (Bonus Disc)") */
        for (a = 1; a < n; a++)
            for (b = a; b > 0 && disc_after(lib, &tmp[b - 1], &tmp[b]); b--) {
                Disc d = tmp[b]; tmp[b] = tmp[b - 1]; tmp[b - 1] = d;
            }
        t = pool_add(lib, base);
        if (t == 0) continue;                               /* pool full: leave them separate */
        for (a = 0; a < n; a++) lib->disc[lib->ndiscs + a] = tmp[a];
        {
            Game *g = &gl->games[i];
            g->title = t;
            g->path = tmp[0].path;
            g->id = tmp[0].id;
            g->size = total;
            g->ndisc = (uint8_t)n;
            g->disc0 = (uint16_t)lib->ndiscs;
            g->bucket = (uint8_t)title_bucket(base, 0);
        }
        lib->ndiscs += n;
        /* drop the other discs' entries (all after i) */
        {
            int r, w = i + 1, c;
            for (r = i + 1; r < gl->count; r++) {
                int is_member = 0;
                for (c = 1; c < n; c++) if (members[c] == r) is_member = 1;
                if (!is_member) gl->games[w++] = gl->games[r];
            }
            merged += gl->count - w;
            gl->count = w;
        }
    }
    return merged;
}

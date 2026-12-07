/* app.c - portable application state machine. */
#include "app.h"
#include "sfo.h"
#include "sound.h"
#include "music.h"
#include "discid.h"
#include "render.h"
#include "log.h"
#include "title.h"
#include "util.h"
#include "bgthumb.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int sync_xmb_priority(App *a);
static void download_start(App *a);
static void web_event(App *a, int ev, const char *arg);
static void launch_xmb_id(App *a, const char *id, const char *name);

static const char *const k_plat_name[TAB_COUNT] = { "PS1", "PS2", "PS3", "All Consoles", "Favorites", "Search" };
static Fm g_fm;                                    /* 1.4.0: File Manager */
const Fm *app_fm(void) { return &g_fm; }
int g_app_demo_library;   /* 1.3.0: the PS3 build has none; unit tests and previews turn it on */

/* Cover cache loader: hand the game to the cover worker. Demo games keep
 * their drawn placeholder. */
static int load_cover(void *user, int tab, int index, int slot_id, CcSlot *slot)
{
    App *a = (App *)user;
    const GameList *gl = &a->lib->tab[tab];
    const Game *g;
    (void)slot;
    if (index < 0 || index >= gl->count) return CC_FAILED;
    g = &gl->games[index];
    if (g->flags & GAME_DEMO) return CC_READY;
    cover_request_kind(a->host.covers, slot_id, app_game_plat(tab, g), app_game_kind(g), tab, index, lib_path(a->lib, g),
                  (g->flags & GAME_DIR) != 0, g->size, lib_id(a->lib, g));
    return CC_LOADING;
}

CcLoadFn app_cover_loader(void) { return load_cover; }

int app_game_plat(int tab, const Game *g)
{
    if (tab >= 0 && tab < PLAT_COUNT) return tab;
    return g && g->plat < PLAT_COUNT ? g->plat : PLAT_PS3;
}

/* 1.4.1: the console a game was found as: how it starts, its Game Settings
 * rows and where its cover is looked for (its tab can be another one) */
int app_game_kind(const Game *g)
{
    return g && g->kind < PLAT_COUNT ? g->kind : PLAT_PS3;
}

/* 1.4.1: Game Settings > Category: the games shown in another console's tab
 * move there (after the scan, before sorting). Returns how many moved. */
static int apply_categories(App *a)
{
    int t, i, moved = 0;
    if (a->settings.game_count == 0) return 0;
    for (t = 0; t < PLAT_COUNT; t++) {
        GameList *gl = &a->lib->tab[t];
        if (gl->demo) continue;
        for (i = gl->count + gl->nhidden - 1; i >= 0; i--) {
            const Game *g = &gl->games[i];
            GameCfg c = settings_game_get(&a->settings, lib_key(a->lib, g));
            int to = c.category >= 1 && c.category <= PLAT_COUNT ? c.category - 1 : app_game_kind(g);
            if (to == t) continue;
            {
                char title[TITLE_MAX];
                sf_strlcpy(title, lib_title(a->lib, g), sizeof(title));
                if (lib_move(a->lib, t, i, to) >= 0) {
                    moved++;
                    log_printf("library: \"%s\" shown under %s (its Category)", title, k_plat_name[to]);
                }
            }
        }
    }
    return moved;
}

/* the cover worker found a game's release year (from its title ID) */
/* 1.5.3: a cover has loaded: its left edge's colour is the spine's from now
 * on (the shelves show many more spines than there are covers in memory) */
static void cover_spine(void *user, int tab, int index, uint32_t rgba)
{
    App *a = (App *)user;
    if (tab < 0 || tab >= TAB_COUNT || index < 0 || index >= a->lib->tab[tab].count) return;
    a->lib->tab[tab].games[index].spine = rgba;
}

static void cover_result(void *user, int tab, int index, int year)
{
    App *a = (App *)user;
    if (year <= 0 || tab < 0 || tab >= TAB_COUNT || index < 0 || index >= a->lib->tab[tab].count) return;
    a->lib->tab[tab].games[index].year = (uint16_t)year;
}

static void drop_covers(App *a)
{
    cc_invalidate(&a->covers);
    if (a->host.covers) cover_cancel_all(a->host.covers);
}

/* ------------------------------------------------------------------ */

void app_init(App *a, Library *lib, const AppHost *host)
{
    int t;
    memset(a, 0, sizeof(*a));
    a->lib = lib;
    if (host) a->host = *host;
    if (!a->host.roots) { a->host.roots = scanner_default_roots(&a->host.nroots); a->usb_roots = 1; }
    settings_defaults(&a->settings);
    lib_clear(lib);
    cc_init(&a->covers, CC_DEFAULT_BUDGET, a->host.covers ? load_cover : NULL, a);
    if (a->host.covers) {
        a->host.covers->on_result = cover_result; a->host.covers->on_result_user = a;
        a->host.covers->on_spine = cover_spine;   /* 1.5.3 */
    }
    input_reset(&a->input);
    hold_exit_reset(&a->hold);
    for (t = 0; t < TAB_COUNT; t++) spring_init(&a->view[t].scroll, 0.0f, SPRING_OMEGA_300MS);
    spring_init(&a->tab_hl, 1.0f, SPRING_OMEGA_300MS);
    spring_init(&a->row_hl, 0.0f, 26.0f);
    spring_init(&a->list_scroll, 0.0f, 24.0f);
    spring_init(&a->title_w, 0.0f, 24.0f);
    a->mode = MODE_LOADING;
    a->load_step = LOAD_START;
    a->tab = a->tab_prev = PLAT_PS2;
    a->tab_anim = 1.0f;
    a->info_t = 1.0f;
    a->letter_t = LETTER_TIME;
    a->toast_t = TOAST_TIME;
    a->music_card_t = MUSIC_CARD_TIME;
    a->music_card_len = MUSIC_CARD_TIME;
    a->music_swap_t = 1.0f;
    a->reveal_start = -1000.0f;
    a->sect = a->sect_prev = SECT_GAMES;     /* 1.3.0 */
    a->sect_anim = 1.0f;
    a->pkgi_tex = -1;
    sf_strlcpy(a->load_status, "Starting\xE2\x80\xA6", sizeof(a->load_status));
    if (a->host.web) web_init(a->host.web);
    a->hdr_sel = HDR_NONE;                   /* 1.4.0 */
    ctl_defaults(a->ctl_map);
    {
        BgtHost bh;
        memset(&bh, 0, sizeof(bh));
        bh.decode = a->host.bg_thumb;
        bh.run_async = a->host.run_async;
        bh.read_at = a->host.read_at;
        bh.fs_ctx = a->host.fs_ctx;
        bh.write_file = a->host.write_file;
        bh.dir = a->host.bg_dir;
        bgt_setup(&bh);
        bgt_set_files(NULL, 0);
    }
}

const Game *app_selected_game(const App *a, int tab)
{
    const GameList *gl = &a->lib->tab[tab];
    int i = a->view[tab].sel;
    if (gl->count <= 0 || i < 0 || i >= gl->count) return NULL;
    return &gl->games[i];
}

int app_tab_has_games(const App *a, int tab) { return a->lib->tab[tab].count > 0; }

int app_panel_visible_rows(const App *a)
{
    return a->panel == PANEL_FLOW ? PANEL_VISIBLE_ROWS_FLOW : PANEL_VISIBLE_ROWS;
}

int app_main_context(const App *a)
{
    return a->mode == MODE_FLOW && a->panel == PANEL_NONE && !a->exiting && !a->display &&
           (a->sect != SECT_WEB || web_at_home());
}

/* ---- 1.3.0: the tab bar ------------------------------------------------ */
int app_bar_items(const App *a, int *items)
{
    int n = 0;
    if (a->search_q[0]) items[n++] = BAR_SEARCH;   /* 1.5.0 */
    items[n++] = BAR_FAV;                          /* 1.5.0 */
    if (a->settings.all_flow) items[n++] = BAR_ALL;
    else if (a->settings.ps3_only) items[n++] = BAR_PS3;
    else { items[n++] = BAR_PS1; items[n++] = BAR_PS2; items[n++] = BAR_PS3; }
    items[n++] = BAR_PKGI;
    items[n++] = BAR_WEB;
    return n;
}

int app_bar_enabled(const App *a, int item)
{
    /* PS1 and PS2 without games are greyed out and skipped; PS3 always stays */
    if (item == BAR_PS1 || item == BAR_PS2) return a->lib->tab[item].count > 0;
    return 1;
}

int app_bar_current(const App *a)
{
    if (a->sect == SECT_PKGI) return BAR_PKGI;
    if (a->sect == SECT_WEB) return BAR_WEB;
    if (a->tab == TAB_FAV) return BAR_FAV;          /* 1.5.0 */
    if (a->tab == TAB_SEARCH) return BAR_SEARCH;
    return a->tab == TAB_ALL ? BAR_ALL : a->tab;
}

int app_bar_pos(const App *a, int item)
{
    int items[BAR_MAX], n = app_bar_items(a, items), i;
    for (i = 0; i < n; i++) if (items[i] == item) return i;
    return 0;
}

static const char *bar_name(int item)
{
    static const char *const names[BAR_MAX] = { "PS1", "PS2", "PS3", "All Consoles", "PKGi", "Web", "Favorites", "Search" };
    return item >= 0 && item < BAR_MAX ? names[item] : "?";
}

static void go_to_item(App *a, int item, int dir)
{
    int to_sect = item == BAR_PKGI ? SECT_PKGI : item == BAR_WEB ? SECT_WEB : SECT_GAMES;
    if (to_sect == SECT_GAMES) {
        int t = item == BAR_ALL ? TAB_ALL : item == BAR_FAV ? TAB_FAV : item == BAR_SEARCH ? TAB_SEARCH : item;
        if (a->sect == SECT_GAMES && t != a->tab) {
            a->tab_prev = a->tab;
            a->tab = t;
            a->tab_dir = dir;
            a->tab_anim = 0.0f;
        } else if (a->sect != SECT_GAMES) {
            a->tab = a->tab_prev = t;          /* back from PKGi / the Web: the row slides in as a whole */
            a->tab_anim = 1.0f;
        }
    }
    if (to_sect != a->sect) {
        a->sect_prev = a->sect;
        a->sect = to_sect;
        a->sect_dir = dir;
        a->sect_anim = 0.0f;
    }
    a->display = 0;
    spring_set(&a->tab_hl, (float)app_bar_pos(a, item));
    a->letter_t = LETTER_TIME;
    a->info_tab = a->tab; a->info_idx = a->view[a->tab].sel;
    sound_play(SND_TAB);
    log_printf("tab: %s", bar_name(item));
}

void app_switch_tab(App *a, int dir)
{
    int items[BAR_MAX], n = app_bar_items(a, items), cur = app_bar_pos(a, app_bar_current(a)), p;
    for (p = cur + dir; p >= 0 && p < n; p += dir)      /* stops at the ends; greyed-out tabs are skipped */
        if (app_bar_enabled(a, items[p])) { go_to_item(a, items[p], dir); return; }
}

void app_show_toast(App *a, const char *msg)
{
    sf_strlcpy(a->toast, msg, sizeof(a->toast));
    a->toast_t = 0.0f;
}

void app_select(App *a, int tab, int index, int animate)
{
    const GameList *gl = &a->lib->tab[tab];
    TabView *v = &a->view[tab];
    if (gl->count <= 0) { v->sel = 0; spring_snap(&v->scroll, 0.0f); return; }
    index = sf_clampi(index, 0, gl->count - 1);
    if (animate) {
        double gap = a->time - v->step_t;
        int one = index == v->sel + 1 || index == v->sel - 1;
        v->step_rate = (one && gap > 0.0 && gap < FLOW_STEP_WINDOW) ? (float)(1.0 / gap) : 0.0f;
        if (one) v->step_t = a->time;
    }
    v->sel = index;
    if (animate) spring_set(&v->scroll, (float)v->sel);
    else spring_snap(&v->scroll, (float)v->sel);
}

static void remember_selection(App *a)
{
    int t;
    for (t = 0; t < TAB_COUNT; t++) {
        const Game *g = app_selected_game(a, t);
        if (g) sf_strlcpy(a->settings.last_key[t], lib_key(a->lib, g), SET_KEY_MAX);
    }
    if (a->tab < PLAT_COUNT) a->settings.last_tab = a->tab;   /* 1.2: the console tab to go back to */
}

void app_save(App *a)
{
    if (!a->settings_ready) return;     /* never overwrite the file with defaults */
    if (a->mode == MODE_FLOW) remember_selection(a);
    if (!a->host.settings_path) return;
    if (settings_save(&a->settings, a->host.settings_path) != 0)
        log_printf("settings: could not write %s", a->host.settings_path);
}

void app_request_exit(App *a, const char *why)
{
    if (a->exiting) return;
    a->exiting = 1;
    a->exit_fade = 0.0f;
    log_printf("exit requested (%s)", why);
    app_save(a);
    /* 0.8.1: a panel stays on screen while the picture fades (Quit / Power Off rows) */
}

/* ------------------------------------------------------------------ */
/* Loading screen state machine                                        */

static void sizes_cancel(App *a);
static void download_cancel(App *a);

static void start_loading(App *a, int rescan)
{
    sizes_cancel(a);
    download_cancel(a);
    a->mode = MODE_LOADING;
    a->load_step = LOAD_START;
    a->load_t = 0.0f;
    a->load_target = 0.0f;
    a->load_shown = 0.0f;
    a->rescan = rescan;
    a->intro = 0.0f;
    a->reveal_start = -1000.0f;     /* ui.c starts the Stage reveal when it can */
    if (!rescan) drop_covers(a);    /* a rescan drops them once the cover flow has faded out */
}

/* 1.1: a game hidden in Game Settings */
static int game_hidden(void *ctx, const Library *lib, const Game *g)
{
    const App *a = (const App *)ctx;
    GameCfg c;
    if (a->settings.game_count == 0) return 0;
    c = settings_game_get(&a->settings, lib_key(lib, g));
    return c.hidden != 0;
}

/* ---- 1.5.0: Favorites (starred games A-Z, then the ones played lately,
 * newest first) and Search (titles holding every word typed) ----------- */
static int rank_fav(void *ctx, const Library *lib, const Game *g)
{
    const App *a = (const App *)ctx;
    const char *key = lib_key(lib, g);
    int r = settings_recent_index(&a->settings, key);
    if (settings_game_get(&a->settings, key).favorite) return 0;
    return r >= 0 ? 1 + r : -1;
}

/* lower-case letters and digits, everything else one space */
static void search_norm(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    int sp = 1;
    for (; *in && o + 1 < cap; in++) {
        unsigned char c = (unsigned char)*in;
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0x80) { out[o++] = (char)c; sp = 0; }
        else if (!sp) { out[o++] = ' '; sp = 1; }
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = '\0';
}

int app_search_rank(const char *title, const char *query)
{
    char t[TITLE_MAX + 2], q[80], *w;
    int prefix = 1;
    t[0] = ' ';
    search_norm(title, t + 1, sizeof(t) - 1);
    search_norm(query, q, sizeof(q));
    if (!q[0]) return -1;
    for (w = strtok(q, " "); w; w = strtok(NULL, " ")) {
        char pat[82];
        if (!strstr(t + 1, w)) return -1;
        snprintf(pat, sizeof(pat), " %s", w);
        if (!strstr(t, pat)) prefix = 0;           /* not at a word's start */
    }
    search_norm(query, q, sizeof(q));
    if (strncmp(t + 1, q, strlen(q)) == 0) return 0;  /* the title starts with it */
    return prefix ? 1 : 2;
}

static int rank_search(void *ctx, const Library *lib, const Game *g)
{
    const App *a = (const App *)ctx;
    return app_search_rank(lib_title(lib, g), a->search_q);
}

static void build_one(App *a, int tab, int (*rank)(void *, const Library *, const Game *), int keep_selection)
{
    char key[SET_KEY_MAX] = "";
    const Game *g = keep_selection ? app_selected_game(a, tab) : NULL;
    int old = a->view[tab].sel, idx;
    if (g) sf_strlcpy(key, lib_key(a->lib, g), sizeof(key));
    lib_build_ranked(a->lib, tab, rank, a, a->settings.ignore_the);
    idx = key[0] ? lib_find_key(a->lib, tab, key) : -1;
    app_select(a, tab, idx >= 0 ? idx : (keep_selection ? old : 0), 0);
}

static void build_lists(App *a, int keep_selection)
{
    build_one(a, TAB_FAV, rank_fav, keep_selection);
    if (a->search_q[0]) build_one(a, TAB_SEARCH, rank_search, keep_selection);
    else lib_clear_tab(a->lib, TAB_SEARCH);
}

static void sort_all(App *a, int keep_selection)
{
    int t;
    for (t = 0; t < PLAT_COUNT; t++) {
        char key[SET_KEY_MAX] = "";
        const Game *g = keep_selection ? app_selected_game(a, t) : NULL;
        int old = a->view[t].sel;
        if (g) sf_strlcpy(key, lib_key(a->lib, g), sizeof(key));
        lib_sort(a->lib, t, a->settings.ignore_the);
        lib_apply_hidden(a->lib, t, game_hidden, a, a->settings.show_hidden);
        if (keep_selection) {
            int idx = lib_find_key(a->lib, t, key);
            app_select(a, t, idx < 0 ? old : idx, 0);    /* hidden: the next game takes its place */
        }
    }
    build_lists(a, keep_selection);                /* 1.5.0: Favorites, Search */
    {   /* 1.2: the All Consoles flow, from what the consoles show */
        char key[SET_KEY_MAX] = "";
        const Game *g = keep_selection ? app_selected_game(a, TAB_ALL) : NULL;
        int old = a->view[TAB_ALL].sel, idx;
        if (g) sf_strlcpy(key, lib_key(a->lib, g), sizeof(key));
        lib_build_all(a->lib, a->settings.ignore_the);
        if (a->lib->tab[TAB_ALL].dropped)
            log_printf("library: All Consoles shows the first %d games (%d more)", a->lib->tab[TAB_ALL].count, a->lib->tab[TAB_ALL].dropped);
        if (keep_selection) {
            idx = lib_find_key(a->lib, TAB_ALL, key);
            app_select(a, TAB_ALL, idx < 0 ? old : idx, 0);
        }
    }
    drop_covers(a);
}

/* 1.6.5: show the i-th PKGi on the PKGi tab: its name, version and icon */
static void pkgi_show(App *a, int i)
{
    char path[64];
    const ScanPkgi *p;
    if (i < 0 || i >= a->pkgi_n) return;
    p = &a->pkgi[i];
    a->pkgi_cur = i;
    sf_strlcpy(a->pkgi_title, p->title[0] ? p->title : "PKGi", sizeof(a->pkgi_title));
    sf_strlcpy(a->pkgi_ver, p->ver, sizeof(a->pkgi_ver));
    snprintf(path, sizeof(path), "/dev_hdd0/game/%s/ICON0.PNG", p->id);
    a->pkgi_tex = -1;
    if (a->host.load_image_tex && a->host.load_image_tex(path, TEX_PKGI, 640, 352, &a->pkgi_w, &a->pkgi_h) == 0) a->pkgi_tex = TEX_PKGI;
}

/* 1.3.0: is PKGi installed, its name and version, its icon. 1.6.5: any PKGi
 * (the scan notes every app whose name or ID says PKGi, whatever fork and
 * title ID); the one last started is shown, else the first found */
static void pkgi_probe(App *a)
{
    static unsigned char buf[8192];
    int i, n, cur = 0;
    a->pkgi_installed = 0;
    a->pkgi_n = 0;
    a->pkgi_cur = 0;
    a->pkgi_title[0] = a->pkgi_ver[0] = '\0';
    for (i = 0; i < a->scanner.npkgi && a->pkgi_n < SCAN_PKGI_MAX; i++) a->pkgi[a->pkgi_n++] = a->scanner.pkgi[i];
    if (a->pkgi_n == 0 && a->host.read_at) {      /* not scanned (a short scan): PKGi PS3's own folder */
        n = a->host.read_at(a->host.fs_ctx, PKGI_DIR "/PARAM.SFO", 0, buf, sizeof(buf));
        if (n > 0) {
            ScanPkgi *p = &a->pkgi[0];
            if (!scanner_pkgi_kind(buf, (size_t)n, p->id, sizeof(p->id), p->title, sizeof(p->title), p->ver, sizeof(p->ver))) {
                sf_strlcpy(p->id, PKGI_ID, sizeof(p->id));
                sf_strlcpy(p->title, "PKGi PS3", sizeof(p->title));
                p->ver[0] = '\0';
            }
            a->pkgi_n = 1;
        }
    }
    if (a->pkgi_n == 0) { log_printf("pkgi: none installed"); return; }
    a->pkgi_installed = 1;
    for (i = 0; i < a->pkgi_n; i++) if (a->settings.pkgi_id[0] && strcmp(a->pkgi[i].id, a->settings.pkgi_id) == 0) cur = i;
    pkgi_show(a, cur);
    for (i = 0; i < a->pkgi_n; i++)
        log_printf("pkgi: %s \"%s\" %s installed%s%s", a->pkgi[i].id, a->pkgi[i].title, a->pkgi[i].ver,
                   i == cur ? " (shown)" : "", i == cur && a->pkgi_tex >= 0 ? " (icon loaded)" : "");
}

/* 1.3.0: PKGi from the PKGi tab. webMAN's /play.ps3?<ID> only knows IDs like
 * BLUS12345; for NP00PKGI3 it pressed ✖ on whatever the XMB had selected
 * (this app), so Cover Flow Pro just started again. */
/* 1.6.5: start the i-th PKGi found (and remember it) */
static void launch_pkgi_at(App *a, int i)
{
    const char *id = (i >= 0 && i < a->pkgi_n) ? a->pkgi[i].id : PKGI_ID;
    char eboot[64];
    snprintf(eboot, sizeof(eboot), "/dev_hdd0/game/%s/USRDIR/EBOOT.BIN", id);
    if (a->host.is_file && !a->host.is_file(a->host.fs_ctx, eboot)) {
        app_show_toast(a, "PKGi's program is missing: install PKGi again");
        return;
    }
    if (i >= 0 && i < a->pkgi_n && (i != a->pkgi_cur || strcmp(a->settings.pkgi_id, id) != 0)) {
        if (i != a->pkgi_cur) pkgi_show(a, i);
        sf_strlcpy(a->settings.pkgi_id, id, sizeof(a->settings.pkgi_id));
        app_save(a);
    }
    /* Starting PKGi's EBOOT.BIN straight from here (exitspawn) doesn't work on
     * HEN: 1.3.0 and 1.3.2 tests ended at the XMB, the hand-over is accepted
     * but PKGi never runs, and the next game start hung the console. PKGi
     * starts like an installed Classic, from a one-item XMB folder. */
    log_printf("launch: PKGi %s through the XMB folder", id);
    launch_xmb_id(a, id, a->pkgi_title[0] ? a->pkgi_title : "PKGi");
}

/* 1.6.5: one PKGi: start it; several: choose which */
static void launch_pkgi(App *a)
{
    if (!a->pkgi_installed) { app_show_toast(a, "No PKGi is installed"); return; }
    if (a->pkgi_n > 1) { app_open_panel(a, PANEL_PKGI); return; }
    launch_pkgi_at(a, a->pkgi_n ? 0 : -1);
}

static void finish_library(App *a)
{
    int t;
    for (t = 0; t < PLAT_COUNT; t++) {
        GameList *gl = &a->lib->tab[t];
        if (gl->count == 0 && g_app_demo_library) {
            demo_fill(a->lib, t);                      /* unit tests and previews only */
            log_printf("library: %s has no games, showing the demo library (%d titles)", k_plat_name[t], gl->count);
        } else if (gl->count == 0) {
            /* 1.3.0: no demo library any more: the tab says there are no games
             * (PS1 / PS2 are greyed out in the tab bar) */
            log_printf("library: %s has no games", k_plat_name[t]);
        } else {
            log_printf("library: %s %d games%s", k_plat_name[t], gl->count,
                       gl->dropped ? " (some skipped: list full)" : "");
        }
    }
    if (a->lib->pool_full) log_printf("library: string pool full, some games skipped");
    for (t = 0; t < PLAT_COUNT; t++) {
        if (a->lib->tab[t].demo) continue;
        {
            int merged = lib_group_discs(a->lib, t), i, d;
            if (merged > 0) log_printf("library: %s multi-disc games grouped (%d disc entries folded into their first disc)", k_plat_name[t], merged);
            for (i = 0; i < a->lib->tab[t].count; i++) {
                const Game *g = &a->lib->tab[t].games[i];
                if (g->ndisc < 2) continue;
                log_printf("library: %s \"%s\" has %d discs:", k_plat_name[t], lib_title(a->lib, g), g->ndisc);
                for (d = 0; d < g->ndisc; d++) {
                    char nm[TITLE_MAX];
                    const Disc *dd = lib_game_disc(a->lib, g, d);
                    lib_disc_name(a->lib, dd, d, nm, sizeof(nm));
                    log_printf("library:   %s = %s", nm, dd ? lib_str(a->lib, dd->path) : "?");
                }
            }
        }
    }
    apply_categories(a);                          /* 1.4.1 */
    sort_all(a, 0);
    for (t = 0; t < TAB_COUNT; t++) {
        int idx = lib_find_key(a->lib, t, a->settings.last_key[t]);
        app_select(a, t, idx < 0 ? 0 : idx, 0);
    }
    a->tab = a->tab_prev = sf_clampi(a->settings.last_tab, 0, PLAT_COUNT - 1);
    if (a->tab != PLAT_PS3 && a->lib->tab[a->tab].count == 0) a->tab = a->tab_prev = PLAT_PS3;   /* 1.3.0: an empty PS1 / PS2 tab */
    if (a->settings.ps3_only) a->tab = a->tab_prev = PLAT_PS3;   /* 1.1 */
    if (a->settings.all_flow) a->tab = a->tab_prev = TAB_ALL;    /* 1.2 */
    a->tab_anim = 1.0f;
    if (a->sect == SECT_GAMES) a->sect_anim = 1.0f;
    spring_snap(&a->tab_hl, (float)app_bar_pos(a, app_bar_current(a)));
    pkgi_probe(a);
    a->info_tab = a->tab;
    a->info_idx = a->view[a->tab].sel;
    a->info_t = 1.0f;
    a->title_w_init = 0;
}

/* Worker-thread scan: the whole library scan runs here so the loading screen
 * keeps animating at full frame rate no matter how slow the disk is. While
 * scan_busy is set, the main thread only reads scanner progress counters. */
/* "Rescan Library": webMAN re-indexes the NTFS drives first (it clears the old
 * index and walks every NTFS drive it has mounted), so games added to or
 * removed from a drive show up. Slow drives can take a while: it runs on the
 * scan thread when there is one. */
static void refresh_ntfs(App *a)
{
    int n;
    if (!a->rescan || !a->host.ntfs_refresh) return;
    a->ntfs_busy = 1;
    __sync_synchronize();
    n = a->host.ntfs_refresh();
    if (n >= 0) log_printf("ntfs: webMAN re-indexed the NTFS drives: %d games", n);
    else log_printf("ntfs: webMAN didn't answer the NTFS refresh; using the index as it is");
    a->ntfs_busy = 0;
    __sync_synchronize();
}

/* read the music folder (start-up and Rescan Library) */
/* ---- the user's background pictures ---------------------------------- */
static int cmp_name_i(const void *x, const void *y) { return sf_stricmp((const char *)x, (const char *)y); }

static void scan_backgrounds(App *a)
{
    static FsEntry ent[320];                  /* 1.4.0: the pictures and their .thumb files */
    static int last = -1;
    int n, i;
    a->nbg_files = 0;
    if (!a->host.bg_dir || !a->host.fs_list) { bgt_set_files(NULL, 0); return; }
    n = a->host.fs_list(a->host.fs_ctx, a->host.bg_dir, ent, 320);
    for (i = 0; i < n && a->nbg_files < APP_MAX_BG_IMAGES; i++) {
        const char *nm = ent[i].name;
        if (ent[i].is_dir || nm[0] == '.' || strlen(nm) >= sizeof(a->bg_files[0])) continue;
        if (!sf_ends_with_i(nm, ".jpg") && !sf_ends_with_i(nm, ".jpeg") && !sf_ends_with_i(nm, ".png")) continue;
        sf_strlcpy(a->bg_files[a->nbg_files++], nm, sizeof(a->bg_files[0]));
    }
    qsort(a->bg_files, (size_t)a->nbg_files, sizeof(a->bg_files[0]), cmp_name_i);
    if (a->nbg_files && a->nbg_files != last) log_printf("backgrounds: %d picture%s in %s", a->nbg_files, a->nbg_files == 1 ? "" : "s", a->host.bg_dir);
    last = a->nbg_files;
    bgt_set_files((const char (*)[128])a->bg_files, a->nbg_files);
}

static int bg_index(const App *a, const char *name)
{
    int i;
    for (i = 0; i < a->nbg_files; i++) if (strcmp(a->bg_files[i], name) == 0) return i;
    return -1;
}

/* make sure the picture the settings ask for is the one in the texture */
static void sync_bg_image(App *a)
{
    char path[512];
    if (a->settings.background != BG_CUSTOM) return;
    if (bg_index(a, a->settings.bg_image) < 0) {
        log_printf("backgrounds: \"%s\" is gone, using Stage", a->settings.bg_image);
        a->settings.background = BG_STAGE;
        return;
    }
    if (strcmp(a->bg_loaded, a->settings.bg_image) == 0) return;
    snprintf(path, sizeof(path), "%s/%s", a->host.bg_dir, a->settings.bg_image);
    if (a->host.load_bg_image && a->host.load_bg_image(path) == 0) {
        sf_strlcpy(a->bg_loaded, a->settings.bg_image, sizeof(a->bg_loaded));
        log_printf("backgrounds: using %s", path);
    } else {
        a->bg_loaded[0] = '\0';
        log_printf("backgrounds: %s could not be loaded", path);
        if (a->mode == MODE_FLOW) app_show_toast(a, "That picture couldn't be loaded (see log)");
    }
}

/* ←/→ on Background (1.4.0: a carousel, centred on the one picked): the
 * styles change at once; a picture is shown once the carousel has rested a
 * moment and the picture is decoded on a worker thread (stepping through
 * them used to decode every one on the way, a stall each time) */
static const int k_bg_styles[BG_NSTYLES] = { BG_STAGE, BG_ANIMATED, BG_AURORA, BG_FIREFLIES, BG_RIBBONS, BG_HALO, BG_TWILIGHT };
#define BG_REST_TIME 0.30

int app_bg_choices(const App *a) { return BG_NSTYLES + a->nbg_files; }

int app_bg_choice(const App *a, int i, int *pic)
{
    *pic = -1;
    if (i < 0) i = 0;
    if (i < BG_NSTYLES) return k_bg_styles[i];
    *pic = i - BG_NSTYLES < a->nbg_files ? i - BG_NSTYLES : a->nbg_files - 1;
    return BG_CUSTOM;
}

/* the choice the settings stand for */
static int bg_current_choice(const App *a)
{
    int i;
    if (a->settings.background == BG_CUSTOM) {
        i = bg_index(a, a->settings.bg_image);
        return i >= 0 ? BG_NSTYLES + i : 0;
    }
    for (i = 0; i < BG_NSTYLES; i++) if (k_bg_styles[i] == a->settings.background) return i;
    return 0;
}

static void background_cycle(App *a, int dir)
{
    int n = app_bg_choices(a), d = dir == 0 ? 1 : dir;
    char val[160];
    if (a->bg_pick < 0 || a->bg_pick >= n) a->bg_pick = bg_current_choice(a);
    if (a->bg_pick + d < 0 || a->bg_pick + d >= n) return;            /* 0.8.2: the ends don't wrap */
    a->bg_pick += d;
    a->bg_pick_t = a->time;
    bgt_focus(a->bg_pick - BG_NSTYLES);
    sound_play(SND_CHANGE);
    if (a->bg_pick < BG_NSTYLES) {
        a->bg_pend = 0;
        a->settings.background = k_bg_styles[a->bg_pick];
        app_row_value(a, ROW_F_BACKGROUND, val, sizeof(val));
        log_printf("flow setting: Background = %s", val);
        app_save(a);
    } else {
        a->bg_pend = 1;
    }
}

static void bg_show_picture(App *a, const char *name)
{
    a->settings.background = BG_CUSTOM;
    sf_strlcpy(a->settings.bg_image, name, sizeof(a->settings.bg_image));
    a->bg_pend = 0;
    log_printf("flow setting: Background = Picture: %s", name);
    app_save(a);
}

static void bg_decode_job(void *arg)
{
    App *a = (App *)arg;
    char path[512];
    int ok;
    snprintf(path, sizeof(path), "%s/%s", a->host.bg_dir, a->bg_job_name);
    ok = a->host.bg_prepare(path) == 0;
    __sync_synchronize();
    a->bg_job = ok ? 2 : -1;
}

/* every frame: the thumbnails, and the picked picture */
static void bg_update(App *a)
{
    int pic = a->bg_pick - BG_NSTYLES;
    bgt_tick();
    if (a->bg_job == 2 || a->bg_job == -1) {           /* a decode has finished */
        int ok = a->bg_job == 2;
        a->bg_job = 0;
        __sync_synchronize();
        if (ok && a->bg_pend && pic >= 0 && pic < a->nbg_files && strcmp(a->bg_files[pic], a->bg_job_name) == 0) {
            if (a->host.bg_commit() == 0) {
                sf_strlcpy(a->bg_loaded, a->bg_job_name, sizeof(a->bg_loaded));
                bg_show_picture(a, a->bg_job_name);
            } else {
                a->bg_pend = 0;
                app_show_toast(a, "That picture couldn't be loaded (see log)");
            }
        } else if (!ok && a->bg_pend && pic >= 0 && pic < a->nbg_files && strcmp(a->bg_files[pic], a->bg_job_name) == 0) {
            a->bg_pend = 0;
            app_show_toast(a, "That picture couldn't be loaded (see log)");
        }
        /* another one picked meanwhile: bg_pend stays, it starts below */
    }
    if (!a->bg_pend || a->bg_job != 0 || a->time - a->bg_pick_t < BG_REST_TIME) return;
    if (pic < 0 || pic >= a->nbg_files) { a->bg_pend = 0; return; }
    if (strcmp(a->bg_loaded, a->bg_files[pic]) == 0) { bg_show_picture(a, a->bg_files[pic]); return; }   /* in the texture already */
    sf_strlcpy(a->bg_job_name, a->bg_files[pic], sizeof(a->bg_job_name));
    if (a->host.bg_prepare && a->host.bg_commit && a->host.run_async) {
        a->bg_job = 1;
        __sync_synchronize();
        if (a->host.run_async(bg_decode_job, a) == 0) return;
        a->bg_job = 0;
    }
    /* no worker: on this thread (tests, the preview) */
    a->settings.background = BG_CUSTOM;
    sf_strlcpy(a->settings.bg_image, a->bg_files[pic], sizeof(a->settings.bg_image));
    sync_bg_image(a);
    bg_show_picture(a, a->bg_files[pic]);
}

static int bg_index(const App *a, const char *name);

static void scan_music(App *a)
{
    /* 1.6.0: the built-in stations (Music: Built-in or Both) and the songs in
     * the music folder (My Music or Both) */
    int files = a->settings.music_src != MUSIC_SRC_BUILTIN && a->host.music_dir && a->host.fs_list && a->host.read_at;
    int gen = a->settings.music_src != MUSIC_SRC_MINE;
    if (!files && !gen) { music_set_playlist(NULL, 0); a->music_scanned = 1; return; }
    music_init(a->host.read_at, a->host.fs_ctx);
    /* 1.1: the app's time here is the same on every start (fixed frames of
     * loading), which made the shuffle play the same order each time */
    music_set_seed((a->host.seed ? a->host.seed : (uint32_t)(a->time * 1000.0)) ^ 0x5F0F1234u);
    music_scan_ex(a->host.fs_list, a->host.fs_ctx, a->host.music_dir, files, gen);
    a->music_scanned = 1;
}

/* ---- 1.6.0: themes: a background, a colour, a sound style and a music
 * station that go together. The pictures come with the package (the PS3
 * build copies them into the backgrounds folder at start-up). */
static const struct { const char *bg; int color, sfx, station; } k_themes[THEME_COUNT] = {
    { NULL, -1, -1, -1 },
    { "Y2K - Liquid Chrome.jpg", UI_COLOR_PINK, SFX_STYLE_Y2K, 3 },      /* Y2K Lounge (1.6.7: its own sound style; was Code) */
    { "Aero - Bubbles.jpg", UI_COLOR_CYAN, SFX_STYLE_AERO, 4 },          /* Aero Sky */
};

static void theme_apply(App *a)
{
    int t = sf_clampi(a->settings.theme, 0, THEME_COUNT - 1), idx;
    char msg[96];
    log_printf("flow setting: Theme = %s", settings_theme_name(t));
    if (t == THEME_OFF) { app_save(a); return; }
    a->settings.ui_color = k_themes[t].color;
    a->settings.sfx_style = k_themes[t].sfx;
    idx = bg_index(a, k_themes[t].bg);
    if (idx >= 0) {                                    /* its picture, through the Background carousel's loader */
        a->bg_pick = BG_NSTYLES + idx;
        a->bg_pick_t = a->time - BG_REST_TIME;
        a->bg_pend = 1;
        bgt_focus(idx);
    } else {
        log_printf("theme: %s isn't in the backgrounds folder", k_themes[t].bg);
    }
    if (a->settings.music_src != MUSIC_SRC_MINE && k_themes[t].station >= 0) {
        char p[16];
        snprintf(p, sizeof(p), "gen:%d", k_themes[t].station);
        music_play(p);
    }
    snprintf(msg, sizeof(msg), "Theme: %s", settings_theme_name(t));
    app_show_toast(a, msg);
    app_save(a);
}

/* Music Volume % -> gain. Songs are mastered near full scale, so even 100%
 * stays well under the UI sounds' level, and the curve is squared so the
 * steps sound even: 50% = 0.125 (-18 dB), 100% = 0.5 (-6 dB). */
float music_gain(int percent)
{
    float v = (float)sf_clampi(percent, 0, 100) / 100.0f;
    return MUSIC_GAIN_MAX * v * v;
}

/* settings -> music, every frame: plays in the cover flow, fades out on exit
 * and launch, quieter while the screen sleeps */
static void music_tick(App *a)
{
    char name[128];
    int gen;
    if (!a->settings_ready) return;
    music_set_volume(music_gain(a->settings.music_volume));
    music_set_shuffle(a->settings.shuffle);
    music_set_duck(1.0f - MUSIC_SLEEP_DUCK * a->sleep_t);
    /* music starts MUSIC_START_DELAY after the cover flow has come in */
    music_set_playing(a->mode == MODE_FLOW && !a->exiting && a->music_scanned &&
                      a->intro >= 1.0f && a->flow_t >= INTRO_TIME + MUSIC_START_DELAY);
    gen = music_current(name, sizeof(name));
    if (gen != a->music_gen) {
        a->music_gen = gen;
        if (gen && a->mode == MODE_FLOW && !a->exiting && !a->asleep && name[0]) {
            /* a card that's still showing swaps the name smoothly (no second slide-in) */
            if (a->music_card_t >= a->music_card_len - 0.5f || !a->music_name[0]) {
                a->music_card_t = 0.0f;
                a->music_swap_t = 1.0f;
            } else {
                sf_strlcpy(a->music_prev_name, a->music_name, sizeof(a->music_prev_name));
                a->music_prev_off = a->music_cur_off;
                a->music_prev_w = a->music_cur_w;
                a->music_swap_t = 0.0f;
                if (a->music_card_t > 0.6f) a->music_card_t = 0.6f;
            }
            a->music_card_len = MUSIC_CARD_TIME;          /* ui.c lengthens it for a name that scrolls */
            sf_strlcpy(a->music_name, name, sizeof(a->music_name));
        }
    }
}

static void music_skip(App *a)
{
    if (music_track_count() > 0 && a->settings.music_volume > 0) { music_next(); return; }
    if (a->settings.music_volume == 0) app_show_toast(a, "Music is off (Music Volume in Flow Settings)");
    else if (a->settings.music_src == MUSIC_SRC_MINE) app_show_toast(a, "No music: put .mp3 files in " APP_DATA_DIR "/music");
}

/* ---- 0.9.0: folder games' sizes --------------------------------------
 * A folder game (GAMES / GAMEZ) has no single file to stat: its size is the
 * sum of everything under it. After loading, a background thread walks each
 * one (the cover flow is already up); the main loop fills the sizes in as
 * they arrive, matching games by path (sorting or a rescan can't mix them). */
#define SIZE_QMAX 512
typedef struct {
    int n, applied, dirs, skipped;
    char (*path)[SCAN_PATH_MAX];
    int *plat;
    uint64_t *size;
    FsListFn list;
    void *ctx;
    volatile int done_upto, cancel, finished;
} SizeJob;

static void sizes_free(SizeJob *j)
{
    if (!j) return;
    free(j->path); free(j->plat); free(j->size); free(j);
}

static void sizes_run(SizeJob *j)
{
    FsEntry *ent = (FsEntry *)malloc(sizeof(FsEntry) * SCAN_DIR_MAX);
    char (*q)[SCAN_PATH_MAX] = (char (*)[SCAN_PATH_MAX])malloc((size_t)SIZE_QMAX * SCAN_PATH_MAX);
    int i;
    for (i = 0; i < j->n && !j->cancel; i++) {
        j->size[i] = (ent && q) ? scanner_dir_size(j->list, j->ctx, j->path[i], ent, q, SIZE_QMAX, &j->cancel, &j->dirs, &j->skipped) : 0;
        __sync_synchronize();
        j->done_upto = i + 1;
    }
    free(ent); free(q);
    __sync_synchronize();
    j->finished = 1;
}

static void sizes_worker(void *arg) { sizes_run((SizeJob *)arg); }

static void sizes_start(App *a)
{
    SizeJob *j;
    int t, i, n = 0;
    for (t = 0; t < PLAT_COUNT; t++)
        for (i = 0; i < a->lib->tab[t].count; i++)
            if ((a->lib->tab[t].games[i].flags & GAME_DIR) && !(a->lib->tab[t].games[i].flags & GAME_DEMO)) n++;
    if (n == 0 || !a->host.fs_list) return;
    j = (SizeJob *)calloc(1, sizeof(SizeJob));
    if (!j) return;
    j->path = (char (*)[SCAN_PATH_MAX])malloc((size_t)n * SCAN_PATH_MAX);
    j->plat = (int *)malloc(sizeof(int) * (size_t)n);
    j->size = (uint64_t *)calloc((size_t)n, sizeof(uint64_t));
    if (!j->path || !j->plat || !j->size) { sizes_free(j); return; }
    for (t = 0; t < PLAT_COUNT; t++)
        for (i = 0; i < a->lib->tab[t].count; i++) {
            const Game *g = &a->lib->tab[t].games[i];
            if (!(g->flags & GAME_DIR) || (g->flags & GAME_DEMO)) continue;
            sf_strlcpy(j->path[j->n], lib_path(a->lib, g), SCAN_PATH_MAX);
            j->plat[j->n++] = t;
        }
    j->list = a->host.fs_list;
    j->ctx = a->host.fs_ctx;
    a->sizes = j;
    log_printf("sizes: working out %d folder game%s in the background", j->n, j->n == 1 ? "" : "s");
    if (!a->host.run_async || a->host.run_async(sizes_worker, j) != 0) sizes_run(j);   /* no thread: now */
}

/* fill in what the thread has found so far (every frame) */
static void sizes_poll(App *a)
{
    SizeJob *j = (SizeJob *)a->sizes;
    if (a->sizes_orphan && ((SizeJob *)a->sizes_orphan)->finished) { sizes_free((SizeJob *)a->sizes_orphan); a->sizes_orphan = NULL; }
    if (!j) return;
    {
        int upto = j->done_upto, k;
        __sync_synchronize();
        for (; j->applied < upto; j->applied++) {
            GameList *gl = &a->lib->tab[j->plat[j->applied]];
            for (k = 0; k < gl->count; k++) {
                Game *g = &gl->games[k];
                if ((g->flags & GAME_DIR) && strcmp(lib_path(a->lib, g), j->path[j->applied]) == 0) {
                    g->size = j->size[j->applied];
                    break;
                }
            }
            {
                int vt;
                for (vt = TAB_ALL; vt < TAB_COUNT; vt++) {   /* 1.2: its copy in All Consoles; 1.5.0: Favorites, Search */
                    gl = &a->lib->tab[vt];
                    for (k = 0; k < gl->count; k++) {
                        Game *g = &gl->games[k];
                        if ((g->flags & GAME_DIR) && strcmp(lib_path(a->lib, g), j->path[j->applied]) == 0) {
                            g->size = j->size[j->applied];
                            break;
                        }
                    }
                }
            }
        }
    }
    if (j->finished && j->applied >= j->n) {
        uint64_t total = 0;
        char sz[32];
        int i;
        for (i = 0; i < j->n; i++) total += j->size[i];
        sf_format_size(total, sz, sizeof(sz));
        log_printf("sizes: %d folder game%s, %s in all (%d folders read%s)", j->n, j->n == 1 ? "" : "s", sz, j->dirs,
                   j->skipped ? ", some too deep to count" : "");
        sizes_free(j);
        a->sizes = NULL;
    }
}

/* a rescan: the library is about to be rebuilt */
static void sizes_cancel(App *a)
{
    SizeJob *j = (SizeJob *)a->sizes;
    if (!j) return;
    j->cancel = 1;
    __sync_synchronize();
    if (j->finished) sizes_free(j);
    else if (!a->sizes_orphan) a->sizes_orphan = j;     /* its thread still uses it */
    a->sizes = NULL;
}

int app_sizes_busy(const App *a) { return a->sizes != NULL; }

/* ---- 0.9.2: Download Missing Covers ----------------------------------
 * A background thread checks every game (cover_dl_run); the main loop
 * reloads each game whose cover arrived, so it fades in where it stands. */
static void dl_free(CoverDl *d) { if (d) { free(d->item); free(d); } }

static void dl_worker(void *arg) { cover_dl_run((CoverDl *)arg); }

static void download_start(App *a)
{
    CoverDl *d;
    int t, i, n = 0;
    if (a->dl) return;                              /* already running: the card shows it */
    a->dl_ran = 1;
    a->dl_replaced = 0;
    a->dl_got = a->dl_missing = a->dl_have = a->dl_noid = a->dl_error = a->dl_tls = 0;
    a->dl_note[0] = '\0';
    if (!a->host.http_get || !a->host.covers) {
        sf_strlcpy(a->dl_note, "Downloading isn't available here", sizeof(a->dl_note));
        a->dl_total = 0;
        log_printf("covers: download not available (no network functions)");
        return;
    }
    for (t = 0; t < PLAT_COUNT; t++)
        for (i = 0; i < a->lib->tab[t].count; i++) if (!(a->lib->tab[t].games[i].flags & GAME_DEMO)) n++;
    a->dl_total = n;
    if (n == 0) { sf_strlcpy(a->dl_note, "No games to look for (only the demo library)", sizeof(a->dl_note)); return; }
    d = (CoverDl *)calloc(1, sizeof(CoverDl));
    if (d) d->only_missing = a->dl_quiet == 2;      /* 1.4.1: the start-up check */
    if (d) d->item = (CoverDlItem *)calloc((size_t)n, sizeof(CoverDlItem));
    if (!d || !d->item) { dl_free(d); sf_strlcpy(a->dl_note, "Not enough memory", sizeof(a->dl_note)); return; }
    for (t = 0; t < PLAT_COUNT; t++)
        for (i = 0; i < a->lib->tab[t].count; i++) {
            const Game *g = &a->lib->tab[t].games[i];
            CoverDlItem *it;
            if (g->flags & GAME_DEMO) continue;
            it = &d->item[d->n++];
            it->plat = app_game_kind(g);               /* 1.4.1: looked up as what it is */
            it->shape = t + 1;                         /* ... its cover made for the tab it's in */
            it->is_dir = (g->flags & GAME_DIR) != 0;
            it->size = g->size;
            sf_strlcpy(it->path, lib_path(a->lib, g), sizeof(it->path));
            sf_strlcpy(it->id, lib_id(a->lib, g), sizeof(it->id));
            sf_strlcpy(it->title, lib_title(a->lib, g), sizeof(it->title));   /* 1.2.6: same-title lookup */
        }
    d->io = &a->host.covers->io;
    d->http = a->host.http_get;
    d->http_ctx = a->host.http_ctx;
    a->dl = d;
    a->dl_applied = 0;
    if (!a->host.run_async || a->host.run_async(dl_worker, d) != 0) cover_dl_run(d);   /* no thread: now */
}

static void download_poll(App *a)
{
    CoverDl *d = a->dl;
    if (a->dl_orphan && a->dl_orphan->finished) { dl_free(a->dl_orphan); a->dl_orphan = NULL; }
    if (!d) return;
    {
        int upto = d->pos, k;
        __sync_synchronize();
        for (; a->dl_applied < upto; a->dl_applied++) {
            const CoverDlItem *it = &d->item[a->dl_applied];
            GameList *gl;
            if (it->state != DL_GOT && !it->spine_got) continue;   /* 1.5.4: a new spine: shown at once too */
            gl = &a->lib->tab[it->shape - 1];
            for (k = 0; k < gl->count; k++)
                if (strcmp(lib_path(a->lib, &gl->games[k]), it->path) == 0) { cc_forget(&a->covers, it->shape - 1, k); break; }
            {
                int vt;
                for (vt = TAB_ALL; vt < TAB_COUNT; vt++) {   /* 1.2; 1.5.0: Favorites, Search */
                    gl = &a->lib->tab[vt];
                    for (k = 0; k < gl->count; k++)
                        if (strcmp(lib_path(a->lib, &gl->games[k]), it->path) == 0) { cc_forget(&a->covers, vt, k); break; }
                }
            }
        }
    }
    if (a->dl_quiet == 1) {               /* 1.4.2: a bar (ui.c), not a toast per game */
        a->dl_last_pos = d->pos;
        a->dl_bar_pos = d->pos; a->dl_bar_n = d->n; a->dl_bar_got = d->n_got;
    }
    a->dl_got = d->n_got; a->dl_replaced = d->n_replaced; a->dl_missing = d->n_missing; a->dl_have = d->n_have; a->dl_noid = d->n_noid;
    a->dl_error = d->n_error; a->dl_tls = d->tls_needed;
    if (d->finished && a->dl_applied >= d->pos) {
        char msg[96];
        int quiet = a->dl_quiet;
        sf_strlcpy(a->dl_note, d->note, sizeof(a->dl_note));
        dl_free(d);
        a->dl = NULL;
        a->dl_quiet = 0;
        if (quiet == 2) {                                   /* 1.4.1: the start-up check: only news */
            if (a->dl_got > 0) {
                snprintf(msg, sizeof(msg), "%d new cover%s downloaded", a->dl_got, a->dl_got == 1 ? "" : "s");
                app_show_toast(a, msg);
            }
        } else if (!(a->about && a->card == CARD_DOWNLOAD)) {      /* the card isn't up: say it in a line */
            if (a->dl_note[0]) sf_strlcpy(msg, a->dl_note, sizeof(msg));
            else if (a->dl_got > 0) snprintf(msg, sizeof(msg), "Library rescanned: %d new cover%s", a->dl_got, a->dl_got == 1 ? "" : "s");
            else sf_strlcpy(msg, "Library rescanned: every game has its cover", sizeof(msg));
            app_show_toast(a, msg);
        }
    }
}

static void download_cancel(App *a)
{
    if (!a->dl) return;
    a->dl->cancel = 1;
    __sync_synchronize();
    if (a->dl->finished) dl_free(a->dl);
    else if (!a->dl_orphan) a->dl_orphan = a->dl;
    a->dl = NULL;
}

int app_download_busy(const App *a, int *pos, int *n, int *got)
{
    if (pos) *pos = a->dl ? a->dl->pos : 0;
    if (n) *n = a->dl ? a->dl->n : a->dl_total;
    if (got) *got = a->dl_got;
    return a->dl != NULL;
}

static void scan_worker(void *arg)
{
    App *a = (App *)arg;
    refresh_ntfs(a);
    while (!scanner_step(&a->scanner, a->lib, a->host.fs_list, a->host.fs_ctx)) { }
    __sync_synchronize();
    a->scan_busy = 0;
}

static void loading_update(App *a, float dt)
{
    int k;
    a->load_t += dt;
    if (!a->rescan && !a->intro_sound && a->settings_ready && a->load_t >= INTRO_SOUND_AT) {   /* 1.6.2 */
        a->intro_sound = 1;
        sound_play_intro();
    }
    if (a->panel != PANEL_NONE) {           /* 0.9.2: a rescan's drawer closes smoothly, the cover flow fading with it */
        a->panel_open = 0;
        a->about = 0;
        anim_approach(&a->panel_anim, 0.0f, 1.0f / (RESCAN_OUT_TIME * 0.8f), dt);
        anim_approach(&a->about_t, 0.0f, 1.0f / (RESCAN_OUT_TIME * 0.8f), dt);
        if (a->panel_anim <= 0.0f) a->panel = PANEL_NONE;
    }
    switch (a->load_step) {
    case LOAD_START:
        if (a->rescan) {
            if (a->load_t < RESCAN_OUT_TIME) break;      /* the cover flow is still fading out */
            drop_covers(a);
            /* "Rescan Library" also looks again for covers of games that had none (0.9.3: made covers are kept) */
            if (a->host.covers) cover_wipe_cache(a->host.covers);
        }
        sf_strlcpy(a->load_status, a->rescan ? "Rescanning library\xE2\x80\xA6" : "Loading settings\xE2\x80\xA6", sizeof(a->load_status));
        a->load_target = 0.06f;
        a->load_step = LOAD_SETTINGS;      /* do the work next frame so this frame renders */
        break;
    case LOAD_SETTINGS:
        if (!a->rescan) {
            settings_defaults(&a->settings);
            if (a->host.settings_path) {
                if (settings_load(&a->settings, a->host.settings_path) == 0)
                    log_printf("settings: loaded %s (%d per-game entries)", a->host.settings_path, a->settings.game_count);
                else
                    log_printf("settings: %s not found, using defaults", a->host.settings_path);
            }
        } else {
            remember_selection(a);
        }
        a->settings_ready = 1;
        if (ctl_parse(a->settings.buttons, a->ctl_map) != 0) ctl_format(a->ctl_map, a->settings.buttons);   /* 1.4.0 */
        else if (!ctl_is_default(a->ctl_map)) log_printf("controls: buttons=%s", a->settings.buttons);
        if (!a->rescan) app_xmb_folder_cleanup(a);       /* 1.2.5 */
        /* a PKG reinstall resets PARAM.SFO: re-apply the saved choice */
        if (!a->rescan && sync_xmb_priority(a) > 0)
            log_printf("xmb: position re-applied; it shows after the next PS3 restart");
        sf_strlcpy(a->load_status, "Preparing graphics\xE2\x80\xA6", sizeof(a->load_status));
        a->load_target = 0.12f;
        a->load_step = LOAD_PREPARE;
        break;
    case LOAD_PREPARE:
        if (a->host.prepare) a->host.prepare();
        scan_backgrounds(a);
        sync_bg_image(a);
        lib_clear(a->lib);
        if (a->usb_roots && a->host.fs_list) {      /* 1.1: FAT32 USB drives, whichever are in now */
            int nb, n, nd;
            const ScanRoot *base = scanner_default_roots(&nb);
            const ScanRoot *r = scanner_roots_with_usb(base, nb, a->host.fs_list, a->host.fs_ctx, &n, &nd);
            a->host.roots = r; a->host.nroots = n;
            if (!nd) log_printf("scan: no USB drives (FAT32) connected");
        }
        scanner_begin(&a->scanner, a->host.roots, a->host.nroots);
        scanner_set_reader(&a->scanner, a->host.read_at, a->host.fs_ctx);
        a->scan_async = 0;
        a->scan_busy = 0;
        if (a->host.fs_list && a->host.run_async) {
            a->scan_busy = 1;
            __sync_synchronize();
            if (a->host.run_async(scan_worker, a) == 0) {
                a->scan_async = 1;
                log_printf("scan: running on a background thread");
            } else {
                a->scan_busy = 0;
                log_printf("scan: background thread failed, scanning on the main thread");
            }
        }
        if (!a->scan_async) refresh_ntfs(a);              /* no scan thread: do it here */
        a->load_target = 0.15f;
        a->load_step = LOAD_SCAN;
        break;
    case LOAD_SCAN:
        if (a->scan_async) {
            if (a->scan_busy) {
                if (a->ntfs_busy) sf_strlcpy(a->load_status, "Updating NTFS drives\xE2\x80\xA6", sizeof(a->load_status));
                else snprintf(a->load_status, sizeof(a->load_status), "Scanning %s games\xE2\x80\xA6",
                              k_plat_name[scanner_platform(&a->scanner)]);
                a->load_target = 0.15f + 0.70f * scanner_progress(&a->scanner);
                break;
            }
            __sync_synchronize();
        } else {
            /* fallback: a directory per frame keeps the animation moving */
            for (k = 0; k < 1; k++) {
                if (!a->host.fs_list) { a->scanner.done = 1; break; }
                if (scanner_step(&a->scanner, a->lib, a->host.fs_list, a->host.fs_ctx)) break;
            }
        }
        snprintf(a->load_status, sizeof(a->load_status), "Scanning %s games\xE2\x80\xA6",
                 k_plat_name[scanner_platform(&a->scanner)]);
        a->load_target = 0.15f + 0.70f * scanner_progress(&a->scanner);
        if (a->scanner.done || !a->host.fs_list) {
            log_printf("scan: done, %d dirs, found PS1=%d PS2=%d PS3=%d (%d of them on NTFS drives, %d installed from PKGs)",
                       a->scanner.dirs_listed, a->scanner.found[0], a->scanner.found[1], a->scanner.found[2],
                       a->scanner.found_ntfs, a->scanner.found_pkg);
            sf_strlcpy(a->load_status, "Sorting\xE2\x80\xA6", sizeof(a->load_status));
            a->load_target = 0.90f;
            a->load_step = LOAD_SORT;
        }
        break;
    case LOAD_SORT:
        finish_library(a);
        sizes_start(a);
        scan_music(a);
        sf_strlcpy(a->load_status, "Doing the Heavy Lifting", sizeof(a->load_status));
        a->load_target = 1.0f;
        a->load_step = LOAD_READY;
        break;
    case LOAD_READY:
        /* the loading screen can't be skipped: it always runs its full time */
        if (a->load_t >= (a->rescan ? RESCAN_MIN_TIME : LOAD_MIN_TIME) && a->load_shown >= 0.999f &&
            (a->rescan || a->reveal_start <= -999.0f || a->load_t >= a->reveal_start + TITLE_SHOW_TIME)) {   /* 1.6.0 */
            a->mode = MODE_FLOW;
            /* 1.3.0: Rescan Library also downloads covers for games that have none
             * (or only a small one): there is no separate button any more */
            if (a->rescan) a->rescan_dl = 1;
            else a->auto_dl = a->host.http_get && a->host.covers;   /* 1.4.1: games added since: their covers too */
            a->flow_t = 0.0f;
            a->intro = 0.0f;
            input_reset(&a->input);
            log_printf("ui: cover flow ready (tab %s)", k_plat_name[a->tab]);
        }
        break;
    }
    /* displayed progress glides toward the target */
    /* the bar fills steadily over the minimum time instead of jumping to full
     * in a quarter second and then sitting on the last message */
    {
        float pace = a->load_t / (a->rescan ? RESCAN_MIN_TIME : LOAD_MIN_TIME);
        float target = sf_minf(a->load_target, sf_maxf(pace, 0.0f));
        a->load_shown += (target - a->load_shown) * sf_minf(1.0f, dt * 6.0f);
        anim_approach(&a->load_shown, target, 0.6f, dt);
    }
}

/* ------------------------------------------------------------------ */
/* Panels                                                              */

static void ps2cfg_probe(App *a, const Game *g);
static void consoles_changed(App *a);
static void move_game(App *a, const Game *g, int from, int to);

void app_open_panel(App *a, int panel)
{
    const Game *g = app_selected_game(a, a->tab);
    /* 1.2: the game's console (All Consoles). 1.4.1: the console it was found
     * as (Emulator, PS2 Config...), also when its Category shows it elsewhere */
    int plat = g ? app_game_kind(g) : app_game_plat(a->tab, g);
    if ((panel == PANEL_GAME || panel == PANEL_DISC) && !g) return;
    if (panel == PANEL_DISC && g->ndisc < 2) return;
    if (panel == PANEL_PKGI && a->pkgi_n < 2) return;
    a->panel = panel;
    a->panel_open = 1;
    if (panel == PANEL_PKGI) {                   /* 1.6.5: Choose PKGi */
        int i;
        a->nrows = a->pkgi_n < MENU_MAX_ROWS ? a->pkgi_n : MENU_MAX_ROWS;
        for (i = 0; i < a->nrows; i++) a->rows[i] = ROW_P_PKGI;
    } else if (panel == PANEL_DISC) {
        int i;
        a->nrows = g->ndisc < MENU_MAX_ROWS ? g->ndisc : MENU_MAX_ROWS;
        for (i = 0; i < a->nrows; i++) a->rows[i] = ROW_D_DISC;
    } else {
        a->nrows = menu_rows(panel, plat, a->rows, MENU_MAX_ROWS);
        if (panel == PANEL_GAME && (g->flags & GAME_PKG)) {
            /* 1.2: an installed game brings its own emulator and config.
             * 1.2.2: it's started from its XMB icon (nothing is mounted), so
             * Auto-play and Offline mode don't apply to it either. */
            int i, m = 0;
            for (i = 0; i < a->nrows; i++)
                if (a->rows[i] != ROW_G_EMULATOR && a->rows[i] != ROW_G_PS2CFG &&
                    a->rows[i] != ROW_G_OFFLINE && a->rows[i] != ROW_G_AUTOPLAY) a->rows[m++] = a->rows[i];
            a->nrows = m;
        }
    }
    a->flow_group = -1;
    a->row = 0;
    a->hdr_sel = HDR_NONE;                       /* 1.4.0 */
    if (panel == PANEL_FLOW) {                   /* 1.4.0: pictures saved since (the Web tab, FTP) show up */
        scan_backgrounds(a);
        if (!a->bg_pend) a->bg_pick = bg_current_choice(a);
        bgt_focus(a->bg_pick - BG_NSTYLES);
    }
    if (panel == PANEL_PKGI) a->row = sf_clampi(a->pkgi_cur, 0, a->nrows - 1);   /* the one last used */
    spring_snap(&a->row_hl, (float)a->row);
    spring_snap(&a->list_scroll, 0.0f);
    a->page_t = 0.0f; a->page_dir = 1;
    a->panel_plat = plat;
    a->panel_tab = a->tab;
    a->panel_game = a->view[a->tab].sel;
    if (g) a->panel_cfg = settings_game_get(&a->settings, lib_key(a->lib, g));
    a->panel_fav0 = a->panel_cfg.favorite;       /* 1.5.0 */
    a->ps2cfg_ok = 0;
    if (g && panel == PANEL_GAME && plat == PLAT_PS2 && !(g->flags & GAME_PKG)) ps2cfg_probe(a, g);
    sound_play(SND_OPEN);
    log_printf("panel: open %s%s%s", panel == PANEL_GAME ? "Game Settings" : panel == PANEL_DISC ? "Choose Disc" :
               panel == PANEL_PKGI ? "Choose PKGi" : "Flow Settings",
               g && panel != PANEL_FLOW && panel != PANEL_PKGI ? " for " : "", g && panel != PANEL_FLOW && panel != PANEL_PKGI ? lib_title(a->lib, g) : "");
}

void app_close_panel(App *a)
{
    if (a->panel == PANEL_NONE) return;
    if (a->panel_open) sound_play(SND_CLOSE);
    if (a->panel_open && a->panel == PANEL_GAME) {
        /* 1.1: Hide Game takes effect as Game Settings closes (not under it) */
        const Game *g = app_selected_game(a, a->tab);
        if (g && ((g->flags & GAME_HIDDEN) != 0) != (a->panel_cfg.hidden != 0)) {
            log_printf("game: \"%s\" %s", lib_title(a->lib, g), a->panel_cfg.hidden ? "hidden" : "shown again");
            sort_all(a, 1);
            a->info_tab = a->tab; a->info_idx = a->view[a->tab].sel;
        }
        if (a->panel_cfg.favorite != a->panel_fav0) {   /* 1.5.0: in or out of Favorites */
            log_printf("game: \"%s\" %s Favorites", a->panel_cfg.key, a->panel_cfg.favorite ? "added to" : "taken out of");
            sort_all(a, 1);
            a->info_tab = a->tab; a->info_idx = a->view[a->tab].sel;
        }
        g = app_selected_game(a, a->tab);
        if (g) {                                 /* 1.4.1: Category: to another console's tab */
            int from = app_game_plat(a->tab, g), to = menu_category(app_game_kind(g), &a->panel_cfg);
            if (to != from) move_game(a, g, from, to);
        }
    }
    a->panel_open = 0;
}

/* 1.4.1: the game g (selected in the shown tab) goes to console tab `to`; the
 * cover flow follows it there when the tabs are shown */
static void move_game(App *a, const Game *g, int from, int to)
{
    char key[SET_KEY_MAX], title[TITLE_MAX], path[SCAN_PATH_MAX], msg[96];
    GameList *gl = &a->lib->tab[from];
    int i, total = gl->count + gl->nhidden, idx = -1;
    sf_strlcpy(key, lib_key(a->lib, g), sizeof(key));
    sf_strlcpy(title, lib_title(a->lib, g), sizeof(title));
    sf_strlcpy(path, lib_path(a->lib, g), sizeof(path));
    for (i = 0; i < total; i++)                  /* its own entry (g may be the All Consoles copy) */
        if (strcmp(lib_path(a->lib, &gl->games[i]), path) == 0) { idx = i; break; }
    if (idx < 0 || lib_move(a->lib, from, idx, to) < 0) { app_show_toast(a, "Couldn't move the game"); return; }
    log_printf("game: \"%s\" moved from %s to %s (Category)", title, k_plat_name[from], k_plat_name[to]);
    sort_all(a, a->tab >= TAB_ALL);
    if (a->tab < TAB_ALL && !a->settings.ps3_only) {
        idx = lib_find_key(a->lib, to, key);
        if (idx >= 0) app_select(a, to, idx, 0);
        a->tab_prev = a->tab;
        a->tab = to;
        a->tab_dir = to > a->tab_prev ? 1 : -1;
        a->tab_anim = 0.0f;
        spring_set(&a->tab_hl, (float)app_bar_pos(a, app_bar_current(a)));
        a->letter_t = LETTER_TIME;
    }
    a->info_tab = a->tab; a->info_idx = a->view[a->tab].sel;
    snprintf(msg, sizeof(msg), "Moved to %s", k_plat_name[to]);
    app_show_toast(a, msg);
    /* 1.4.2: its box art as that console, looked for now (in the background) */
    if (a->host.http_get && a->host.covers) a->auto_dl = 1;
}

/* Make our PARAM.SFO's ITEM_PRIORITY match the setting. Returns 1 if the
 * file was changed, 0 if it already matched, -1 on error (logged). */
static int sync_xmb_priority(App *a)
{
    uint32_t want = a->settings.xmb_top ? SFO_PRIORITY_TOP : SFO_PRIORITY_NORMAL, have = 0;
    int rc;
    if (!a->host.own_sfo_path) return 0;
    rc = sfo_file_get_u32(a->host.own_sfo_path, "ITEM_PRIORITY", &have);
    if (rc != 0) {
        log_printf("xmb: can't read ITEM_PRIORITY from %s (code %d)", a->host.own_sfo_path, rc);
        return -1;
    }
    if (have == want) return 0;
    rc = sfo_file_set_u32(a->host.own_sfo_path, "ITEM_PRIORITY", want);
    if (rc != 0) {
        log_printf("xmb: can't write ITEM_PRIORITY to %s (code %d)", a->host.own_sfo_path, rc);
        return -1;
    }
    log_printf("xmb: ITEM_PRIORITY %u -> %u (%s)", (unsigned)have, (unsigned)want, a->settings.xmb_top ? "pinned to top" : "normal");
    return 1;
}

/* ------------------------------------------------------------------ */
/* PS2 config picker (launch.h explains how webMAN uses CONFIG files)  */

static unsigned char g_cfg_a[64 * 1024], g_cfg_b[64 * 1024];

static App *g_isfile_app;
static int host_is_file(void *ctx, const char *path)
{
    (void)ctx;
    return g_isfile_app && g_isfile_app->host.is_file && g_isfile_app->host.is_file(g_isfile_app->host.fs_ctx, path);
}

/* whole small file -> buf; length, or -1 (missing / unreadable / too big) */
static int cfg_read(const App *a, const char *path, unsigned char *buf, int cap)
{
    int n;
    if (!a->host.read_at) return -1;
    n = a->host.read_at(a->host.fs_ctx, path, 0, buf, (uint32_t)cap);
    return (n < 0 || n >= cap) ? -1 : n;
}

/* the PS2 ID of a disc (from the library, else from the ISO itself) */
static int ps2_disc_id(const App *a, const char *path, const char *lib_id, char *gid, size_t cap)
{
    char raw[32];
    if (lib_id && ps2cfg_game_id(lib_id, gid, cap)) return 1;
    if (a->host.read_at && discid_read(PLAT_PS2, path, 0, a->host.read_at, a->host.fs_ctx, raw, sizeof(raw)))
        return ps2cfg_game_id(raw, gid, cap);
    return 0;
}

/* Is <iso>.CONFIG one of the standard files (a copy we can drop)? */
static int cfg_is_standard(App *a, const char *gid, const unsigned char *data, int len)
{
    int t;
    char src[COVER_PATH_MAX];
    g_isfile_app = a;
    for (t = PS2CFG_CUSTOM; t < PS2CFG_COUNT; t++) {
        int n;
        if (!ps2cfg_find(t, gid, host_is_file, NULL, src, sizeof(src))) continue;
        n = cfg_read(a, src, g_cfg_b, (int)sizeof(g_cfg_b));
        if (n == len && memcmp(g_cfg_b, data, (size_t)len) == 0) return 1;
    }
    return 0;
}

/* What webMAN would use for this disc if Cover Flow Pro leaves it to it */
static int cfg_auto_pick(App *a, const char *iso, const char *gid)
{
    char p[COVER_PATH_MAX];
    int n, t;
    static const int order[] = { PS2CFG_APP, PS2CFG_CUSTOM, PS2CFG_NET, PS2CFG_GX, PS2CFG_SOFT };
    g_isfile_app = a;
    snprintf(p, sizeof(p), "%s.CONFIG" PS2CFG_BACKUP_EXT, iso);
    if (host_is_file(NULL, p)) return PS2CFG_OWN;              /* put back on launch */
    snprintf(p, sizeof(p), "%s.CONFIG", iso);
    n = cfg_read(a, p, g_cfg_a, (int)sizeof(g_cfg_a));
    if (n >= 0 && !cfg_is_standard(a, gid, g_cfg_a, n)) return PS2CFG_OWN;
    if (a->ps2cfg_wm_off) return -1;                          /* webMAN won't copy one */
    for (t = 0; t < 5; t++) if (ps2cfg_find(order[t], gid, host_is_file, NULL, p, sizeof(p))) return order[t];
    return -1;
}

static void ps2cfg_probe(App *a, const Game *g)
{
    const Disc *d = lib_game_disc(a->lib, g, 0);
    const char *path = d ? lib_str(a->lib, d->path) : lib_path(a->lib, g);
    const char *lid = lib_str(a->lib, d ? d->id : g->id);
    char p[COVER_PATH_MAX];
    int t;
    a->ps2cfg_ok = 0; a->ps2cfg_avail = 1u; a->ps2cfg_auto = -1; a->ps2cfg_gid[0] = '\0'; a->ps2cfg_wm_off = 0;
    if ((g->flags & GAME_DEMO) || !ps2cfg_is_iso(path)) return;
    if (!a->host.is_file || !a->host.read_at || !a->host.write_file || !a->host.remove_file) return;
    if (!ps2_disc_id(a, path, lid, a->ps2cfg_gid, sizeof(a->ps2cfg_gid))) return;
    {
        WmConfig wm;
        memset(&wm, 0, sizeof(wm));
        if (a->host.read_wm_config) a->host.read_wm_config(&wm);
        a->ps2cfg_wm_off = wm.valid && wm.ps2config_off;
    }
    g_isfile_app = a;
    for (t = PS2CFG_CUSTOM; t < PS2CFG_COUNT; t++)
        if (ps2cfg_find(t, a->ps2cfg_gid, host_is_file, NULL, p, sizeof(p))) a->ps2cfg_avail |= 1u << t;
    a->ps2cfg_auto = cfg_auto_pick(a, path, a->ps2cfg_gid);
    a->ps2cfg_ok = 1;
    log_printf("ps2 config: %s, found:%s%s%s%s%s, Auto gives %s", a->ps2cfg_gid,
               (a->ps2cfg_avail & 2u) ? " CUSTOM" : "", (a->ps2cfg_avail & 4u) ? " NET" : "",
               (a->ps2cfg_avail & 8u) ? " GX" : "", (a->ps2cfg_avail & 16u) ? " SOFT" : "",
               (a->ps2cfg_avail & 32u) ? " PS2-Config-app" : "",
               a->ps2cfg_auto < 0 ? "none" : ps2cfg_name(a->ps2cfg_auto));
}

/* 0.7.5: copies written before Cover Flow Pro kept a list of them. Leaving a
 * config that Cover Flow Pro set (old > 0): a .CONFIG next to the game's ISOs
 * that is exactly that config is Cover Flow Pro's copy from a launch with it. */
static void ps2cfg_adopt_old_copies(App *a, int old)
{
    const Game *g;
    char src[COVER_PATH_MAX], cfg[COVER_PATH_MAX];
    int i, n, m, nd;
    if (old <= 0 || a->panel_game < 0 || a->panel_game >= a->lib->tab[a->panel_tab].count) return;
    g = &a->lib->tab[a->panel_tab].games[a->panel_game];
    g_isfile_app = a;
    if (!a->ps2cfg_gid[0] || !ps2cfg_find(old, a->ps2cfg_gid, host_is_file, NULL, src, sizeof(src))) return;
    m = cfg_read(a, src, g_cfg_b, (int)sizeof(g_cfg_b));
    if (m < 0) return;
    nd = g->ndisc > 0 ? g->ndisc : 1;
    for (i = 0; i < nd; i++) {
        const Disc *d = lib_game_disc(a->lib, g, i);
        const char *path = d ? lib_str(a->lib, d->path) : lib_path(a->lib, g);
        snprintf(cfg, sizeof(cfg), "%s.CONFIG", path);
        if (settings_cfg_copy_has(&a->settings, sf_hash(cfg))) continue;
        n = cfg_read(a, cfg, g_cfg_a, (int)sizeof(g_cfg_a));
        if (n == m && memcmp(g_cfg_a, g_cfg_b, (size_t)n) == 0) {
            settings_cfg_copy_add(&a->settings, sf_hash(cfg));
            log_printf("ps2 config: %s is Cover Flow Pro's %s copy (from before 0.7.5)", cfg, ps2cfg_name(old));
        }
    }
}

/* ←/→/✖ on the row: step through Auto and the configs that exist */
int app_row_can_change(const App *a, RowKind k, int dir)
{
    int cur, n;
    if (k == ROW_F_BACKGROUND) {                 /* the carousel: built-in looks, then the pictures */
        int choices = app_bg_choices(a), at = a->bg_pick;
        if (at < 0 || at >= choices) {
            int i;
            at = 0;
            for (i = 0; i < BG_NSTYLES; i++) if (k_bg_styles[i] == a->settings.background) at = i;
        }
        return dir < 0 ? at > 0 : at < choices - 1;
    }
    if (k == ROW_G_PS2CFG) {                      /* as ps2cfg_cycle steps */
        int c = sf_clampi(a->panel_cfg.ps2cfg, 0, PS2CFG_COUNT - 1), i;
        if (!a->ps2cfg_ok || a->ps2cfg_avail == 1u) return 0;
        for (i = 0; i < PS2CFG_COUNT; i++) {
            c += dir < 0 ? -1 : 1;
            if (c < 0 || c >= PS2CFG_COUNT) return 0;
            if (c > 0 && c == a->ps2cfg_auto && c != a->panel_cfg.ps2cfg) continue;
            if (a->ps2cfg_avail & (1u << c)) return 1;
        }
        return 0;
    }
    if (!menu_value_pos(k, a->panel_plat, &a->settings, &a->panel_cfg, &cur, &n)) return 1;
    return dir < 0 ? cur > 0 : cur < n - 1;
}

static void ps2cfg_cycle(App *a, int dir)
{
    int cur = sf_clampi(a->panel_cfg.ps2cfg, 0, PS2CFG_COUNT - 1), i, d = dir == 0 ? 1 : dir;
    char val[64];
    /* 1.2: nothing to choose: the row says so ("Not available" / "None
     * found") and stays put; no pop-up any more */
    if (!a->ps2cfg_ok || a->ps2cfg_avail == 1u) return;
    for (i = 0; i < PS2CFG_COUNT; i++) {
        cur += d;
        if (cur < 0 || cur >= PS2CFG_COUNT) return;      /* 0.8.2: the ends don't wrap */
        /* 0.8.1: the config Auto already picks isn't listed a second time */
        if (cur > 0 && cur == a->ps2cfg_auto && cur != a->panel_cfg.ps2cfg) continue;
        if (a->ps2cfg_avail & (1u << cur)) break;
    }
    if (cur >= PS2CFG_COUNT || cur == a->panel_cfg.ps2cfg) return;
    ps2cfg_adopt_old_copies(a, a->panel_cfg.ps2cfg);
    a->panel_cfg.ps2cfg = (signed char)cur;
    sound_play(SND_CHANGE);
    if (settings_game_set(&a->settings, &a->panel_cfg) != 0) log_printf("settings: per-game table full, change not stored");
    app_row_value(a, ROW_G_PS2CFG, val, sizeof(val));
    log_printf("game setting: [%s] PS2 Config = %s", a->panel_cfg.key, val);
    app_save(a);
}

/* 1.4.1: a picture's name in the Background row: "Downloads" for one saved
 * from the Web tab (web_<8 hex>.jpg: its name means nothing), else
 * "Picture: <its name>" */
void app_bg_label(const char *file, char *out, size_t cap)
{
    char nm[128], *dot;
    int i, web = strncmp(file, "web_", 4) == 0;
    for (i = 4; web && i < 12; i++) {
        char c = file[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) web = 0;
    }
    if (web && file[12] == '.') { sf_strlcpy(out, "Downloads", cap); return; }
    sf_strlcpy(nm, file, sizeof(nm));
    dot = strrchr(nm, '.');
    if (dot && dot != nm) *dot = '\0';
    snprintf(out, cap, "Picture: %s", nm);
}

void app_row_value(const App *a, RowKind k, char *out, size_t cap)
{
    if (k == ROW_F_BACKGROUND && a->bg_pend && a->bg_pick >= BG_NSTYLES && a->bg_pick < BG_NSTYLES + a->nbg_files) {
        app_bg_label(a->bg_files[a->bg_pick - BG_NSTYLES], out, cap);   /* 1.4.0: the picture picked, while it loads */
        return;
    }
    if (k == ROW_F_BACKGROUND && a->settings.background == BG_CUSTOM) {
        app_bg_label(a->settings.bg_image, out, cap);
        return;
    }
    if (k != ROW_G_PS2CFG || a->panel != PANEL_GAME) {
        menu_value_text(k, a->panel_plat, &a->settings, &a->panel_cfg, out, cap);
        return;
    }
    if (!a->ps2cfg_ok) { sf_strlcpy(out, "Not available", cap); return; }
    if (a->ps2cfg_avail == 1u && a->panel_cfg.ps2cfg <= 0) { sf_strlcpy(out, "None found", cap); return; }   /* 1.2 */
    if (a->panel_cfg.ps2cfg > 0 && (a->ps2cfg_avail & (1u << a->panel_cfg.ps2cfg)))
        sf_strlcpy(out, ps2cfg_name(a->panel_cfg.ps2cfg), cap);
    else if (a->panel_cfg.ps2cfg > 0)
        snprintf(out, cap, "%s (missing)", ps2cfg_name(a->panel_cfg.ps2cfg));
    else if (a->ps2cfg_auto < 0)
        sf_strlcpy(out, a->ps2cfg_wm_off ? "Auto (off in webMAN)" : "Auto (none found)", cap);
    else
        snprintf(out, cap, "Auto (%s)", ps2cfg_name(a->ps2cfg_auto));
}

static int cfg_copy(App *a, const char *src, const char *dst)
{
    int n = cfg_read(a, src, g_cfg_a, (int)sizeof(g_cfg_a));
    if (n < 0) return -1;
    return a->host.write_file(dst, g_cfg_a, (uint32_t)n);
}

/* Before a PS2 ISO launches: put the chosen config next to it as
 * <iso>.CONFIG, or for Auto take Cover Flow Pro's copy away again. */
static void ps2cfg_apply(App *a, const char *iso, const char *lib_id, int type)
{
    char gid[16], cfg[COVER_PATH_MAX], bak[COVER_PATH_MAX], src[COVER_PATH_MAX];
    int n, mine;
    if (!ps2cfg_is_iso(iso) || !a->host.is_file || !a->host.read_at || !a->host.write_file || !a->host.remove_file) return;
    if (!ps2_disc_id(a, iso, lib_id, gid, sizeof(gid))) { log_printf("ps2 config: no ID for %s, left to webMAN", iso); return; }
    g_isfile_app = a;
    snprintf(cfg, sizeof(cfg), "%s.CONFIG", iso);
    snprintf(bak, sizeof(bak), "%s.CONFIG" PS2CFG_BACKUP_EXT, iso);
    if (type > 0 && !ps2cfg_find(type, gid, host_is_file, NULL, src, sizeof(src))) {
        log_printf("ps2 config: %s has no %s config any more, using Auto", gid, ps2cfg_name(type));
        type = PS2CFG_AUTO;
    }
    n = cfg_read(a, cfg, g_cfg_a, (int)sizeof(g_cfg_a));
    mine = settings_cfg_copy_has(&a->settings, sf_hash(cfg));
    if (type == PS2CFG_AUTO) {
        if (host_is_file(NULL, bak)) {                       /* the user's own file comes back */
            if (cfg_copy(a, bak, cfg) == 0) {
                a->host.remove_file(bak);
                settings_cfg_copy_remove(&a->settings, sf_hash(cfg));
                log_printf("ps2 config: %s restored", cfg);
            }
        } else if (n >= 0 && mine) {
            /* 0.7.5: only a copy Cover Flow Pro wrote itself is taken away */
            if (a->host.remove_file(cfg) == 0) log_printf("ps2 config: Auto, removed Cover Flow Pro's copy %s (webMAN picks)", cfg);
            settings_cfg_copy_remove(&a->settings, sf_hash(cfg));
        } else if (n >= 0) {
            log_printf("ps2 config: Auto, %s is not Cover Flow Pro's: left as it is", cfg);
        }
        app_save(a);
        return;
    }
    if (n >= 0 && !mine && !host_is_file(NULL, bak)) {
        /* a config that is not Cover Flow Pro's (the user's, the PS2 Config
         * app's, ManaGunZ's...): keep it aside, it comes back with Auto */
        if (a->host.write_file(bak, g_cfg_a, (uint32_t)n) != 0) {
            log_printf("ps2 config: can't keep %s aside, not changing it", cfg);
            return;
        }
        log_printf("ps2 config: your %s kept as %s", cfg, bak);
    }
    if (cfg_copy(a, src, cfg) == 0) {
        settings_cfg_copy_add(&a->settings, sf_hash(cfg));
        log_printf("ps2 config: %s -> %s", src, cfg);
    } else {
        log_printf("ps2 config: couldn't write %s", cfg);
    }
    app_save(a);
}

/* Flow Settings groups: ✖ on a group opens its page, ◯ comes back */
static void flow_enter_group(App *a, RowKind g)
{
    a->flow_top_row = a->row;
    a->flow_group = (int)g;
    a->nrows = menu_group_rows(g, a->rows, MENU_MAX_ROWS);
    a->row = 0;
    a->hdr_sel = HDR_NONE;
    spring_snap(&a->row_hl, 0.0f);
    spring_snap(&a->list_scroll, 0.0f);
    a->page_t = 0.0f; a->page_dir = 1;
    log_printf("panel: Flow Settings > %s", menu_label(g));
}

static void flow_leave_group(App *a)
{
    a->flow_group = -1;
    a->nrows = menu_rows(PANEL_FLOW, a->tab, a->rows, MENU_MAX_ROWS);
    a->row = sf_clampi(a->flow_top_row, 0, a->nrows - 1);
    a->hdr_sel = HDR_NONE;
    spring_snap(&a->row_hl, (float)a->row);
    spring_snap(&a->list_scroll, 0.0f);
    a->page_t = 0.0f; a->page_dir = -1;
    sound_play(SND_CLOSE);
}

static void launch(App *a);

/* ---- 1.5.0: About This Game: Wikipedia's summary, looked up on a thread
 * (search, then the page), kept as APP_DATA_DIR/about/<key>.txt ---- */
typedef struct {
    char title[TITLE_MAX], cache[COVER_PATH_MAX];
    int plat, state;
    CoverHttpFn http;
    void *http_ctx;
    const CoverIO *io;
    Details d;
    volatile int done;
} DetJob;

#define DET_BUF (512u * 1024u)
static int det_get(DetJob *j, const char *url0, char *buf, uint32_t *len)
{
    char url[DETAILS_URL_MAX], loc[DETAILS_URL_MAX];
    int st = 0, hops;
    sf_strlcpy(url, url0, sizeof(url));
    for (hops = 0; hops < 4; hops++) {
        loc[0] = '\0';
        st = j->http(j->http_ctx, url, (uint8_t *)buf, DET_BUF - 1, len, loc, sizeof(loc));
        if ((st == 301 || st == 302 || st == 303 || st == 307 || st == 308) && loc[0]) {
            if (loc[0] == '/') snprintf(url, sizeof(url), "https://en.wikipedia.org%s", loc);
            else sf_strlcpy(url, loc, sizeof(url));
            continue;
        }
        break;
    }
    if (st == 200) buf[*len] = '\0';
    return st;
}

static void det_run(void *arg)
{
    DetJob *j = (DetJob *)arg;
    char *buf = (char *)malloc(DET_BUF), url[DETAILS_URL_MAX], page[160];
    uint32_t len = 0;
    int n, st;
    j->state = DET_OFFLINE;
    if (!buf) goto out;
    n = j->io && j->io->read_at ? j->io->read_at(j->io->ctx, j->cache, 0, buf, DET_BUF - 1) : -1;
    if (n > 0 && details_parse_cache(buf, (size_t)n, &j->d) == 0) { j->state = DET_READY; goto out; }
    if (!j->http || details_search_url(j->title, j->plat, url, sizeof(url)) != 0) goto out;
    st = det_get(j, url, buf, &len);
    if (st != 200) { log_printf("about: search: %d", st); goto out; }
    if (details_pick(buf, len, page, sizeof(page)) != 0) { j->state = DET_NOTFOUND; goto out; }
    if (details_summary_url(page, url, sizeof(url)) != 0) { j->state = DET_NOTFOUND; goto out; }
    st = det_get(j, url, buf, &len);
    if (st != 200) { log_printf("about: %s: %d", page, st); j->state = st > 0 ? DET_NOTFOUND : DET_OFFLINE; goto out; }
    if (details_parse_summary(buf, len, &j->d) != 0) { log_printf("about: \"%s\" isn't about a game", page); j->state = DET_NOTFOUND; goto out; }
    j->state = DET_READY;
    if (j->io && j->io->write_file) {
        size_t m = details_format(&j->d, buf, DET_BUF);
        char dir[COVER_PATH_MAX];
        snprintf(dir, sizeof(dir), "%s/%s", APP_DATA_DIR, DETAILS_DIR_NAME);
        if (j->io->mkdir) j->io->mkdir(j->io->ctx, dir);
        j->io->write_file(j->io->ctx, j->cache, buf, (uint32_t)m, "", 0);
    }
    log_printf("about: \"%s\" <- Wikipedia \"%s\"", j->title, j->d.page);
out:
    free(buf);
    __sync_synchronize();
    j->done = 1;
}

static void details_start(App *a)
{
    const Game *g = a->panel_game >= 0 && a->panel_game < a->lib->tab[a->panel_tab].count ? &a->lib->tab[a->panel_tab].games[a->panel_game] : NULL;
    DetJob *j;
    if (!g) return;
    if (a->det_state == DET_READY && strcmp(a->det_key, a->panel_cfg.key) == 0) return;   /* shown already */
    if (a->det_job) {                                  /* one still running: let it finish on its own */
        if (((DetJob *)a->det_job)->done) free(a->det_job); else if (!a->det_orphan) a->det_orphan = a->det_job;
        a->det_job = NULL;
    }
    sf_strlcpy(a->det_key, a->panel_cfg.key, sizeof(a->det_key));
    memset(&a->det, 0, sizeof(a->det));
    if (!a->host.covers || !a->host.http_get || !a->host.run_async) { a->det_state = DET_OFFLINE; return; }
    j = (DetJob *)calloc(1, sizeof(DetJob));
    if (!j) { a->det_state = DET_OFFLINE; return; }
    sf_strlcpy(j->title, lib_title(a->lib, g), sizeof(j->title));
    snprintf(j->cache, sizeof(j->cache), "%s/%s/%s.txt", APP_DATA_DIR, DETAILS_DIR_NAME, a->panel_cfg.key);
    j->plat = app_game_plat(a->panel_tab, g);           /* the console it shows as (Ratchet & Clank in PS2: the PS2 game) */
    j->http = a->host.http_get; j->http_ctx = a->host.http_ctx;
    j->io = &a->host.covers->io;
    a->det_job = j;
    a->det_state = DET_LOADING;
    if (a->host.run_async(det_run, j) != 0) det_run(j);
}

static void details_poll(App *a)
{
    DetJob *j = (DetJob *)a->det_job;
    if (a->det_orphan && ((DetJob *)a->det_orphan)->done) { free(a->det_orphan); a->det_orphan = NULL; }
    if (!j || !j->done) return;
    __sync_synchronize();
    a->det_state = j->state;
    if (j->state == DET_READY) a->det = j->d;
    free(j);
    a->det_job = NULL;
}

static void apply_fx(App *a, RowKind k, int fx)
{
    char val[48];
    if (fx == MENU_FX_CHANGED || fx == MENU_FX_RESORT || fx == MENU_FX_XMB_TOP || fx == MENU_FX_HIDDEN || fx == MENU_FX_PS3_ONLY) sound_play(SND_CHANGE);
    else if (fx != MENU_FX_NONE && fx != MENU_FX_QUIT && fx != MENU_FX_RESCAN && fx != MENU_FX_POWEROFF) sound_play(SND_CONFIRM);
    switch (fx) {
    case MENU_FX_NONE: return;
    case MENU_FX_CHANGED:
        menu_value_text(k, a->panel_plat, &a->settings, &a->panel_cfg, val, sizeof(val));
        if (a->panel == PANEL_GAME) {
            if (settings_game_set(&a->settings, &a->panel_cfg) != 0)
                log_printf("settings: per-game table full, change not stored");
            log_printf("game setting: [%s] %s = %s", a->panel_cfg.key, menu_label(k), val);
        } else {
            log_printf("flow setting: %s = %s", menu_label(k), val);
        }
        app_save(a);
        break;
    case MENU_FX_RESORT:
        log_printf("flow setting: Ignore \"The\" = %s", a->settings.ignore_the ? "On" : "Off");
        sort_all(a, 1);
        a->info_tab = a->tab; a->info_idx = a->view[a->tab].sel;
        app_save(a);
        break;
    case MENU_FX_THEME:                            /* 1.6.0 */
        theme_apply(a);
        break;
    case MENU_FX_MUSIC_SRC:                        /* 1.6.0: a new playlist */
        log_printf("flow setting: Music = %s", settings_music_src_name(a->settings.music_src));
        scan_music(a);
        app_save(a);
        break;
    case MENU_FX_CONSOLES:
        log_printf("flow setting: Consoles = %s", a->settings.all_flow ? "All in One Flow" : a->settings.ps3_only ? "PS3 Only" : "Separate Tabs");
        consoles_changed(a);
        app_save(a);
        break;
    case MENU_FX_PS3_ONLY:
        log_printf("flow setting: PS3 Games Only = %s", a->settings.ps3_only ? "On" : "Off");
        if (a->settings.ps3_only && a->tab != PLAT_PS3) {   /* the cover flow slides over to PS3 */
            a->tab_prev = a->tab;
            a->tab = PLAT_PS3;
            a->tab_dir = 1;
            a->tab_anim = 0.0f;
            spring_set(&a->tab_hl, (float)app_bar_pos(a, app_bar_current(a)));
            a->letter_t = LETTER_TIME;
        }
        app_save(a);
        break;
    case MENU_FX_HIDDEN:
        log_printf("flow setting: Show Hidden Games = %s", a->settings.show_hidden ? "On" : "Off");
        sort_all(a, 1);
        a->info_tab = a->tab; a->info_idx = a->view[a->tab].sel;
        app_save(a);
        break;
    case MENU_FX_RESCAN:
        log_printf("action: rescan library");
        app_close_panel(a);              /* 0.9.2: it slides away while the cover flow fades (loading_update) */
        start_loading(a, 1);
        break;
    case MENU_FX_QUIT:
        app_request_exit(a, "Quit to XMB row");
        break;
    case MENU_FX_POWEROFF:      /* one press: no confirmation */
        app_save(a);
        if (a->host.power_off && a->host.power_off() == 0) {
            a->poweroff = 1;
            app_request_exit(a, "Power off PS3 row");
        } else {
            log_printf("power off: not available");
            app_show_toast(a, "Power off needs webMAN MOD running");
        }
        break;
    case MENU_FX_COVERS_STUB:          /* 0.9.2: Download Missing Covers (the card shows how it goes) */
        log_printf("panel: Download Missing Covers");
        download_start(a);
        a->about = 1; a->card = CARD_DOWNLOAD;
        break;
    case MENU_FX_XMB_TOP:
        log_printf("flow setting: Pin to top of XMB = %s", a->settings.xmb_top ? "On" : "Off");
        app_save(a);
        if (sync_xmb_priority(a) < 0) app_show_toast(a, "Couldn't update the XMB position (see log)");   /* only failures say anything */
        break;
    case MENU_FX_PS2CFG:        /* handled in panel_input (needs the direction) */
        break;
    case MENU_FX_GROUP:
        flow_enter_group(a, k);
        break;
    case MENU_FX_STORAGE:
        a->about = 1; a->card = CARD_STORAGE;
        log_printf("panel: Storage");
        break;
    case MENU_FX_ABOUT:
        a->about = 1; a->card = CARD_ABOUT;
        log_printf("panel: About " APP_NAME);
        break;
    case MENU_FX_CONTROLS:              /* 1.4.0 */
        a->about = 1; a->card = CARD_CONTROLS;
        a->ctl_row = 0;
        memcpy(a->ctl_before, a->ctl_map, CTL_COUNT);   /* 1.5.1: Undo goes back to this */
        a->ctl_confirm = 0;
        log_printf("panel: Controls");
        break;
    case MENU_FX_FILES:                 /* 1.4.0 */
        fm_open_root(&g_fm, a->host.fs_list, a->host.fs_ctx);
        a->about = 1; a->card = CARD_FILES;
        a->fm_confirm = 0;
        log_printf("panel: File Manager (%d drives)", g_fm.n);
        break;
    case MENU_FX_DETAILS:               /* 1.5.0: Game Settings > About This Game */
        details_start(a);
        a->about = 1; a->card = CARD_DETAILS;
        log_printf("panel: About This Game (%s)", a->panel_cfg.key);
        break;
    case MENU_FX_LAUNCH:                /* 1.4.0: Game Settings > Start Game */
        app_close_panel(a);
        launch(a);
        break;
    }
}

/* 1.4.0: Flow Settings > Controls: up / down a button, left / right its job */
static void controls_saved(App *a)
{
    ctl_format(a->ctl_map, a->settings.buttons);
    app_save(a);
}

/* 1.5.1: back to the mapping Controls opened with, and close it */
static void controls_undo(App *a, const char *why)
{
    memcpy(a->ctl_map, a->ctl_before, CTL_COUNT);
    controls_saved(a);
    a->ctl_confirm = 0;
    a->about = 0;
    sound_play(SND_CLOSE);
    app_show_toast(a, why);
    log_printf("controls: put back (buttons=%s)", a->settings.buttons);
}

static void controls_input(App *a)
{
    const Input *in = &a->input;
    int before = a->ctl_row;
    if (a->ctl_confirm) {                        /* 1.5.1: "Keep these controls?" */
        if (in->pressed & SFB_CROSS) {
            a->ctl_confirm = 0;
            a->about = 0;
            sound_play(SND_CONFIRM);
            app_show_toast(a, "New controls saved");
            log_printf("controls: kept (buttons=%s)", a->settings.buttons);
        } else if (in->pressed & SFB_CIRCLE) {
            controls_undo(a, "The controls were put back");
        }
        return;
    }
    if (in->pressed & SFB_CIRCLE) {
        if (memcmp(a->ctl_map, a->ctl_before, CTL_COUNT) != 0) {   /* changed: not without a yes */
            a->ctl_confirm = 1;
            a->ctl_confirm_t = CTL_CONFIRM_TIME;
            sound_play(SND_OPEN);
            return;
        }
        a->about = 0; sound_play(SND_CLOSE); return;
    }
    if (in->pressed & SFB_UP) a->ctl_row = sf_clampi(a->ctl_row - 1, 0, CTL_COUNT);
    if (in->pressed & SFB_DOWN) a->ctl_row = sf_clampi(a->ctl_row + 1, 0, CTL_COUNT);
    if (a->ctl_row != before) { sound_play(SND_MOVE); return; }
    if (a->ctl_row < CTL_COUNT) {
        int d = (in->pressed & SFB_LEFT) ? -1 : (in->pressed & SFB_RIGHT) ? 1 : 0;
        if (d) {
            int b = a->ctl_row, f = (a->ctl_map[b] + d + CTL_COUNT) % CTL_COUNT;
            ctl_assign(a->ctl_map, b, f);
            controls_saved(a);
            sound_play(SND_CHANGE);
            log_printf("controls: %s = %s (buttons=%s)", ctl_button_name(b), ctl_function_name(f), a->settings.buttons);
        }
    } else if (in->pressed & SFB_CROSS) {
        if (!ctl_is_default(a->ctl_map)) {
            ctl_defaults(a->ctl_map);
            controls_saved(a);
            log_printf("controls: back to the defaults");
        }
        sound_play(SND_CONFIRM);
    }
}

/* 1.4.0: System > File Manager */
static void files_install(App *a)
{
    char path[FM_PATH_MAX], enc[FM_PATH_MAX * 3], req[LAUNCH_CMD_MAX];
    const char *name;
    a->fm_confirm = 0;
    if (fm_selected_path(&g_fm, path, sizeof(path)) != 0) return;
    name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    if (!a->host.launch || launch_url_encode(path, enc, sizeof(enc)) != 0 ||
        snprintf(req, sizeof(req), "/wait.ps3?xmb;/install_ps3%s", enc) >= (int)sizeof(req)) {
        app_show_toast(a, "Installing needs webMAN MOD running");
        return;
    }
    log_printf("files: install %s", path);
    log_printf("launch: request %s", req);
    if (a->host.launch(req) != 0) { app_show_toast(a, "Installing needs webMAN MOD running"); return; }
    sound_play(SND_CONFIRM);
    snprintf(a->last_launch, sizeof(a->last_launch), "Installing %.140s", name);
    a->launched = 1;
    app_request_exit(a, "install a package");
}

static void files_input(App *a)
{
    const Input *in = &a->input;
    Fm *f = &g_fm;
    if (a->fm_confirm) {
        if (in->pressed & SFB_CROSS) files_install(a);
        else if (in->pressed & SFB_CIRCLE) { a->fm_confirm = 0; sound_play(SND_CLOSE); }
        return;
    }
    if (in->pressed & SFB_CIRCLE) {
        if (!fm_up(f, a->host.fs_list, a->host.fs_ctx)) a->about = 0;
        sound_play(SND_CLOSE);
        return;
    }
    if (f->n > 0) {
        int before = f->sel;
        if (in->fired & SFB_UP) f->sel--;
        if (in->fired & SFB_DOWN) f->sel++;
        if (in->pressed & SFB_L1) f->sel -= 8;
        if (in->pressed & SFB_R1) f->sel += 8;
        f->sel = sf_clampi(f->sel, 0, f->n - 1);
        if (f->sel != before) sound_play(SND_MOVE);
    }
    if ((in->pressed & SFB_CROSS) && f->n > 0) {
        if (fm_enter(f, a->host.fs_list, a->host.fs_ctx)) sound_play(SND_OPEN);
        else if (f->e[f->sel].kind == FM_K_PKG) { a->fm_confirm = 1; sound_play(SND_OPEN); }
    }
}

/* 1.4.0: the drawer's round Home (back to the XMB) and Power buttons */
static void header_input(App *a)
{
    const Input *in = &a->input;
    if ((in->pressed & SFB_LEFT) && a->hdr_sel == HDR_POWER) { a->hdr_sel = HDR_HOME; sound_play(SND_MOVE); }
    else if ((in->pressed & SFB_RIGHT) && a->hdr_sel == HDR_HOME) { a->hdr_sel = HDR_POWER; sound_play(SND_MOVE); }
    else if (in->pressed & SFB_DOWN) { a->hdr_sel = HDR_NONE; sound_play(SND_MOVE); }
    else if (in->pressed & SFB_CROSS) {
        if (a->hdr_sel == HDR_HOME) { log_printf("panel: Home button"); apply_fx(a, ROW_F_QUIT, MENU_FX_QUIT); }
        else apply_fx(a, ROW_F_POWEROFF, MENU_FX_POWEROFF);
    }
}

static void launch_disc(App *a, int disc);

/* 1.5.2: the room a row takes in the list, in rows (the Background row is
 * the carousel: taller) */
static float row_units(const App *a, int i)
{
    return i >= 0 && i < a->nrows && a->rows[i] == ROW_F_BACKGROUND ? PANEL_BG_ROW_UNITS : 1.0f;
}

/* 1.5.2: the first row the list shows: the chosen one and the rows above it
 * up to there fit with half a row to spare above the bottom edge (it counted
 * every row the same: under the tall Background row the chosen one sat on
 * the drawer's edge, half hidden); at the end, as many rows as fit */
static int list_first(const App *a, int vis)
{
    /* the last row may sit at the bottom: nothing comes after it */
    float cap = a->row >= a->nrows - 1 ? (float)vis : (float)vis - 0.5f, used = 0.0f;
    int first = (int)(a->list_scroll.target + 0.5f), i, last;
    if (a->row < first) first = a->row;
    for (i = first; i <= a->row; i++) used += row_units(a, i);
    while (first < a->row && used > cap) { used -= row_units(a, first); first++; }
    for (last = a->nrows, used = 0.0f; last > 0 && used + row_units(a, last - 1) <= (float)vis; last--) used += row_units(a, last - 1);
    if (first > last) first = last;              /* the end: no empty room under the last row */
    return first < 0 ? 0 : first;
}

static void panel_input(App *a)
{
    const Input *in = &a->input;
    RowKind k;
    int vis = app_panel_visible_rows(a), first;
    if (!a->panel_open || a->nrows <= 0) return;
    if (a->about) {                          /* the About card: only ◯ (back to Flow Settings) */
        if (a->card == CARD_CONTROLS) { controls_input(a); return; }
        if (a->card == CARD_FILES) { files_input(a); return; }
        if (in->pressed & SFB_CIRCLE) { a->about = 0; sound_play(SND_CLOSE); }
        return;
    }
    if (in->pressed & SFB_CIRCLE) {
        if (a->panel == PANEL_FLOW && a->flow_group >= 0) { flow_leave_group(a); return; }   /* back to the groups */
        app_close_panel(a);
        return;
    }
    if (a->panel == PANEL_FLOW && a->hdr_sel != HDR_NONE) { header_input(a); return; }   /* 1.4.0 */
    if (a->panel == PANEL_FLOW && a->row == 0 && (in->pressed & SFB_UP)) {          /* up from the first row: the buttons */
        a->hdr_sel = HDR_HOME;
        sound_play(SND_MOVE);
        return;
    }
    /* only ◯ goes back (START / ▲ don't close the panel they opened) */
    /* Settings menus: D-pad only (the stick is ignored), one step per press */
    {
        int before = a->row;
        if (in->pressed & SFB_UP) a->row = sf_clampi(a->row - 1, 0, a->nrows - 1);
        if (in->pressed & SFB_DOWN) a->row = sf_clampi(a->row + 1, 0, a->nrows - 1);
        if (a->row != before) sound_play(SND_MOVE);
    }
    k = a->rows[a->row];
    if (a->panel == PANEL_DISC) {
        if (in->pressed & SFB_CROSS) { launch_disc(a, a->row); app_close_panel(a); }
    } else if (a->panel == PANEL_PKGI) {         /* 1.6.5 */
        if (in->pressed & SFB_CROSS) { int i = a->row; app_close_panel(a); launch_pkgi_at(a, i); }
    } else {
        /* 0.8.2: values change with <- / -> only; X opens a group or runs an action */
        if (k == ROW_G_PS2CFG) {
            if (in->pressed & SFB_LEFT) ps2cfg_cycle(a, -1);
            if (in->pressed & SFB_RIGHT) ps2cfg_cycle(a, +1);
        } else if (k == ROW_F_BACKGROUND) {
            if (in->pressed & SFB_LEFT) background_cycle(a, -1);
            if (in->pressed & SFB_RIGHT) background_cycle(a, +1);
        } else if (!menu_is_action(k)) {
            if (in->pressed & SFB_LEFT) apply_fx(a, k, menu_change(k, a->panel_plat, -1, &a->settings, &a->panel_cfg));
            if (in->pressed & SFB_RIGHT) apply_fx(a, k, menu_change(k, a->panel_plat, +1, &a->settings, &a->panel_cfg));
        } else if (in->pressed & SFB_CROSS) {
            apply_fx(a, k, menu_change(k, a->panel_plat, 0, &a->settings, &a->panel_cfg));
        }
    }
    if (a->mode != MODE_FLOW) return;      /* rescan switched modes */
    spring_set(&a->row_hl, (float)a->row);
    first = list_first(a, vis);                  /* 1.5.2 */
    spring_set(&a->list_scroll, (float)first);
}

/* ------------------------------------------------------------------ */
/* Cover flow                                                          */

/* disc < 0: a single-disc game. Sends the webMAN request (launch.h) and
 * exits to the XMB, where webMAN mounts the game and starts it. */
/* 1.2.5: fb.xml in and out (64 KB each: webMAN's is under 1 KB) */
static char g_fb_in[XMB_FB_MAX], g_fb_out[XMB_FB_MAX + 1024];
#define XMB_FB_BACKUP APP_DATA_DIR "/fb_backup.xml"

static int read_fb(App *a)
{
    int n;
    if (!a->host.read_at) return -1;
    n = a->host.read_at(a->host.fs_ctx, XMB_FB_PATH, 0, g_fb_in, sizeof(g_fb_in) - 1);
    if (n <= 0 || n >= (int)sizeof(g_fb_in) - 1) return -1;
    g_fb_in[n] = '\0';
    return n;
}

/* the folder from the last Classic started here comes out again */
void app_xmb_folder_cleanup(App *a)
{
    int n = read_fb(a), m;
    if (n < 0 || !a->host.write_file) return;
    m = launch_xmb_strip(g_fb_in, (size_t)n, g_fb_out, sizeof(g_fb_out));
    if (m < 0 || m == n) return;
    if (a->host.write_file(XMB_FB_PATH, g_fb_out, (uint32_t)m) == 0)
        log_printf("xmb: took the " APP_NAME " folder out of webMAN's XMB menu");
    else
        log_printf("xmb: could not update %s", XMB_FB_PATH);
}

/* 1.3.0: any installed title by its ID (Classics, PKGi) through the XMB folder */
/* 1.5.0: a game started: first among the recent ones (Favorites) */
static void note_played(App *a, const Game *g)
{
    settings_recent_push(&a->settings, lib_key(a->lib, g));
    app_save(a);
}

static void launch_classic_xmb(App *a, const Game *g, const char *name)
{
    launch_xmb_id(a, lib_id(a->lib, g), name);
    if (a->launched) note_played(a, g);
}

static void launch_xmb_id(App *a, const char *id, const char *name)
{
    char cmd[LAUNCH_CMD_MAX];
    int n, m;
    if (!a->host.launch || !a->host.write_file) { app_show_toast(a, "Launching needs webMAN MOD running"); return; }
    n = read_fb(a);
    if (n < 0) {
        log_printf("launch: classic \"%s\": %s not readable (webMAN MOD not installed?)", name, XMB_FB_PATH);
        app_show_toast(a, "Start this Classic from the XMB (webMAN's menu not found)");
        return;
    }
    m = launch_xmb_add(g_fb_in, (size_t)n, id, g_fb_out, sizeof(g_fb_out));
    if (m < 0 || launch_build_xmb_folder(cmd, sizeof(cmd)) != 0) {
        log_printf("launch: classic \"%s\" [%s]: can't add the XMB folder (not webMAN's fb.xml, or no title ID)", name, id);
        app_show_toast(a, "Start this Classic from the XMB");
        return;
    }
    a->host.write_file(XMB_FB_BACKUP, g_fb_in, (uint32_t)n);       /* in case anything goes wrong */
    if (a->host.write_file(XMB_FB_PATH, g_fb_out, (uint32_t)m) != 0) {
        log_printf("launch: could not write %s", XMB_FB_PATH);
        a->host.write_file(XMB_FB_PATH, g_fb_in, (uint32_t)n);
        app_show_toast(a, "Start this Classic from the XMB");
        return;
    }
    log_printf("launch: \"%s\" [%s] through the XMB folder", name, id);
    log_printf("launch: request %s", cmd);
    if (a->host.launch(cmd) != 0) {
        a->host.write_file(XMB_FB_PATH, g_fb_in, (uint32_t)n);       /* put webMAN's menu back */
        app_show_toast(a, "Launching needs webMAN MOD running");
        return;
    }
    sound_play(SND_CONFIRM);
    sf_strlcpy(a->last_launch, name, sizeof(a->last_launch));
    a->launched = 1;
    app_request_exit(a, "launch");
}

/* 1.6.6: can Cover Flow Pro mount this game itself (no webMAN)? For now: a
 * PS3 disc image (.iso, or .iso.0 and its parts) on the internal drive or a
 * USB drive. Not NTFS drives (webMAN's index), PS2 images (HEN can't run
 * them: they need to be PS2 Classics), PS1 images, folder games (yet). */
static int own_mount_ok(const App *a, const LaunchReq *req)
{
    const char *p = req->path;
    if (!a->host.own_mount || !p || req->installed || req->plat != PLAT_PS3) return 0;
    if (strstr(p, ".ntfs[") || (strncmp(p, "/dev_hdd0/", 10) != 0 && strncmp(p, "/dev_usb", 8) != 0)) return 0;
    return sf_ends_with_i(p, ".iso") || sf_ends_with_i(p, ".iso.0");
}

static void launch_own(App *a, const Game *g, const LaunchReq *req, const char *name)
{
    int rc;
    if (!own_mount_ok(a, req)) {
        log_printf("launch: %s \"%s\": Cover Flow Pro can't mount this kind of game itself yet", k_plat_name[req->plat], name);
        app_show_toast(a, req->plat == PLAT_PS3 ? "This game needs webMAN MOD for now (Cover Flow Pro mounts PS3 ISOs)"
                                                 : "PS1 and PS2 games need webMAN MOD for now");
        return;
    }
    log_printf("launch: %s \"%s\": mounted by Cover Flow Pro (no webMAN); press X on the disc in the XMB", k_plat_name[req->plat], name);
    rc = a->host.own_mount(req->plat, req->path);
    if (rc != 0) {
        log_printf("launch: mount failed (%d)", rc);
        app_show_toast(a, "Couldn't mount this game (see the log)");
        return;
    }
    sound_play(SND_CONFIRM);
    sf_strlcpy(a->last_launch, name, sizeof(a->last_launch));
    a->launched = 1;
    note_played(a, g);
    app_request_exit(a, "launch (mounted: the disc is in the XMB)");
}

static void launch_disc(App *a, int disc)
{
    const Game *g = app_selected_game(a, a->tab);
    const Disc *d;
    GameCfg c;
    LaunchReq req;
    WmConfig wm;
    char name[TITLE_MAX + 16], cmd[LAUNCH_CMD_MAX];
    const char *path;
    if (!g) return;
    if (g->flags & GAME_DEMO) { app_show_toast(a, "Demo game: add your games to launch them"); return; }
    d = lib_game_disc(a->lib, g, disc);
    path = d ? lib_str(a->lib, d->path) : lib_path(a->lib, g);
    if (d) {
        char dn[TITLE_MAX];
        lib_disc_name(a->lib, d, disc, dn, sizeof(dn));
        snprintf(name, sizeof(name), "%s (%s)", lib_title(a->lib, g), dn);
    }
    else sf_strlcpy(name, lib_title(a->lib, g), sizeof(name));
    c = settings_game_get(&a->settings, lib_key(a->lib, g));   /* one set of settings for all discs */
    memset(&req, 0, sizeof(req));
    req.plat = app_game_kind(g);                     /* 1.2: its console, also in All Consoles; 1.4.1: whatever its Category */
    req.path = path;
    req.autoplay = settings_autoplay_effective(&a->settings, &c);
    req.offline = req.plat != PLAT_PS1 && settings_offline_effective(&a->settings, &c);
    req.emulator = c.emulator;
    req.installed = (g->flags & GAME_PKG) != 0;      /* 1.2: webMAN launches it from /dev_hdd0/game */
    if (req.installed) { req.emulator = 0; if (req.plat != PLAT_PS3) req.offline = 0; }
    if (req.installed) {
        /* 1.2.5: an installed PS1 / PS2 Classic starts from the XMB, through a
         * one-game folder in webMAN's XMB menu (launch.h).
         * 1.3.0: installed PS3 games too. webMAN's /play.ps3?<ID> needs HEN's
         * app_home icon on the XMB; without it webMAN presses ✖ on whatever is
         * selected, which is Cover Flow Pro itself: it just started again
         * (seen on HEN 3.5.0 / 4.93). The folder works either way. */
        launch_classic_xmb(a, g, name);
        return;
    }
    if (a->settings.launcher == LAUNCHER_OWN) { launch_own(a, g, &req, name); return; }   /* 1.6.6 */
    memset(&wm, 0, sizeof(wm));
    if (a->host.read_wm_config) a->host.read_wm_config(&wm);
    if (launch_build(&req, &wm, cmd, sizeof(cmd)) != 0) {
        log_printf("launch: can't build the request for \"%s\"", path);
        app_show_toast(a, "Can't launch this game (path too long?)");
        return;
    }
    log_printf("launch: %s \"%s\" autoplay=%s offline=%d emulator=%d webMAN config=%s",
               k_plat_name[req.plat], name, req.autoplay ? "on" : "off", req.offline, req.emulator,
               wm.valid ? (wm.autoplay ? "read (its Auto-play is on)" : "read") : "not found");
    log_printf("launch: request %s", cmd);
    if (req.plat == PLAT_PS2 && a->host.launch && !req.installed)
        ps2cfg_apply(a, path, lib_str(a->lib, d ? d->id : g->id), c.ps2cfg);
    if (!a->host.launch || a->host.launch(cmd) != 0) {
        if (a->settings.launcher == LAUNCHER_AUTO && own_mount_ok(a, &req)) {   /* 1.6.6: no webMAN: mount it ourselves */
            log_printf("launch: webMAN MOD didn't answer");
            launch_own(a, g, &req, name);
            return;
        }
        app_show_toast(a, "Launching needs webMAN MOD running");
        return;
    }
    sound_play(SND_CONFIRM);
    sf_strlcpy(a->last_launch, name, sizeof(a->last_launch));   /* no pop-up on launch */
    a->launched = 1;
    note_played(a, g);                               /* 1.5.0 */
    app_request_exit(a, "launch");
}

static void launch(App *a)
{
    const Game *g = app_selected_game(a, a->tab);
    if (!g) return;
    if (g->ndisc > 1) app_open_panel(a, PANEL_DISC);   /* choose which disc */
    else launch_disc(a, -1);
}

/* 1.2: the Consoles setting changed: slide to the tab it wants. Into All
 * Consoles with the game that was selected; back out to that game's console. */
static void consoles_changed(App *a)
{
    const Game *g = app_selected_game(a, a->tab);
    char key[SET_KEY_MAX] = "";
    int to, idx;
    if (g) sf_strlcpy(key, lib_key(a->lib, g), sizeof(key));
    if (a->settings.all_flow) to = TAB_ALL;
    else if (a->settings.ps3_only) to = PLAT_PS3;
    else to = a->tab >= TAB_ALL ? app_game_plat(a->tab, g) : a->tab;
    if (to != PLAT_PS3 && to < PLAT_COUNT && a->lib->tab[to].count == 0) to = PLAT_PS3;   /* 1.3.0 */
    if (to == a->tab) { spring_set(&a->tab_hl, (float)app_bar_pos(a, app_bar_current(a))); return; }
    if (key[0] && (idx = lib_find_key(a->lib, to, key)) >= 0) app_select(a, to, idx, 0);
    a->tab_prev = a->tab;
    a->tab = to;
    a->tab_dir = to > a->tab_prev ? 1 : -1;
    a->tab_anim = 0.0f;
    spring_set(&a->tab_hl, (float)app_bar_pos(a, app_bar_current(a)));
    a->letter_t = LETTER_TIME;
    a->info_tab = a->tab; a->info_idx = a->view[a->tab].sel;
}

static void switch_tab(App *a, int dir) { app_switch_tab(a, dir); }   /* 1.3.0: through the tab bar */

/* 1.3.0: the PKGi tab */
static void pkgi_input(App *a)
{
    const Input *in = &a->input;
    if (in->pressed & SFB_L1) { app_switch_tab(a, -1); return; }
    if (in->pressed & SFB_R1) { app_switch_tab(a, +1); return; }
    if (in->pressed & SFB_CROSS) launch_pkgi(a);
    if (in->pressed & (SFB_START | SFB_TRIANGLE)) app_open_panel(a, PANEL_FLOW);   /* 1.4.0: △ too */
    if (in->pressed & SFB_SELECT) music_skip(a);
}

/* 1.3.0: a picture from the Web tab became a background */
static void set_web_background(App *a, const char *name)
{
    scan_backgrounds(a);
    if (bg_index(a, name) < 0) { app_show_toast(a, "The picture was saved but isn't in the list (too many backgrounds?)"); return; }
    a->settings.background = BG_CUSTOM;
    sf_strlcpy(a->settings.bg_image, name, sizeof(a->settings.bg_image));
    sync_bg_image(a);
    log_printf("flow setting: Background = Picture: %s (from the Web tab)", name);
    app_save(a);
    sound_play(SND_CONFIRM);
    a->bg_pend = 0;
    a->bg_pick = bg_current_choice(a);
    app_show_toast(a, "New background set (Settings > Flow Settings > Background)");
}

/* 1.4.1: a saved site in the PS3's own web browser (pages that need it: their
 * scripts, downloads). Cover Flow Pro closes; webMAN opens the browser at the
 * address once the XMB is back. */
static void open_ps3_browser(App *a, const char *url)
{
    char req[LAUNCH_CMD_MAX], enc[WEB_URL_MAX * 3], host[96];
    size_t o = 0;
    const char *p;
    for (p = url; *p && o + 4 < sizeof(enc); p++) {      /* spaces as %20; nothing that ends a request */
        unsigned char c = (unsigned char)*p;
        if (c <= 0x20 || c == ';' || c == '#' || c >= 0x7F) { snprintf(enc + o, sizeof(enc) - o, "%%%02X", c); o += 3; }
        else enc[o++] = (char)c;
    }
    enc[o] = '\0';
    if (!a->host.launch || *p || snprintf(req, sizeof(req), "/wait.ps3?xmb;/browser.ps3?%s", enc) >= (int)sizeof(req)) {
        app_show_toast(a, "Opening the PS3's browser needs webMAN MOD running");
        return;
    }
    log_printf("web: open %s in the PS3's browser", url);
    log_printf("launch: request %s", req);
    if (a->host.launch(req) != 0) { app_show_toast(a, "Opening the PS3's browser needs webMAN MOD running"); return; }
    sound_play(SND_CONFIRM);
    web_url_host(url, host, sizeof(host));
    snprintf(a->last_launch, sizeof(a->last_launch), "%.90s in the PS3's browser", host);
    a->launched = 1;
    app_request_exit(a, "the PS3's browser");
}

static void web_event(App *a, int ev, const char *arg)
{
    switch (ev) {
    case WEB_EV_TAB: app_switch_tab(a, atoi(arg) < 0 ? -1 : 1); break;
    case WEB_EV_SETTINGS: app_open_panel(a, PANEL_FLOW); break;
    case WEB_EV_SET_BG: set_web_background(a, arg); break;
    case WEB_EV_TOAST: app_show_toast(a, arg); break;
    case WEB_EV_BROWSER: open_ps3_browser(a, arg); break;
    default: break;
    }
}

static void show_letter(App *a, int idx)
{
    const Game *g = &a->lib->tab[a->tab].games[idx];
    int still = a->letter_t < LETTER_TIME && a->letter[0];   /* jumping again while it shows: glide from there */
    a->letter_prev_bucket = still ? a->letter_bucket : g->bucket;
    a->letter_bucket = g->bucket;
    a->letter[0] = title_bucket_char(g->bucket);
    a->letter[1] = '\0';
    a->letter_t = 0.0f;
    if (!still) a->letter_in = 0.0f;
}

/* 0.8.4: holding the left stick scrolls the row continuously instead of in
 * steps (steps at ~28/s landed 2 or 3 frames apart and looked choppy). The
 * first push is one game; after REPEAT_DELAY the row glides, speeding up
 * from 1/REPEAT_SLOW to 1/REPEAT_FAST games a second over REPEAT_ACCEL;
 * the selection is the game in the middle; on release the row eases onto
 * the nearest game, keeping its speed for a smooth stop. */
static void stick_glide(App *a, TabView *v, const GameList *gl, const Input *in)
{
    int dir = (in->held & SFB_STICK_RIGHT) ? 1 : (in->held & SFB_STICK_LEFT) ? -1 : 0;
    float dt = a->input_dt, speed, k;
    if (dir == 0 || (v->glide && dir != v->glide) || a->display) {
        if (v->glide) {
            /* let go: coast to a stop on a game. A critically damped spring
             * started at speed v0 doesn't overshoot when its target is at
             * least v0 / omega ahead: stop on the first game past that. */
            float spd = v->scroll.v, ahead = v->glide_pos + spd / SPRING_OMEGA_300MS;
            int stop = sf_clampi(spd >= 0.0f ? (int)ceilf(ahead - 0.001f) : (int)floorf(ahead + 0.001f), 0, gl->count - 1);
            v->glide = 0;
            if (stop != v->sel) { v->sel = stop; sound_play(SND_MOVE); }
            v->step_rate = 0.0f;
            v->step_t = 0.0;
            spring_set(&v->scroll, (float)v->sel);
            v->scroll.omega = SPRING_OMEGA_300MS;
            v->scroll.v = spd;
        }
        v->glide_hold = 0.0f;
        if (dir == 0) return;
    }
    if (in->pressed & (SFB_STICK_LEFT | SFB_STICK_RIGHT)) { v->glide_hold = 0.0f; return; }   /* the first push: one game */
    v->glide_hold += dt;
    if (v->glide_hold < REPEAT_DELAY) return;
    k = sf_clampf((v->glide_hold - REPEAT_DELAY) / REPEAT_ACCEL, 0.0f, 1.0f);
    speed = sf_minf(1.0f / (REPEAT_SLOW + (REPEAT_FAST - REPEAT_SLOW) * k), GLIDE_MAX_SPEED);
    if (!v->glide) { v->glide = dir; v->glide_pos = v->scroll.x; }
    {   /* 0.8.6: brake into the end of the list instead of stopping dead
         * there; the row's real speed (not the stick's) drives step_rate,
         * so the flat row grows back as it slows and once it has stopped */
        float left = dir > 0 ? (float)(gl->count - 1) - v->glide_pos : v->glide_pos;
        speed = sf_minf(speed, GLIDE_BRAKE * sf_maxf(left, 0.0f) + GLIDE_BRAKE_MIN);
        if (left <= speed * dt) speed = left > 0.0f ? left / dt : 0.0f;
    }
    v->glide_pos = sf_clampf(v->glide_pos + (float)dir * speed * dt, 0.0f, (float)(gl->count - 1));
    {
        int now = sf_clampi((int)floorf(v->glide_pos + 0.5f), 0, gl->count - 1);
        if (now != v->sel) { v->sel = now; sound_play(SND_MOVE); }
    }
    /* the row is at the glide position, moving at its speed */
    v->scroll.x = v->scroll.target = v->glide_pos;
    v->scroll.v = (float)dir * speed;
    v->step_t = a->time;
    v->step_rate = speed;
}

/* 1.5.0: Search: the system keyboard, then the games whose names hold every
 * word typed, in a tab of their own (a magnifier and the words) before the
 * star; empty words take the tab away */
static void search_open(App *a)
{
    if (!a->host.osk_open) { app_show_toast(a, "The keyboard isn't available here"); return; }
    if (a->host.osk_open("Search your games", a->search_q) == 0) { a->osk_search = 1; sound_play(SND_OPEN); }
    else app_show_toast(a, "The keyboard couldn't open");
}

static void search_done(App *a, const char *text)
{
    char q[64], msg[112];
    int n;
    sf_strlcpy(q, text, sizeof(q));
    {
        char *p = q, *e;
        while (*p == ' ') p++;
        memmove(q, p, strlen(p) + 1);
        e = q + strlen(q);
        while (e > q && e[-1] == ' ') *--e = '\0';
    }
    if (!q[0]) {                                     /* nothing typed: no Search tab */
        if (a->search_q[0]) {
            a->search_q[0] = '\0';
            lib_clear_tab(a->lib, TAB_SEARCH);
            if (a->tab == TAB_SEARCH) go_to_item(a, BAR_FAV, -1);
            spring_snap(&a->tab_hl, (float)app_bar_pos(a, app_bar_current(a)));
            log_printf("search: cleared");
        }
        return;
    }
    {
        char old[64];
        sf_strlcpy(old, a->search_q, sizeof(old));
        sf_strlcpy(a->search_q, q, sizeof(a->search_q));
        n = lib_build_ranked(a->lib, TAB_SEARCH, rank_search, a, a->settings.ignore_the);
        log_printf("search: \"%s\": %d game%s", q, n, n == 1 ? "" : "s");
        if (n == 0) {
            snprintf(msg, sizeof(msg), "No games match \"%.40s\"", q);
            app_show_toast(a, msg);
            sf_strlcpy(a->search_q, old, sizeof(a->search_q));     /* the last results stay */
            if (old[0]) lib_build_ranked(a->lib, TAB_SEARCH, rank_search, a, a->settings.ignore_the);
            return;
        }
    }
    drop_covers(a);
    app_select(a, TAB_SEARCH, 0, 0);
    spring_snap(&a->view[TAB_SEARCH].scroll, 0.0f);
    if (a->tab != TAB_SEARCH || a->sect != SECT_GAMES) go_to_item(a, BAR_SEARCH, -1);
    spring_snap(&a->tab_hl, (float)app_bar_pos(a, BAR_SEARCH));
    snprintf(msg, sizeof(msg), "%d game%s found", n, n == 1 ? "" : "s");
    app_show_toast(a, msg);
}

static void search_poll(App *a)
{
    char text[96];
    int r;
    if (!a->osk_search || !a->host.osk_poll) return;
    r = a->host.osk_poll(text, sizeof(text));
    if (r == 0) return;
    a->osk_search = 0;
    if (r > 0) search_done(a, text);
    else sound_play(SND_CLOSE);
}

static void flow_input(App *a)
{
    const Input *in = &a->input;
    const GameList *gl = &a->lib->tab[a->tab];
    TabView *v = &a->view[a->tab];
    if (a->display) {
        /* display mode: only Launch, Game Settings and Back (◯ in Game
         * Settings comes back here) */
        if (in->pressed & SFB_CIRCLE) { a->display = 0; sound_play(SND_CLOSE); return; }
        if ((in->pressed & SFB_CROSS) && gl->count > 0) launch(a);
        else if ((in->pressed & SFB_TRIANGLE) && gl->count > 0) app_open_panel(a, PANEL_GAME);
        return;
    }
    /* 1.4.0: □ Game Settings (it shows the game big, with Start Game first:
     * what the display mode was), △ and START Flow Settings */
    if ((in->pressed & SFB_SQUARE) && gl->count > 0) { app_open_panel(a, PANEL_GAME); return; }
    if (in->pressed & SFB_TRIANGLE) { app_open_panel(a, PANEL_FLOW); return; }
    if (in->pressed & SFB_START) { search_open(a); return; }       /* 1.5.0: START = Search */
    if (in->pressed & SFB_L1) { switch_tab(a, -1); return; }
    if (in->pressed & SFB_R1) { switch_tab(a, +1); return; }
    if (gl->count > 0) {
        /* D-pad: one game per press, holding does not repeat.
         * Left stick: holding scrolls with accelerating repeat (as before).
         * Menus repeat for both. */
        {
            uint32_t go_l = (in->pressed & SFB_LEFT) | (in->pressed & SFB_STICK_LEFT);
            uint32_t go_r = (in->pressed & SFB_RIGHT) | (in->pressed & SFB_STICK_RIGHT);
            if (go_l && v->sel > 0) { app_select(a, a->tab, v->sel - 1, 1); sound_play(SND_MOVE); }
            if (go_r && v->sel < gl->count - 1) { app_select(a, a->tab, v->sel + 1, 1); sound_play(SND_MOVE); }
        }
        stick_glide(a, v, gl, in);
        if (in->pressed & SFB_L2) {
            int to = lib_letter_prev(gl, v->sel);
            if (to != v->sel) { app_select(a, a->tab, to, 1); show_letter(a, v->sel); sound_play(SND_TAB); }
        }
        if (in->pressed & SFB_R2) {
            int to = lib_letter_next(gl, v->sel);
            if (to != v->sel) { app_select(a, a->tab, to, 1); show_letter(a, v->sel); sound_play(SND_TAB); }
        }
        if (in->pressed & SFB_CROSS) launch(a);
    }
    if (in->pressed & SFB_SELECT) music_skip(a);
}

static void animate(App *a, float dt)
{
    int t;
    for (t = 0; t < TAB_COUNT; t++) {
        TabView *v = &a->view[t];
        /* a critically damped spring trails a steady scroll by 2 * rate / omega */
        float rate = (a->time - v->step_t < FLOW_STEP_WINDOW) ? v->step_rate : 0.0f;
        {   /* fast gliding: the row goes flat (every case one size); it comes back as it slows */
            float want = v->glide ? sf_clampf((v->step_rate - GLIDE_FLAT_FROM) / (GLIDE_FLAT_FULL - GLIDE_FLAT_FROM), 0.0f, 1.0f) : 0.0f;
            anim_approach(&v->flat, want, want > v->flat ? 2.5f : 2.0f, dt);
        }
        if (v->glide) continue;          /* the stick moves the row itself (stick_glide) */
        v->scroll.omega = sf_clampf(2.0f * rate / FLOW_MAX_LAG, SPRING_OMEGA_300MS, FLOW_OMEGA_MAX);
        spring_update(&v->scroll, dt);
    }
    anim_approach(&a->tab_anim, 1.0f, 1.0f / TAB_ANIM_TIME, dt);
    anim_approach(&a->sect_anim, 1.0f, 1.0f / SECT_ANIM_TIME, dt);
    spring_update(&a->tab_hl, dt);
    spring_update(&a->row_hl, dt);
    spring_update(&a->list_scroll, dt);
    spring_update(&a->title_w, dt);
    anim_approach(&a->intro, 1.0f, 1.0f / INTRO_TIME, dt);
    anim_approach(&a->panel_anim, a->panel_open ? 1.0f : 0.0f, 1.0f / PANEL_ANIM_TIME, dt);
    anim_approach(&a->display_t, a->display ? 1.0f : 0.0f, 1.0f / DISPLAY_TIME, dt);
    if (!a->panel_open) a->about = 0;
    anim_approach(&a->about_t, a->about ? 1.0f : 0.0f, 1.0f / ABOUT_TIME, dt);
    anim_approach(&a->hide_t, a->settings.hide_ui ? 1.0f : 0.0f, 1.0f / HIDE_UI_TIME, dt);
    if (a->page_t < 5.0f) a->page_t += dt;
    if (!a->panel_open && a->panel_anim <= 0.0f) a->panel = PANEL_NONE;
    if (a->letter_t < LETTER_TIME) a->letter_t += dt;
    if (a->letter_in < 1.0f) a->letter_in += dt;
    if (a->toast_t < TOAST_TIME) a->toast_t += dt;
    if (a->music_card_t < a->music_card_len) a->music_card_t += dt;
    a->flow_t += dt;
    if (a->music_swap_t < 1.0f) a->music_swap_t = sf_minf(1.0f, a->music_swap_t + dt / MUSIC_SWAP_TIME);
    /* title/chips cross-fade on selection change */
    {
        int cur = a->view[a->tab].sel;
        if (cur != a->info_idx || a->tab != a->info_tab) {
            a->prev_tab = a->info_tab; a->prev_idx = a->info_idx;
            a->info_tab = a->tab; a->info_idx = cur;
            a->info_t = 0.0f;
        }
        anim_approach(&a->info_t, 1.0f, 1.0f / XFADE_TIME, dt);
    }
    if (a->host.covers) {
        if (!a->host.covers->on_spine) {          /* 1.5.3: a loader given later (the preview) */
            a->host.covers->on_spine = cover_spine;
            if (!a->host.covers->on_result) { a->host.covers->on_result = cover_result; a->host.covers->on_result_user = a; }
        }
        cover_set_focus(a->host.covers, a->tab, a->view[a->tab].sel);
        cover_poll(a->host.covers, &a->covers);
    }
    {
        int pt;
        for (pt = 0; pt < TAB_COUNT; pt++)        /* 1.2: All Consoles keeps no other tab's covers, and isn't kept */
            cc_set_side(&a->covers, pt, a->view[pt].sel, (a->tab >= TAB_ALL || pt >= TAB_ALL) ? 0 : a->lib->tab[pt].count);
    }
    cc_set_window(&a->covers, a->settings.flow_style == FLOW_STYLE_TILTED ? CC_TILTED_WINDOW : CC_MAIN_WINDOW);   /* 1.6.7 */
    cc_update(&a->covers, a->tab, a->view[a->tab].sel, a->lib->tab[a->tab].count);
}

void app_update(App *a, uint32_t held, float dt)
{
    int main_ctx;
    if (dt < 0.0f) dt = 0.0f;
    if (dt > 0.1f) dt = 0.1f;
    a->time += dt;
    log_set_time(a->time);
    {   /* 1.4.0: Flow Settings > Controls. 1.5.1: in the cover flow (and the
         * PKGi and Web tabs' own pages) only: menus, cards and the keyboard
         * always have ✖ select and ◯ back, so a mapping can't lock anyone out
         * of Settings. A button held while that changes counts for nothing
         * until it is let go (else it would press again as another button). */
        int flow = a->mode == MODE_FLOW && a->panel == PANEL_NONE && !a->about && !a->osk_search &&
                   (a->sect != SECT_WEB || web_at_home());
        if (flow != a->ctl_flow) { a->ctl_mute = held & ctl_mask(); a->ctl_flow = flow; }
        a->ctl_mute &= held;
        held &= ~a->ctl_mute;
        if (flow) held = ctl_apply(a->ctl_map, held);
    }
    if (a->ctl_confirm && (a->ctl_confirm_t -= dt) <= 0.0f) controls_undo(a, "No answer: the controls were put back");

    /* sleep / wake */
    if (held) a->idle_t = 0.0f; else a->idle_t += dt;
    if (a->asleep && held) {
        a->asleep = 0;
        a->wake_block = 1;
        log_printf("wake (button pressed)");
    }
    if (a->wake_block) {
        if (held) held = 0; else a->wake_block = 0;
    }
    if (!a->asleep && a->mode == MODE_FLOW && !a->exiting && a->settings.sleep_min > 0 &&
        a->idle_t >= (float)a->settings.sleep_min * 60.0f) {
        a->asleep = 1;
        log_printf("sleep (no input for %d min)", a->settings.sleep_min);
    }
    anim_approach(&a->sleep_t, a->asleep ? 1.0f : 0.0f, 1.0f / (a->asleep ? SLEEP_FADE_TIME : WAKE_FADE_TIME), dt);

    input_update(&a->input, held, dt);
    a->input_dt = dt;
    music_tick(a);
    sizes_poll(a);
    download_poll(a);
    search_poll(a);                               /* 1.5.0 */
    details_poll(a);
    {   /* 1.4.2: Rescan's cover download: its bar fades in, fills, fades out */
        int on = a->dl != NULL && a->dl_quiet == 1;
        float frac = on && a->dl_bar_n > 0 ? (float)a->dl_bar_pos / (float)a->dl_bar_n : 1.0f;
        anim_approach(&a->dl_bar, on ? 1.0f : 0.0f, 1.0f / 0.35f, dt);
        a->dl_frac += (frac - a->dl_frac) * sf_minf(1.0f, dt * 5.0f);
    }
    if (a->host.web && a->mode == MODE_FLOW) {           /* 1.3.0: the Web tab's downloads and keyboard */
        char arg[200];
        int ev = web_update(a->time, dt, arg, sizeof(arg));
        if (ev) web_event(a, ev, arg);
    }

    if (a->exiting) {
        anim_approach(&a->exit_fade, 1.0f, 1.0f / EXIT_FADE_TIME, dt);
        if (a->mode == MODE_FLOW) animate(a, dt);
        if (a->exit_fade >= 1.0f && !a->quit) { a->quit = 1; log_printf("exit: fade complete, leaving main loop"); }
        return;
    }
    sound_set_enabled(a->settings.sfx_volume > 0);
    sound_set_volume((float)a->settings.sfx_volume / 100.0f);
    if (a->settings_ready) sound_set_style(a->settings.sfx_style);   /* 1.6.0 */
    if (a->mode == MODE_LOADING) { loading_update(a, dt); return; }
    bg_update(a);                                 /* 1.4.0 */

    /* evaluated BEFORE handling this frame's input, so a ◯ press that closes a
     * panel cannot arm the exit hold */
    main_ctx = app_main_context(a);
    if (hold_exit_update(&a->hold, (a->input.pressed & SFB_CIRCLE) != 0, (a->input.held & SFB_CIRCLE) != 0, main_ctx && !a->osk_search, dt)) {
        app_request_exit(a, "held circle");
        sound_play(SND_CLOSE);
        return;
    }
    /* 1.6.7: the tooltip's clock: a panel open on a row, nothing pressed or held */
    if (a->panel != PANEL_NONE && a->panel_open && !a->about && !a->osk_search && a->input.pressed == 0 &&
        (a->input.held & (SFB_LEFT | SFB_RIGHT | SFB_UP | SFB_DOWN)) == 0)
        a->help_idle += dt;
    else
        a->help_idle = 0.0f;
    if (a->osk_search) { }                        /* 1.5.0: the keyboard has the pad */
    else if (a->panel != PANEL_NONE) panel_input(a);
    else if (a->sect == SECT_PKGI) pkgi_input(a);
    else if (a->sect == SECT_WEB) {
        char arg[200];
        int ev = web_input(&a->input, arg, sizeof(arg));
        if (ev) web_event(a, ev, arg);
    }
    else flow_input(a);
    if (a->mode == MODE_FLOW) animate(a, dt);
    if (a->mode == MODE_FLOW && (a->rescan_dl || a->auto_dl) && a->intro >= 1.0f && !a->dl && !a->exiting) {
        a->dl_quiet = a->rescan_dl ? 1 : 2;  /* 1.4.1: 2 = the start-up check for games with no cover */
        a->dl_bar_pos = 0; a->dl_bar_n = 0; a->dl_bar_got = 0; a->dl_frac = 0.0f;
        a->rescan_dl = 0;
        a->auto_dl = 0;
        a->dl_last_pos = -1;
        download_start(a);
        if (!a->dl) a->dl_quiet = 0;
    }
}

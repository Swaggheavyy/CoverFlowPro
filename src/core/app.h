/* app.h - portable application state machine (loading, flow, panels). */
#ifndef SF_APP_H
#define SF_APP_H

#include "anim.h"
#include "cover_cache.h"
#include "coverart.h"
#include "input.h"
#include "launch.h"
#include "library.h"
#include "menu.h"
#include "scanner.h"
#include "settings.h"
#include "paths.h"
#include "web.h"
#include "ctl.h"
#include "fm.h"
#include "details.h"

#define APP_NAME        "Cover Flow Pro"
#define APP_VERSION     "1.6.8"

#define LOAD_MIN_TIME   5.0f    /* startup loading screen stays at least this long: many monitors stay black
                                   for 2-3 s after the PS3 switches video mode. Not skippable. */
#define RESCAN_MIN_TIME 1.6f    /* "Rescan library" has no video mode switch */
#define RESCAN_OUT_TIME 0.60f   /* Rescan: the drawer slides away and the cover flow fades out first (0.9.2: 0.40) */
#define INTRO_SOUND_AT  2.0f    /* 1.6.2: the start-up sound, with the intro (ui.c ENTRANCE_START) */
#define TITLE_SHOW_TIME 3.85f   /* 1.6.0: the code-rain title, from its start: the circle opens only once the
                                 * name has formed and been seen (ui.c RAIN_*) */
#define INTRO_TIME      1.40f   /* loading -> flow cross-fade (1.5.0: the black title screen's circle opening) */
#define TAB_ANIM_TIME   0.30f
#define PANEL_ANIM_TIME 0.20f
#define ABOUT_TIME      0.30f   /* the About card fades / grows in */
#define CTL_CONFIRM_TIME 15.0f  /* 1.5.1: "Keep these controls?" puts the old ones back after this */
#define DISPLAY_TIME    0.45f   /* Square: the selected case grows to fill the screen */
#define XFADE_TIME      0.18f
#define LETTER_TIME     1.00f
#define TOAST_TIME      2.20f
#define MUSIC_CARD_TIME 4.50f
#define MUSIC_SWAP_TIME 0.45f  /* the name change on the card */  /* the "now playing" card (top left) stays this long */
#define EXIT_FADE_TIME  0.30f
#define PANEL_VISIBLE_ROWS 8        /* Game Settings / Choose Disc (beside the big case); 1.4.1: 7 (Category); 1.5.0: 8 */
#define PANEL_VISIBLE_ROWS_FLOW 7   /* the Flow Settings drawer (0.8.0) */
#define PANEL_BG_ROW_UNITS 2.3f     /* 1.5.2: the Background row (the carousel) takes this many rows' room (ui.c PANEL_BG_ROW_K) */
#define SLEEP_TIME      300.0f  /* default idle time before the screen dims (Flow Settings > Sleep Mode) */
#define SLEEP_DIM       0.72f   /* how dark sleep gets: the screen stays visible */
#define SLEEP_FADE_TIME 1.5f
#define WAKE_FADE_TIME  0.25f
#define MUSIC_GAIN_MAX  0.5f   /* gain at Music Volume 100% */
#define MUSIC_START_DELAY 2.0f /* s after the cover flow has come in */
#define MUSIC_SLEEP_DUCK 0.6f  /* music drops to 40% while the screen sleeps */

typedef enum { MODE_LOADING = 0, MODE_FLOW = 1 } AppMode;

typedef enum {
    LOAD_START = 0, LOAD_SETTINGS, LOAD_PREPARE, LOAD_SCAN, LOAD_SORT, LOAD_READY
} LoadStep;

/* Host services (filled by src/ps3/main.c or the preview tool). */
typedef struct {
    FsListFn fs_list;
    void *fs_ctx;
    const char *settings_path;     /* NULL = don't persist */
    /* 1.5.0: the system keyboard (Search): open it (0 = shown); poll: 0 still
     * open, 1 text entered (UTF-8 in out), -1 cancelled */
    int (*osk_open)(const char *title, const char *initial);
    int (*osk_poll)(char *out, size_t cap);
    const ScanRoot *roots;          /* NULL = scanner_default_roots() */
    int nroots;
    void (*prepare)(void);          /* optional: extra GPU setup during loading */
    /* optional: run fn(arg) on a background thread; return 0 if it started.
     * When absent (or it fails) the scan is stepped on the main thread. */
    int (*run_async)(void (*fn)(void *), void *arg);
    /* optional: Cover Flow Pro's own installed PARAM.SFO, for "Pin to top of XMB" */
    const char *own_sfo_path;
    /* optional: ask the system to power off cleanly; return 0 if it accepted
     * (the app then exits to let the shutdown proceed) */
    int (*power_off)(void);
    /* 1.6.6: optional: mount a game itself (the Cobra API, no webMAN): only
     * disc images it can handle (own_mount_ok in app.c); 0 = mounted, then
     * the app exits to the XMB, where the disc shows and the user presses X */
    int (*own_mount)(int plat, const char *path);
    /* optional: real cover art (worker thread already running). NULL = placeholders */
    CoverLoader *covers;
    /* 0.9.2: GET a URL (Download Missing Covers); NULL = not available */
    CoverHttpFn http_get;
    void *http_ctx;
    /* 1.1: different on every start (the real clock); seeds the music shuffle.
     * 0 = none (then the app's own time, which is the same every start) */
    uint32_t seed;
    /* optional: send a launch request to webMAN MOD (launch.h); return 0 if
     * webMAN took it (the app then exits to the XMB, where webMAN mounts and
     * starts the game). NULL = launching not available. */
    int (*launch)(const char *request);
    /* optional: read webMAN's settings (wm_config.bin); leave cfg->valid 0 if unknown */
    void (*read_wm_config)(WmConfig *cfg);
    /* optional: read part of a file (fs_ctx is passed); lets the scanner read
     * NTFS index files (sizes, title IDs) */
    ReadAtFn read_at;
    /* optional: ask webMAN to re-index the NTFS drives (/refresh.ps3?prepntfs);
     * blocks until done; returns the number of games webMAN found, or -1.
     * Run before the scan on "Rescan Library" (on the scan thread). */
    int (*ntfs_refresh)(void);
    /* optional: folder with the background music (.mp3/.wav, see music.h);
     * needs read_at. The host runs music_decode_step() on a thread and
     * music_mix() in its audio callback. NULL = no music. */
    const char *music_dir;
    /* optional: small file operations for the PS2 config picker (with
     * read_at). is_file gets fs_ctx; write_file replaces the file; both
     * return 0 / 1 as named. Without them the PS2 Config row is unavailable. */
    int (*is_file)(void *ctx, const char *path);
    int (*write_file)(const char *path, const void *data, uint32_t len);   /* 0 = written */
    int (*remove_file)(const char *path);                                   /* 0 = removed */
    /* optional: the user's background pictures (0.7.0): the folder, and a
     * loader that decodes one, fits it to the screen and makes it the
     * background texture (ui_set_background_image). 0 = loaded. */
    const char *bg_dir;
    int (*load_bg_image)(const char *path);
    /* 1.4.0: the same in two halves, so it doesn't stall the screen: bg_prepare
     * decodes (on a worker thread), bg_commit puts it in the texture (main
     * thread). Without them load_bg_image is used. */
    int (*bg_prepare)(const char *path);
    int (*bg_commit)(void);
    /* 1.4.0: a Background carousel thumbnail (any thread): w x h RGBA, 16:9; 0 = made */
    int (*bg_thumb)(const char *path, int w, int h, unsigned char *rgba);
    /* 1.3.0: a PNG/JPEG into fixed texture `tex` (PKGi's icon); 0 = done, w/h its size */
    int (*load_image_tex)(const char *path, int tex, int max_w, int max_h, int *w, int *h);
    /* 1.3.0: the Web tab's services (NULL = no Web tab content) */
    const WebHost *web;
} AppHost;

typedef struct {
    Spring scroll;      /* continuous scroll position (index units) */
    int sel;            /* selected (target) index */
    double step_t;      /* time of the last one-game step */
    float step_rate;    /* how fast one-game steps are coming (steps/s, 0 = not scrolling) */
    int glide;          /* 0.8.4: -1 / +1 while the left stick scrolls continuously, else 0 */
    float glide_pos;    /* the row's position while gliding (index units) */
    float glide_hold;   /* how long the stick has been held */
    float flat;         /* 0.8.5: 0..1, the row's cases all one size while gliding fast (eases back) */
} TabView;

/* The row eases to a single step in ~300 ms; while steps come fast (holding the
 * stick) it stiffens so it never trails the selection by more than about
 * FLOW_MAX_LAG games: the selected game stays in the middle. */
#define FLOW_STEP_WINDOW 0.25   /* steps further apart than this are "not scrolling" */
#define FLOW_MAX_LAG     0.20f
#define FLOW_OMEGA_MAX   400.0f
#define GLIDE_MAX_SPEED  16.0f   /* games/s (0.8.7: was 24; faster looks doubled on a TV even with the motion blur) */
#define GLIDE_FLAT_FROM   6.0f   /* games/s where the row starts going flat ... (0.8.6: was 10) */
#define GLIDE_FLAT_FULL  12.0f   /* ... and is flat (0.8.6: was 18, 0.8.7: 12) */
enum { CARD_ABOUT = 0, CARD_STORAGE = 1, CARD_DOWNLOAD = 2, CARD_CONTROLS = 3, CARD_FILES = 4,
       CARD_DETAILS = 5 /* 1.5.0: About This Game */ };
/* 1.5.0: About This Game's look-up */
enum { DET_NONE = 0, DET_LOADING, DET_READY, DET_NOTFOUND, DET_OFFLINE };
#define BG_NSTYLES 7     /* 1.4.0: the Background carousel: the 7 styles, then the pictures */
/* 1.3.0: the tab bar: the consoles (or All Games), then PKGi and the Web.
 * a->sect says which kind is shown; a->tab stays the games tab. */
enum { SECT_GAMES = 0, SECT_PKGI = 1, SECT_WEB = 2 };
enum { BAR_PS1 = 0, BAR_PS2 = 1, BAR_PS3 = 2, BAR_ALL = 3, BAR_PKGI = 4, BAR_WEB = 5,
       BAR_FAV = 6,      /* 1.5.0: Favorites (a star, first in the bar) */
       BAR_SEARCH = 7,   /* 1.5.0: the last search's results (a magnifier and the words, before the star) */
       BAR_MAX = 8 };
#define SECT_ANIM_TIME 0.35f
#define PKGI_ID   "NP00PKGI3"                         /* PKGi PS3's own ID (bucanero's and most forks); 1.6.5: any PKGi is found */
#define PKGI_DIR  "/dev_hdd0/game/" PKGI_ID
#define HIDE_UI_TIME      0.35f  /* the cover flow's UI fades out / in (Hide Cover Flow UI) */
#define GLIDE_BRAKE       7.0f   /* 1/s: near an end the speed is at most this x the games left ... */
#define GLIDE_BRAKE_MIN   0.6f   /* ... plus this (games/s), so it arrives */

typedef struct {
    AppHost host;
    Library *lib;
    Settings settings;
    Scanner scanner;
    CoverCache covers;
    Input input;
    HoldExit hold;

    AppMode mode;
    double time;

    /* loading screen */
    LoadStep load_step;
    int settings_ready;     /* settings file was read (or found missing): safe to save */
    float load_t;           /* time in loading mode */
    float load_target;      /* progress target 0..1 */
    float load_shown;       /* displayed progress (eased) */
    char load_status[64];
    int rescan;             /* loading was triggered by "Rescan library" */
    int scan_async;         /* scan running on a worker thread */
    void *sizes;            /* 0.9.0: the folder games' sizes being worked out (SizeJob, app.c) */
    void *sizes_orphan;     /* a job a rescan cancelled, freed when its thread is done */
    CoverDl *dl;            /* 0.9.2: Download Missing Covers, while it runs */
    CoverDl *dl_orphan;     /* one a rescan stopped, freed when its thread is done */
    int   dl_applied;       /* its results already shown */
    int   dl_ran;           /* a download ran since start-up (the card shows its result) */
    int   dl_got, dl_missing, dl_have, dl_noid, dl_error, dl_total, dl_tls;
    int   dl_replaced;   /* 1.2: of dl_got, replacing multiMAN's small retro covers */
    char  dl_note[96];
    volatile int scan_busy; /* worker still scanning (main thread must not touch lib) */
    int   rescan_dl;        /* 1.3.0: Rescan Library downloads missing / small covers once the flow is back */
    int   dl_quiet;         /* 1.3.0: that download shows its progress in a toast, not the card;
                               1.4.1: 2 = the start-up check: silent unless it found covers */
    int   auto_dl;          /* 1.4.1: look for covers of games that have none, once the flow is up */
    float dl_bar, dl_frac;  /* 1.4.2: Rescan's cover download as a bar: shown 0..1, filled 0..1 */
    char  search_q[64];     /* 1.5.0: the words of the last search ("" = none: no Search tab) */
    int   osk_search;       /* 1.5.0: the keyboard is open for a search */
    int   panel_fav0;       /* 1.5.0: Favorite when Game Settings opened */
    void *det_job, *det_orphan;   /* 1.5.0: About This Game's look-up thread (DetJob, app.c) */
    int   det_state;        /* DET_* */
    Details det;
    char  det_key[SET_KEY_MAX];
    int   dl_bar_pos, dl_bar_n, dl_bar_got;
    int   dl_last_pos;
    float intro;            /* 0..1 flow fade-in after loading */

    /* tabs */
    int tab, tab_prev, tab_dir;
    int sect, sect_prev, sect_dir;   /* 1.3.0: SECT_*: games, PKGi or the Web */
    float sect_anim;                 /* 0..1, 1 = finished */
    int pkgi_installed, pkgi_tex, pkgi_w, pkgi_h;
    char pkgi_title[64], pkgi_ver[16];       /* the PKGi shown (pkgi_cur) */
    ScanPkgi pkgi[SCAN_PKGI_MAX];            /* 1.6.5: every PKGi installed (any fork) */
    int pkgi_n, pkgi_cur;
    float help_idle;                         /* 1.6.7: seconds a panel row has stayed put, no button pressed (its tooltip) */
    float tab_anim;         /* 0..1, 1 = finished */
    Spring tab_hl;          /* active pill position (tab index units) */
    TabView view[TAB_COUNT];     /* 1.2: [TAB_ALL] = the All Consoles flow */

    /* title / chips cross-fade */
    int info_tab, info_idx, prev_tab, prev_idx;
    float info_t;           /* 0..1 */
    Spring title_w;         /* animated title pill width (logical units, set by ui) */
    int title_w_init;

    /* panels */
    int panel;              /* PANEL_* currently shown (or closing) */
    int panel_open;         /* target state */
    float panel_anim;       /* 0..1 */
    float page_t;           /* 0.8.0: seconds since this page of rows appeared (they cascade in) */
    float input_dt;         /* this frame's time step (the stick glide) */
    int   about;            /* 0.8.2: the About Cover Flow Pro card is up (over Flow Settings) */
    float about_t;          /* 0..1, follows about */
    int   card;             /* 0.8.7: which card `about` shows: CARD_ABOUT or CARD_STORAGE */
    float hide_t;           /* 0.8.7: 0..1, follows settings.hide_ui */
    int   page_dir;         /* +1: the page comes in from the right (opened / a group entered), -1: from the left (back) */
    int   display;          /* 1 = display mode (Square): one big case, only Launch and Back */
    float display_t;        /* 0..1, follows display */
    RowKind rows[MENU_MAX_ROWS];
    int nrows, row;
    Spring row_hl;          /* highlight position in rows */
    Spring list_scroll;     /* first visible row (float) */
    int panel_plat;         /* platform of the game being edited */
    int panel_tab;          /* 1.2: the tab it was opened from (TAB_ALL in All Consoles) */
    int panel_game;         /* index of game being edited */
    GameCfg panel_cfg;
    int usb_roots;                  /* 1.1: the default roots: FAT32 USB drives are added at each scan */
    int flow_group;         /* Flow Settings: the group open (ROW_FG_*), -1 = the first page */
    int hdr_sel;            /* 1.4.0: HDR_*: the drawer's round Home / Power buttons have the focus */
    int bg_pick;            /* 1.4.0: the Background carousel's position (BG_NSTYLES styles, then the pictures) */
    double bg_pick_t;       /* when it last moved */
    int bg_pend;            /* a picture is picked and not shown yet (it loads once the carousel rests) */
    volatile int bg_job;    /* 0 idle, 1 decoding on a thread, 2 decoded (to put in the texture), -1 failed */
    char bg_job_name[128];
    unsigned char ctl_map[CTL_COUNT];   /* 1.4.0: settings.buttons, read */
    int ctl_row;            /* the Controls page's row (CTL_COUNT = Reset to Default) */
    unsigned char ctl_before[CTL_COUNT];   /* 1.5.1: the mapping when Controls opened (Undo) */
    int ctl_confirm;        /* 1.5.1: "Keep these controls?" is up (leaving Controls after a change) */
    float ctl_confirm_t;    /* its seconds left; then the old mapping comes back by itself */
    int ctl_flow;           /* 1.5.1: last frame was the cover flow (the mapping applied) */
    uint32_t ctl_mute;      /* buttons held across a change of that, ignored until let go */
    int fm_confirm;         /* File Manager: asking whether to install the selected package */
    /* the user's background pictures (in host.bg_dir) */
#define APP_MAX_BG_IMAGES 96   /* 1.3.0: was 32 (the Web tab adds pictures) */
    char bg_files[APP_MAX_BG_IMAGES][128];
    int nbg_files;
    char bg_loaded[128];    /* the picture in the texture now ("" = none) */
    int flow_top_row;       /* row of that group on the first page (◯ goes back to it) */
    /* PS2 config picker, worked out when Game Settings opens on a PS2 game */
    int ps2cfg_ok;          /* 1: a PS2 ISO with a known ID and the host can copy files */
    unsigned ps2cfg_avail;  /* bit n: PS2CFG type n exists for this game (bit 0 = Auto, always) */
    int ps2cfg_auto;        /* what Auto gives: -1 nothing, a PS2CFG_* type or PS2CFG_OWN */
    char ps2cfg_gid[16];    /* SLUS_209.14 */
    int ps2cfg_wm_off;      /* webMAN's own CONFIG lookup is turned off (its setup) */

    /* overlays */
    char letter[4];
    int letter_bucket, letter_prev_bucket;   /* the A-Z rail glides from the previous letter */
    int music_gen;          /* last track counter seen (music_current) */
    int music_scanned;      /* the music folder has been read */
    char music_name[128];   /* song shown on the now-playing card */
    float music_card_t;     /* time since the card appeared (>= music_card_len: hidden) */
    float music_card_len;
    /* song change while the card shows: the old name fades out as the new one comes in */
    char music_prev_name[128];
    float music_swap_t;     /* 0..1 (>= 1: no change going on) */
    float music_prev_off, music_prev_w;   /* the old name's scroll offset and the card's width then */
    float music_cur_off, music_cur_w;     /* written by ui.c each frame */
    float reveal_start;
    int intro_sound;        /* 1.6.2: the start-up sound has been started */
    float flow_t;           /* time since the cover flow appeared */     /* load_t when the Stage reveal started (-1000 = not used) */   /* how long it stays: longer while a long name scrolls (set by ui.c) */
    float letter_t;         /* seconds since shown; >= LETTER_TIME hidden */
    float letter_in;        /* seconds since the rail appeared (kept while jumping again: no flicker) */
    char toast[160];
    volatile int ntfs_busy;  /* 1 while webMAN re-indexes the NTFS drives (Rescan) */
    int launched;           /* 1 = exiting because a game was launched */
    char last_launch[160];  /* name of the last game/disc launched (no pop-up is shown) */
    float toast_t;          /* seconds since shown */

    /* exit */
    float exit_fade;        /* 0..1 */
    int exiting;
    int quit;               /* host should leave the main loop */
    int poweroff;           /* ...and then power the console off */

    /* sleep: after SLEEP_TIME without input the screen fades to black; any
     * button wakes it, and that press does nothing else */
    float idle_t;
    int asleep;
    int wake_block;         /* swallow input until the waking press is released */
    float sleep_t;          /* 0..1 fade to black */
} App;

/* 1.3.0: empty tabs show the built-in demo library (unit tests, previews). 0 on the PS3. */
extern int g_app_demo_library;
void app_init(App *a, Library *lib, const AppHost *host);
/* Advance one frame. held = abstract button mask (SFB_*), dt = seconds. */
void app_update(App *a, uint32_t held, float dt);
/* Request a clean exit (sysutil exit event, Quit row...). */
void app_request_exit(App *a, const char *why);
/* 1.2.5: take the "Cover Flow Pro" XMB folder (last Classic started) out of webMAN's menu */
void app_xmb_folder_cleanup(App *a);
float music_gain(int percent);
/* Text of a settings row's value as shown (the PS2 Config row knows more
 * than menu_value_text: what exists for this game and what Auto picks). */
void app_row_value(const App *a, RowKind k, char *out, size_t cap);   /* Music Volume setting -> music_set_volume() */
/* Save settings now (also called on exit). */
void app_save(App *a);
/* 1.6.7: can the selected value row move that way (dir -1 / +1)? Its
 * arrow shows only then. Unknown rows: yes. */
int app_row_can_change(const App *a, RowKind k, int dir);

/* Helpers used by ui.c and tests */
const Game *app_selected_game(const App *a, int tab);
int app_sizes_busy(const App *a);   /* 0.9.0: folder games' sizes still being worked out */
/* 0.9.2: Download Missing Covers: 1 while it runs; *pos / *n = games looked at / all */
int app_download_busy(const App *a, int *pos, int *n, int *got);
int  app_tab_has_games(const App *a, int tab);
int  app_main_context(const App *a);
/* rows a panel shows at once (more scroll) */
int  app_panel_visible_rows(const App *a);
void app_select(App *a, int tab, int index, int animate);
void app_open_panel(App *a, int panel);
void app_close_panel(App *a);
void app_show_toast(App *a, const char *msg);
/* The cover cache loader the app installs when host.covers is set. */
CcLoadFn app_cover_loader(void);
int app_game_plat(int tab, const Game *g);   /* 1.2: a game's console: its tab, or its own in All Consoles */
int app_game_kind(const Game *g);            /* 1.4.1: the console it was found as (how it starts) */
int app_search_rank(const char *title, const char *query);   /* 1.5.0: 0 starts with it, 1 words start with it, 2 holds it, -1 not */
void app_bg_label(const char *file, char *out, size_t cap);   /* 1.4.1: "Downloads" / "Picture: name" */
/* 1.4.0: the Background carousel: how many choices, and what choice i is
 * (a BG_* style, or BG_CUSTOM with *pic = the picture's index) */
int  app_bg_choices(const App *a);
int  app_bg_choice(const App *a, int i, int *pic);
/* 1.4.0: the File Manager's state (ui.c draws it) */
const Fm *app_fm(void);
/* 1.3.0: the tab bar: its items (BAR_*) in order, whether one can be chosen
 * (PS1 / PS2 without games are greyed out), which one is chosen, and where it is */
int  app_bar_items(const App *a, int *items);
int  app_bar_enabled(const App *a, int item);
int  app_bar_current(const App *a);
int  app_bar_pos(const App *a, int item);
void app_switch_tab(App *a, int dir);

#endif

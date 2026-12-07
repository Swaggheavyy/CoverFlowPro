/* settings.h - global settings + per-game settings, simple text file. */
#ifndef SF_SETTINGS_H
#define SF_SETTINGS_H

#include "layout.h"

#define SET_KEY_MAX      128
#define SET_MAX_GAMES    512

/* Per-game tri-state for auto-play */
enum { AP_DEFAULT = 0, AP_ON = 1, AP_OFF = 2 };
/* Background styles (values are stored in settings.ini; keep them stable) */
/* 1.6.6: who mounts and starts games. Auto: webMAN MOD when it answers,
 * else Cover Flow Pro itself (the games it can mount on its own) */
enum { LAUNCHER_AUTO = 0, LAUNCHER_WEBMAN = 1, LAUNCHER_OWN = 2, LAUNCHER_COUNT = 3 };

/* 1 = one of the user's own pictures (0.7.0; settings.bg_image names it) */
enum { BG_ANIMATED = 0 /* "Drift" */, BG_CUSTOM = 1, BG_AURORA = 2, BG_FIREFLIES = 3,
       BG_RIBBONS = 4, BG_HALO = 5, BG_TWILIGHT = 6, BG_STAGE = 7, BG_COUNT = 8 };
const char *settings_background_name(int bg);
/* 1.4.2: Game Library > Flow Style: the cases on the Stage's floor in
 * perspective, or in one centred row; Auto = Floor on the Stage, Flat on the rest */
enum { FLOW_STYLE_AUTO = 0, FLOW_STYLE_FLOOR = 1, FLOW_STYLE_FLAT = 2,
       FLOW_STYLE_TILTED = 3,    /* 1.5.0: the classic Cover Flow: the side cases turned toward the middle */
       FLOW_STYLE_CAROUSEL = 4,  /* 1.5.0: the cases stand round a turning circle */
       FLOW_STYLE_COUNT = 5 };
enum { CASE_LIGHT_OFF = 0, CASE_LIGHT_SOFT = 1, CASE_LIGHT_FULL = 2, CASE_LIGHT_COUNT = 3 };
enum { UI_COLOR_BLUE = 0, UI_COLOR_RED, UI_COLOR_GREEN, UI_COLOR_PURPLE, UI_COLOR_PINK,
       UI_COLOR_ORANGE, UI_COLOR_WHITE,
       /* 1.5.2: after White, so the numbers saved before mean the same colours */
       UI_COLOR_CYAN, UI_COLOR_TEAL, UI_COLOR_GOLD, UI_COLOR_LIME, UI_COLOR_INDIGO, UI_COLOR_COUNT };

typedef struct {
    char key[SET_KEY_MAX];   /* title ID or file name */
    signed char autoplay;    /* AP_* */
    signed char emulator;    /* PS1: 0 Standard 1 Netemu; PS2: 0 Default 1 Netemu */
    signed char offline;     /* AP_DEFAULT (follow the global setting), AP_ON, AP_OFF */
    signed char ps2cfg;      /* PS2: PS2CFG_* (launch.h), 0 = Auto (webMAN picks) */
    signed char hidden;      /* 1.1: 1 = not in the cover flow (Show Hidden Games shows it) */
    signed char category;    /* 1.4.1: the tab it shows in: 0 = the console it was found as, 1 + PLAT_* */
    signed char favorite;    /* 1.5.0: 1 = in the Favorites tab */
} GameCfg;
#define SET_RECENT_MAX 10        /* 1.5.0: games played lately (Favorites tab) */
#define SET_PS2CFG_MAX   5   /* PS2CFG_COUNT - 1 */
#define SET_MAX_CFG_COPIES 128   /* PS2 .CONFIG files Cover Flow Pro wrote itself */

/* 1.6.0: where the music comes from (Flow Settings > Music) */
enum { MUSIC_SRC_BUILTIN = 0, MUSIC_SRC_MINE = 1, MUSIC_SRC_BOTH = 2, MUSIC_SRC_COUNT = 3 };
/* 1.6.0: themes (Flow Settings > Theme): a background, a colour, a sound
 * style and a music station that go together */
enum { THEME_OFF = 0, THEME_Y2K = 1, THEME_AERO = 2, THEME_COUNT = 3 };

typedef struct {
    int autoplay;            /* global, 0/1, default 0 */
    int offline;             /* global offline mode for games that support it, 0/1, default 0 */
    int music_volume;        /* 0..100, default 60 */
    int shuffle;             /* default 1 */
    int sfx_volume;          /* UI sound effects volume 0..100 (0 = off), default 50 */
    int background;          /* BG_*, default animated */
    int ui_color;            /* UI_COLOR_*, default blue */
    int cases;               /* draw covers inside case images (ManaGunZ's / your own), default 1 */
    int sleep_min;           /* minutes without input before the screen dims, 0 = never, default 5 */
    int reflections;         /* mirror image of the cases on the floor, default 1 */
    int case_light;          /* 0.9.8: the selected case's shine; 1.2: a switch, 0 = Off, 1 = On (default; older Soft / Full read as On) */
    int show_info;           /* genre / players / size chips under the case, default 1 */
    int hide_ui;             /* 0.8.7: the cover flow shows only the cases (no tabs, title, bar), default 0 */
    int show_hidden;         /* 1.1: games hidden in Game Settings are shown (marked), default 0 */
    int ps3_only;            /* 1.1: only the PS3 tab, the console tabs hidden, default 0 */
    int all_flow;            /* 1.2: every console's games in one flow, the console tabs hidden, default 0
                                (with ps3_only: one Consoles setting, never both) */
    int ignore_the;          /* default 0 */
    int flow_style;          /* 1.4.2: FLOW_STYLE_*: where the cases stand, default Match Background */
    int xmb_top;             /* pin Cover Flow Pro to the top of the XMB Game column, default 0 */
    int sfx_style;           /* 1.6.0: SFX_STYLE_* (sound.h), default XMB */
    int music_src;           /* 1.6.0: MUSIC_SRC_*, default Both (the built-in stations and the user's songs) */
    int theme;               /* 1.6.0: THEME_*, default Off */
    char buttons[16];        /* 1.4.0: the button mapping (ctl.h), "0123456789" = as printed on the controller */
    char bg_image[128];      /* BG_CUSTOM: file name in the backgrounds folder */
    char pkgi_id[16];        /* 1.6.5: the PKGi last started (title ID), when there are several */
    int launcher;            /* 1.6.6: LAUNCHER_*: who mounts and starts games, default Auto */
    int last_tab;            /* 0..2 */
    char last_key[TAB_COUNT][SET_KEY_MAX];   /* 1.2: [TAB_ALL] for the All Consoles flow */
    char recent[SET_RECENT_MAX][SET_KEY_MAX];  /* 1.5.0: the games launched lately, newest first */
    int nrecent;
    GameCfg games[SET_MAX_GAMES];
    int game_count;
    /* 0.7.5: sf_hash() of each <iso>.CONFIG path Cover Flow Pro wrote; only
     * those are ever deleted again (anything else is the user's or another
     * tool's file: kept aside as .sfbak and put back) */
    uint32_t cfg_copies[SET_MAX_CFG_COPIES];
    int cfg_copy_count;
} Settings;

void settings_defaults(Settings *s);
const char *settings_color_name(int ui_color);
const char *settings_theme_name(int theme);
const char *settings_music_src_name(int src);
/* 1.5.2: the colours in the order they are shown (by hue, White last): the
 * colour at place i, and the place of colour c */
int  settings_color_at(int i);
int  settings_color_place(int c);
/* Returns 0 on success, -1 if the file could not be opened (defaults kept). */
int  settings_load(Settings *s, const char *path);
int  settings_save(const Settings *s, const char *path);
/* Parse/serialize from memory (used by load/save and tests). */
void settings_parse_line(Settings *s, const char *line);

/* Per-game access. get returns a default-valued record if absent. */
GameCfg settings_game_get(const Settings *s, const char *key);
int  settings_cfg_copy_has(const Settings *s, uint32_t h);
void settings_cfg_copy_add(Settings *s, uint32_t h);
void settings_cfg_copy_remove(Settings *s, uint32_t h);
/* Store (or remove when all defaults). Returns 0, or -1 if the table is full. */
int  settings_game_set(Settings *s, const GameCfg *cfg);

/* 1.5.0: a game was launched: first in the recent list (once) */
void settings_recent_push(Settings *s, const char *key);
int  settings_recent_index(const Settings *s, const char *key);   /* -1 = not recent */

/* Effective auto-play for a game: per-game override or the global value. */
int  settings_autoplay_effective(const Settings *s, const GameCfg *cfg);
/* Effective offline mode for a game (PS2/PS3): per-game override or the global value. */
int  settings_offline_effective(const Settings *s, const GameCfg *cfg);

#endif

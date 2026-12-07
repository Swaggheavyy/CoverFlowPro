/* menu.h - rows of the Game settings and Flow settings panels. */
#ifndef SF_MENU_H
#define SF_MENU_H

#include <stddef.h>
#include "settings.h"

typedef enum {
    /* Game settings (per game) */
    ROW_G_AUTOPLAY, ROW_G_EMULATOR, ROW_G_OFFLINE, ROW_G_PS2CFG,
    /* Flow settings (global) */
    ROW_F_AUTOPLAY, ROW_F_OFFLINE, ROW_F_SFX, ROW_F_VOLUME, ROW_F_SHUFFLE, ROW_F_BACKGROUND, ROW_F_UI_COLOR, ROW_F_INFO, ROW_F_CASES, ROW_F_REFLECT, ROW_F_SLEEP, ROW_F_COVERS,
    ROW_F_IGNORE_THE, ROW_F_XMB_TOP, ROW_F_RESCAN, ROW_F_QUIT, ROW_F_POWEROFF, ROW_F_ABOUT,
    ROW_F_HIDE_UI, ROW_F_STORAGE,          /* 0.8.7 */
    ROW_F_CASE_LIGHT,                      /* 0.9.8 */
    ROW_G_HIDE, ROW_F_SHOW_HIDDEN, ROW_F_PS3_ONLY,   /* 1.1 */
    ROW_F_CONSOLES,                        /* 1.2: Separate Tabs / All in One Flow / PS3 Only (replaces PS3 Games Only) */
    ROW_F_CONTROLS, ROW_F_FILES,           /* 1.4.0: the controller page (Flow Settings), File Manager (System) */
    ROW_G_LAUNCH,                          /* 1.4.0: Game Settings: Start Game (□ used to show the game with Launch) */
    ROW_G_CATEGORY,                        /* 1.4.1: Game Settings: which console's tab the game shows in */
    ROW_F_FLOW_STYLE,                      /* 1.4.2: Game Library: Floor / Flat / Match Background */
    ROW_G_FAVORITE, ROW_G_DETAILS,         /* 1.5.0: Game Settings: Favorite, About This Game */
    ROW_F_THEME, ROW_F_SFX_STYLE, ROW_F_MUSIC_SRC,   /* 1.6.0: Flow Settings: Theme, Sound Style, Music */
    /* Settings groups (0.7.0): the first page lists these, ✖ opens one.
     * 1.4.0: Game Library, Flow Settings (was Appearance + Music & Sound),
     * System; ROW_FG_SOUND is no longer shown */
    ROW_FG_LOOK, ROW_FG_SOUND, ROW_FG_GAMES, ROW_FG_SYSTEM,
    /* Choose Disc (multi-disc games): row i = disc i */
    ROW_D_DISC,
    ROW_P_PKGI,                            /* 1.6.5: Choose PKGi: row i = the i-th PKGi found */
    ROW_F_LAUNCHER                         /* 1.6.6: Game Library: Start Games With (Auto / webMAN MOD / Cover Flow Pro) */
} RowKind;

enum { PANEL_NONE = 0, PANEL_GAME = 1, PANEL_FLOW = 2, PANEL_DISC = 3, PANEL_PKGI = 4 };

#define MENU_MAX_ROWS 20

/* 1.4.0: the settings drawer's two round buttons in its top corner */
enum { HDR_NONE = -1, HDR_HOME = 0, HDR_POWER = 1 };

/* Effects a change can request from the app. */
enum {
    MENU_FX_NONE = 0,
    MENU_FX_CHANGED,        /* a value changed: save settings */
    MENU_FX_RESORT,         /* ignore-the changed: re-sort tabs */
    MENU_FX_RESCAN,
    MENU_FX_QUIT,
    MENU_FX_COVERS_STUB,
    MENU_FX_PS2CFG,         /* PS2 config row: the app knows which configs exist */
    MENU_FX_XMB_TOP,        /* pin-to-top changed: patch our PARAM.SFO */
    MENU_FX_POWEROFF,       /* power off the console */
    MENU_FX_GROUP,          /* open a Flow Settings group */
    MENU_FX_ABOUT,          /* the About Cover Flow Pro card (0.8.2) */
    MENU_FX_STORAGE,        /* the Storage card: sizes by console (0.8.7) */
    MENU_FX_HIDDEN,         /* 1.1: Show Hidden Games changed: the cover flow again */
    MENU_FX_PS3_ONLY,       /* 1.1: PS3 Games Only changed: to the PS3 tab */
    MENU_FX_CONSOLES,       /* 1.2: Consoles changed: tabs, PS3 only or all in one flow */
    MENU_FX_CONTROLS,       /* 1.4.0: the controller page */
    MENU_FX_FILES,          /* 1.4.0: File Manager */
    MENU_FX_LAUNCH,         /* 1.4.0: Start Game */
    MENU_FX_DETAILS,        /* 1.5.0: About This Game */
    MENU_FX_THEME,          /* 1.6.0: a theme was picked: its background, colour, sounds, music */
    MENU_FX_MUSIC_SRC       /* 1.6.0: the music's source changed: a new playlist */
};

int  menu_rows(int panel, int plat, RowKind *out, int max);   /* PANEL_FLOW: the group page */
/* the rows of a Flow Settings group (ROW_FG_*) */
int  menu_group_rows(RowKind group, RowKind *out, int max);
int  menu_is_group(RowKind k);
/* the group a Flow Settings row belongs to (ROW_FG_*), or -1 for rows on the first page */
int  menu_group_of(RowKind k);
const char *menu_label(RowKind k);
/* Is this an action row (no value, ✖ activates)? */
int  menu_is_action(RowKind k);
int  menu_is_slider(RowKind k);
/* Text of the current value. For the per-game auto-play this shows
 * "Default (Off)" / "Default (On)" reflecting the global setting. */
void menu_value_text(RowKind k, int plat, const Settings *s, const GameCfg *g, char *out, size_t cap);
/* Change a value: dir = -1 / +1 (left/right), or 0 for ✖ (cycle forward /
 * activate). Returns a MENU_FX_* code. */
int  menu_change(RowKind k, int plat, int dir, Settings *s, GameCfg *g);
/* 1.6.7: one or two sentences on what a row does (its tooltip); NULL if none */
const char *menu_help(RowKind k);
#define TOOLTIP_DELAY 6.0f   /* seconds on a row with no button pressed before its tooltip shows */
/* 1.6.7: where a value row stands in its list (they don't wrap): *cur of
 * *n; 0 if the row has no such list (a switch, an action, a slider) */
int  menu_value_pos(RowKind k, int plat, const Settings *s, const GameCfg *g, int *cur, int *n);

/* 0.8.0, for drawing the values: an on/off row (0 / 1), else -1 */
int  menu_toggle(RowKind k, const Settings *s);
/* a row shown as a few choices side by side (Default / On / Off ...):
 * the number of choices (0 = not such a row), their names, and which one
 * is chosen */
int  menu_segments(RowKind k, int plat, const GameCfg *g, const char *const **names, int *cur);

/* 1.4.1: the console (PLAT_*) a game shows as: its Category, else plat (the
 * console it was found as) */
int  menu_category(int plat, const GameCfg *g);

/* Slider value 0..1 for drawing. */
float menu_slider_value(RowKind k, const Settings *s);

#endif

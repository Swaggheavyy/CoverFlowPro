/* menu.c - rows of the Game settings and Flow settings panels. */
#include "menu.h"
#include "sound.h"   /* 1.6.0: the sound styles' names */
#include "util.h"
#include <stdio.h>
#include <string.h>

int menu_rows(int panel, int plat, RowKind *out, int max)
{
    RowKind tmp[MENU_MAX_ROWS];
    int n = 0, i;
    if (panel == PANEL_GAME) {
        tmp[n++] = ROW_G_LAUNCH;                /* 1.4.0 */
        tmp[n++] = ROW_G_DETAILS;               /* 1.5.0 */
        tmp[n++] = ROW_G_FAVORITE;              /* 1.5.0 */
        tmp[n++] = ROW_G_CATEGORY;              /* 1.4.1 */
        tmp[n++] = ROW_G_AUTOPLAY;
        if (plat == PLAT_PS1) { tmp[n++] = ROW_G_EMULATOR; }
        else if (plat == PLAT_PS2) {
            tmp[n++] = ROW_G_EMULATOR; tmp[n++] = ROW_G_OFFLINE; tmp[n++] = ROW_G_PS2CFG;
        } else { tmp[n++] = ROW_G_OFFLINE; }
        tmp[n++] = ROW_G_HIDE;                  /* 1.1 */
    } else if (panel == PANEL_FLOW) {
        /* 1.4.0: four sections; Quit and Power Off are the drawer's round
         * Home and Power buttons in its top corner */
        tmp[n++] = ROW_FG_GAMES; tmp[n++] = ROW_FG_LOOK; tmp[n++] = ROW_FG_SYSTEM; tmp[n++] = ROW_F_ABOUT;
    }
    if (n > max) n = max;
    for (i = 0; i < n; i++) out[i] = tmp[i];
    return n;
}

/* 1.4.0: Flow Settings = the old Appearance and Music & Sound, and Controls */
static const RowKind k_g_look[] = { ROW_F_THEME, ROW_F_BACKGROUND, ROW_F_UI_COLOR, ROW_F_INFO, ROW_F_CASES, ROW_F_CASE_LIGHT, ROW_F_REFLECT,
                                    ROW_F_HIDE_UI, ROW_F_SFX, ROW_F_SFX_STYLE, ROW_F_VOLUME, ROW_F_MUSIC_SRC, ROW_F_SHUFFLE,
                                    ROW_F_CONTROLS };   /* 1.6.0: Theme, Sound Style, Music */
static const RowKind k_g_games[] = { ROW_F_AUTOPLAY, ROW_F_OFFLINE, ROW_F_CONSOLES, ROW_F_FLOW_STYLE, ROW_F_SHOW_HIDDEN,   /* 1.5.8: no Ignore "The" */
                                     ROW_F_LAUNCHER, ROW_F_RESCAN };   /* 1.6.6: Start Games With */   /* 1.4.2: Flow Style */   /* 1.3.0: Rescan also downloads missing covers */
static const RowKind k_g_system[] = { ROW_F_FILES, ROW_F_SLEEP, ROW_F_XMB_TOP, ROW_F_STORAGE };   /* 1.4.0: File Manager first */

static const RowKind *group_list(RowKind g, int *n)
{
    switch (g) {
    case ROW_FG_LOOK:   *n = (int)(sizeof(k_g_look) / sizeof(k_g_look[0])); return k_g_look;
    case ROW_FG_GAMES:  *n = (int)(sizeof(k_g_games) / sizeof(k_g_games[0])); return k_g_games;
    case ROW_FG_SYSTEM: *n = (int)(sizeof(k_g_system) / sizeof(k_g_system[0])); return k_g_system;
    default: *n = 0; return NULL;
    }
}

int menu_group_rows(RowKind group, RowKind *out, int max)
{
    int n, i;
    const RowKind *l = group_list(group, &n);
    if (n > max) n = max;
    for (i = 0; i < n; i++) out[i] = l[i];
    return n;
}

int menu_is_group(RowKind k) { return k == ROW_FG_LOOK || k == ROW_FG_GAMES || k == ROW_FG_SYSTEM; }

int menu_group_of(RowKind k)
{
    static const RowKind gs[3] = { ROW_FG_GAMES, ROW_FG_LOOK, ROW_FG_SYSTEM };
    int g, i, n;
    for (g = 0; g < 3; g++) {
        const RowKind *l = group_list(gs[g], &n);
        for (i = 0; i < n; i++) if (l[i] == k) return (int)gs[g];
    }
    return -1;
}

const char *menu_label(RowKind k)
{
    switch (k) {
    case ROW_FG_LOOK: return "Flow Settings";
    case ROW_FG_SOUND: return "Music & Sound";
    case ROW_FG_GAMES: return "Game Library";
    case ROW_FG_SYSTEM: return "System";
    case ROW_F_CONTROLS: return "Controls";
    case ROW_G_LAUNCH: return "Start Game";
    case ROW_G_CATEGORY: return "Category";
    case ROW_G_FAVORITE: return "Favorite";
    case ROW_G_DETAILS: return "About This Game";
    case ROW_F_FLOW_STYLE: return "Flow Style";
    case ROW_F_THEME: return "Theme";
    case ROW_F_SFX_STYLE: return "Sound Style";
    case ROW_F_MUSIC_SRC: return "Music";
    case ROW_F_FILES: return "File Manager";
    case ROW_G_AUTOPLAY: return "Auto-Play";
    case ROW_G_EMULATOR: return "Emulator";
    case ROW_G_OFFLINE: return "Offline Mode";
    case ROW_G_PS2CFG: return "PS2 Config";
    case ROW_G_HIDE: return "Hide Game";
    case ROW_F_SHOW_HIDDEN: return "Show Hidden Games";
    case ROW_F_PS3_ONLY: return "PS3 Games Only";
    case ROW_F_CONSOLES: return "Consoles";
    case ROW_F_AUTOPLAY: return "Auto-Play";
    case ROW_F_OFFLINE: return "Offline Mode";
    case ROW_F_SFX: return "Sound Effects";
    case ROW_F_VOLUME: return "Music Volume";
    case ROW_F_SHUFFLE: return "Shuffle Music";
    case ROW_F_BACKGROUND: return "Background";
    case ROW_F_UI_COLOR: return "UI Color";
    case ROW_D_DISC: return "Disc";
    case ROW_P_PKGI: return "PKGi";
    case ROW_F_LAUNCHER: return "Start Games With";
    case ROW_F_INFO: return "Show Game Info";
    case ROW_F_CASES: return "Game Cases";        /* 0.8.7: was Custom Cases */
    case ROW_F_REFLECT: return "Reflections";
    case ROW_F_CASE_LIGHT: return "Case Lighting";
    case ROW_F_SLEEP: return "Sleep Mode";
    case ROW_F_COVERS: return "Download Missing Covers";
    case ROW_F_IGNORE_THE: return "Ignore \"The\" When Sorting";
    case ROW_F_XMB_TOP: return "Pin to Top of XMB";
    case ROW_F_RESCAN: return "Rescan Library";
    case ROW_F_ABOUT: return "About";
    case ROW_F_HIDE_UI: return "Hide Cover Flow UI";
    case ROW_F_STORAGE: return "Storage";
    case ROW_F_QUIT: return "Quit to XMB";
    case ROW_F_POWEROFF: return "Power Off PS3";
    }
    return "";
}

int menu_is_action(RowKind k)
{
    return k == ROW_D_DISC || k == ROW_P_PKGI || menu_is_group(k) || k == ROW_F_COVERS || k == ROW_F_RESCAN || k == ROW_F_QUIT || k == ROW_F_POWEROFF || k == ROW_F_ABOUT || k == ROW_F_STORAGE ||
           k == ROW_F_CONTROLS || k == ROW_F_FILES || k == ROW_G_LAUNCH || k == ROW_G_DETAILS;
}

int menu_is_slider(RowKind k) { return k == ROW_F_VOLUME || k == ROW_F_SFX; }

int menu_toggle(RowKind k, const Settings *s)
{
    switch (k) {
    case ROW_F_AUTOPLAY: return s->autoplay != 0;
    case ROW_F_OFFLINE: return s->offline != 0;
    case ROW_F_SHUFFLE: return s->shuffle != 0;
    case ROW_F_INFO: return s->show_info != 0;
    case ROW_F_CASES: return s->cases != 0;
    case ROW_F_REFLECT: return s->reflections != 0;
    case ROW_F_HIDE_UI: return s->hide_ui != 0;
    case ROW_F_CASE_LIGHT: return s->case_light != 0;
    case ROW_F_SHOW_HIDDEN: return s->show_hidden != 0;
    case ROW_F_PS3_ONLY: return s->ps3_only != 0;
    case ROW_F_IGNORE_THE: return s->ignore_the != 0;
    case ROW_F_XMB_TOP: return s->xmb_top != 0;
    default: return -1;
    }
}

int menu_segments(RowKind k, int plat, const GameCfg *g, const char *const **names, int *cur)
{
    static const char *const tri[3] = { "Default", "On", "Off" };        /* AP_DEFAULT, AP_ON, AP_OFF */
    static const char *const emu1[2] = { "Standard", "Netemu" }, *const emu2[2] = { "Default", "Netemu" };
    switch (k) {
    case ROW_G_AUTOPLAY: *names = tri; *cur = sf_clampi(g->autoplay, 0, 2); return 3;
    case ROW_G_OFFLINE: *names = tri; *cur = sf_clampi(g->offline, 0, 2); return 3;
    case ROW_G_EMULATOR: *names = plat == PLAT_PS1 ? emu1 : emu2; *cur = g->emulator ? 1 : 0; return 2;
    case ROW_G_HIDE: { static const char *const oo[2] = { "Off", "On" }; *names = oo; *cur = g->hidden ? 1 : 0; return 2; }
    case ROW_G_FAVORITE: { static const char *const oo[2] = { "Off", "On" }; *names = oo; *cur = g->favorite ? 1 : 0; return 2; }
    case ROW_G_CATEGORY: { static const char *const cs[3] = { "PS1", "PS2", "PS3" }; *names = cs; *cur = menu_category(plat, g); return 3; }
    default: return 0;
    }
}

static const char *onoff(int v) { return v ? "On" : "Off"; }

int menu_category(int plat, const GameCfg *g)
{
    if (g && g->category >= 1 && g->category <= PLAT_COUNT) return g->category - 1;
    return plat >= 0 && plat < PLAT_COUNT ? plat : PLAT_PS3;
}

void menu_value_text(RowKind k, int plat, const Settings *s, const GameCfg *g, char *out, size_t cap)
{
    out[0] = '\0';
    switch (k) {
    case ROW_D_DISC: break;          /* drawn by ui.c from the disc list */
    case ROW_P_PKGI: break;          /* drawn by ui.c from the PKGi list */
    case ROW_F_LAUNCHER: {
        static const char *const n[LAUNCHER_COUNT] = { "Auto", "webMAN MOD", "Cover Flow Pro" };
        sf_strlcpy(out, n[sf_clampi(s->launcher, 0, LAUNCHER_COUNT - 1)], cap);
        break;
    }
    case ROW_G_AUTOPLAY:
        if (g->autoplay == AP_ON) sf_strlcpy(out, "On", cap);
        else if (g->autoplay == AP_OFF) sf_strlcpy(out, "Off", cap);
        else snprintf(out, cap, "Default (%s)", onoff(s->autoplay));
        break;
    case ROW_G_EMULATOR:
        if (plat == PLAT_PS1) sf_strlcpy(out, g->emulator ? "Netemu" : "Standard", cap);
        else sf_strlcpy(out, g->emulator ? "Netemu" : "Default", cap);
        break;
    case ROW_G_OFFLINE:
        if (g->offline == AP_ON) sf_strlcpy(out, "On", cap);
        else if (g->offline == AP_OFF) sf_strlcpy(out, "Off", cap);
        else snprintf(out, cap, "Default (%s)", onoff(s->offline));
        break;
    case ROW_G_PS2CFG: {   /* the app shows more (what Auto picks, what exists): app_row_value */
        static const char *const n[SET_PS2CFG_MAX + 1] = { "Auto", "CUSTOM", "NET", "GX", "SOFT", "PS2 Config app" };
        sf_strlcpy(out, n[sf_clampi(g->ps2cfg, 0, SET_PS2CFG_MAX)], cap);
        break;
    }
    /* groups (0.7.3): no summary, just the name, centered */
    case ROW_FG_LOOK: case ROW_FG_SOUND: case ROW_FG_GAMES: case ROW_FG_SYSTEM: out[0] = '\0'; break;
    case ROW_F_AUTOPLAY: sf_strlcpy(out, onoff(s->autoplay), cap); break;
    case ROW_F_OFFLINE: sf_strlcpy(out, onoff(s->offline), cap); break;
    case ROW_F_SFX:
        if (s->sfx_volume == 0) sf_strlcpy(out, "Off", cap);
        else snprintf(out, cap, "%d%%", s->sfx_volume);
        break;
    case ROW_F_VOLUME:      /* 0.8.5: 0% reads Off */
        if (s->music_volume == 0) sf_strlcpy(out, "Off", cap);
        else snprintf(out, cap, "%d%%", s->music_volume);
        break;
    case ROW_F_SHUFFLE: sf_strlcpy(out, onoff(s->shuffle), cap); break;
    case ROW_F_THEME: sf_strlcpy(out, settings_theme_name(s->theme), cap); break;
    case ROW_F_SFX_STYLE: sf_strlcpy(out, sound_style_name(s->sfx_style), cap); break;
    case ROW_F_MUSIC_SRC: sf_strlcpy(out, settings_music_src_name(s->music_src), cap); break;
    case ROW_F_BACKGROUND: sf_strlcpy(out, settings_background_name(s->background), cap); break;
    case ROW_F_UI_COLOR: sf_strlcpy(out, settings_color_name(s->ui_color), cap); break;
    case ROW_F_INFO: sf_strlcpy(out, onoff(s->show_info), cap); break;
    case ROW_F_CASES: sf_strlcpy(out, onoff(s->cases), cap); break;
    case ROW_F_REFLECT: sf_strlcpy(out, onoff(s->reflections), cap); break;
    case ROW_F_CASE_LIGHT: sf_strlcpy(out, onoff(s->case_light != 0), cap); break;   /* 1.2: a switch */
    case ROW_F_SLEEP:
        if (s->sleep_min <= 0) sf_strlcpy(out, "Off", cap);
        else snprintf(out, cap, "After %d min", s->sleep_min);
        break;
    case ROW_F_COVERS: sf_strlcpy(out, "Start", cap); break;
    case ROW_F_IGNORE_THE: sf_strlcpy(out, onoff(s->ignore_the), cap); break;
    case ROW_F_XMB_TOP: sf_strlcpy(out, onoff(s->xmb_top), cap); break;
    case ROW_F_RESCAN: sf_strlcpy(out, "Start", cap); break;
    case ROW_F_ABOUT: out[0] = '\0'; break;
    case ROW_F_HIDE_UI: sf_strlcpy(out, onoff(s->hide_ui), cap); break;
    case ROW_G_HIDE: sf_strlcpy(out, onoff(g->hidden), cap); break;
    case ROW_G_FAVORITE: sf_strlcpy(out, onoff(g->favorite), cap); break;
    case ROW_G_DETAILS: out[0] = '\0'; break;
    case ROW_G_CATEGORY: { static const char *const cs[3] = { "PS1", "PS2", "PS3" }; sf_strlcpy(out, cs[menu_category(plat, g)], cap); break; }
    case ROW_F_SHOW_HIDDEN: sf_strlcpy(out, onoff(s->show_hidden), cap); break;
    case ROW_F_PS3_ONLY: sf_strlcpy(out, onoff(s->ps3_only), cap); break;
    case ROW_F_CONSOLES: {
        static const char *const n[3] = { "Separate Tabs", "All in One Flow", "PS3 Only" };
        sf_strlcpy(out, n[s->ps3_only ? 2 : s->all_flow ? 1 : 0], cap);
        break;
    }
    case ROW_F_STORAGE: out[0] = '\0'; break;
    case ROW_F_FLOW_STYLE: {
        static const char *const n[FLOW_STYLE_COUNT] = { "Match Background", "Floor", "Flat", "Tilted", "Carousel" };
        sf_strlcpy(out, n[sf_clampi(s->flow_style, 0, FLOW_STYLE_COUNT - 1)], cap);
        break;
    }
    case ROW_F_CONTROLS: case ROW_F_FILES: case ROW_G_LAUNCH: out[0] = '\0'; break;
    case ROW_F_QUIT: sf_strlcpy(out, "", cap); break;
    case ROW_F_POWEROFF: sf_strlcpy(out, "", cap); break;
    }
}

/* <- / ->: one step, stopping at the first and last choice (0.8.2); dir 0
 * (only used for actions now) steps forward with wrap */
static int cycle(int v, int n, int dir)
{
    if (dir == 0) return (v + 1) % n;
    return sf_clampi(v + dir, 0, n - 1);
}

static int menu_change_raw(RowKind k, int plat, int dir, Settings *s, GameCfg *g);

/* 1.6.7: what each setting does, for the tooltip a row gets after
 * TOOLTIP_DELAY seconds with no button pressed (ui.c). NULL: none. */
const char *menu_help(RowKind k)
{
    switch (k) {
    case ROW_FG_LOOK: return "How the cover flow looks and sounds: theme, background, colours, cases, sound effects and music.";
    case ROW_FG_SOUND: return "Music and sound effects.";
    case ROW_FG_GAMES: return "How your games are listed and started: Auto-Play, consoles, flow style, hidden games and rescanning.";
    case ROW_FG_SYSTEM: return "The File Manager, Sleep Mode, pinning Cover Flow Pro to the top of the XMB, and storage.";
    case ROW_F_CONTROLS: return "Remap the controller's buttons for the cover flow. Menus always keep Cross to select and Circle to go back.";
    case ROW_F_FLOW_STYLE: return "How the games are laid out: Floor, Flat, a Tilted shelf of spines, or a Carousel. Match Background picks one that suits the background.";
    case ROW_F_THEME: return "A ready-made look that sets the background, UI colour, sound style and music together. Off keeps your own choices.";
    case ROW_F_SFX_STYLE: return "The sounds the menus make: the PS3's own XMB sounds, or one of Cover Flow Pro's sound styles.";
    case ROW_F_MUSIC_SRC: return "Where the background music comes from: the built-in stations, your own songs in the music folder, or both.";
    case ROW_F_FILES: return "Browse the PS3's drives and install .pkg files.";
    case ROW_G_LAUNCH: return "Start this game.";
    case ROW_G_CATEGORY: return "Which console's tab this game shows in.";
    case ROW_G_FAVORITE: return "Add this game to the Favorites tab (the star).";
    case ROW_G_DETAILS: return "Read about this game (from Wikipedia).";
    case ROW_G_AUTOPLAY: return "Start this game as soon as it's mounted. Default follows Game Library > Auto-Play.";
    case ROW_G_EMULATOR: return "Which emulator runs this game: the standard one, or Netemu for games that run better on it.";
    case ROW_G_OFFLINE: return "Block the network while this game runs (no updates or online checks). Default follows Game Library > Offline Mode.";
    case ROW_G_PS2CFG: return "A compatibility fix for this PS2 game, if one exists. Auto lets webMAN MOD pick one.";
    case ROW_G_HIDE: return "Hide this game from the cover flow. Game Library > Show Hidden Games brings it back.";
    case ROW_F_SHOW_HIDDEN: return "Show the games you've hidden, so you can unhide them.";
    case ROW_F_PS3_ONLY: return "Show only the PS3 tab.";
    case ROW_F_CONSOLES: return "Separate Tabs gives each console its own tab; All in One Flow puts every game in one flow; PS3 Only hides PS1 and PS2 games.";
    case ROW_F_AUTOPLAY: return "Start games as soon as they're mounted. Off: the game waits in the XMB's disc slot for you to press Cross.";
    case ROW_F_OFFLINE: return "Block the network while games run (no updates or online checks). Each game can change this in Game Settings.";
    case ROW_F_SFX: return "How loud the menu sounds are.";
    case ROW_F_VOLUME: return "How loud the background music is.";
    case ROW_F_SHUFFLE: return "Play the music in a random order.";
    case ROW_F_BACKGROUND: return "What's behind the cover flow: an animated scene or a picture. Add your own pictures from the Web tab or the backgrounds folder.";
    case ROW_F_UI_COLOR: return "The colour of the highlights, outlines and the selected tab.";
    case ROW_F_LAUNCHER: return "Who mounts and starts games. Auto uses webMAN MOD when it's installed, and Cover Flow Pro's own when it isn't.";
    case ROW_F_INFO: return "Show the game's name and details under the cover.";
    case ROW_F_CASES: return "Show covers in 3D game cases (PS1 jewel case, PS2 DVD case, PS3 Blu-ray case) instead of flat art.";
    case ROW_F_REFLECT: return "Show the cases' reflections on the floor.";
    case ROW_F_CASE_LIGHT: return "A soft shine that moves over the selected case.";
    case ROW_F_SLEEP: return "Dim the screen after this long without a button press. Any button wakes it.";
    case ROW_F_COVERS: return "Download covers for games that don't have one yet.";
    case ROW_F_IGNORE_THE: return "Sort \"The Last of Us\" under L instead of T.";
    case ROW_F_XMB_TOP: return "Keep Cover Flow Pro at the top of the XMB's Game column.";
    case ROW_F_RESCAN: return "Look for new games on every drive, and download any missing covers.";
    case ROW_F_ABOUT: return "The version, credits and links.";
    case ROW_F_HIDE_UI: return "Show only the cases: no tabs, title or buttons.";
    case ROW_F_STORAGE: return "How much space your games take up, by console.";
    case ROW_F_QUIT: return "Close Cover Flow Pro and go back to the XMB.";
    case ROW_F_POWEROFF: return "Turn the PS3 off.";
    default: return NULL;
    }
}

int menu_value_pos(RowKind k, int plat, const Settings *s, const GameCfg *g, int *cur, int *n)
{
    *cur = 0; *n = 0;
    switch (k) {
    case ROW_F_LAUNCHER: *n = LAUNCHER_COUNT; *cur = sf_clampi(s->launcher, 0, LAUNCHER_COUNT - 1); return 1;
    case ROW_F_THEME: *n = THEME_COUNT; *cur = sf_clampi(s->theme, 0, THEME_COUNT - 1); return 1;
    case ROW_F_SFX_STYLE: *n = SFX_STYLE_COUNT; *cur = sf_clampi(s->sfx_style, 0, SFX_STYLE_COUNT - 1); return 1;
    case ROW_F_MUSIC_SRC: *n = MUSIC_SRC_COUNT; *cur = sf_clampi(s->music_src, 0, MUSIC_SRC_COUNT - 1); return 1;
    case ROW_F_FLOW_STYLE: *n = FLOW_STYLE_COUNT; *cur = sf_clampi(s->flow_style, 0, FLOW_STYLE_COUNT - 1); return 1;
    case ROW_F_CONSOLES: *n = 3; *cur = s->ps3_only ? 2 : s->all_flow ? 1 : 0; return 1;
    case ROW_F_UI_COLOR: *n = UI_COLOR_COUNT; *cur = settings_color_place(s->ui_color); return 1;
    case ROW_F_SLEEP: {
        static const int steps[] = { 0, 1, 5, 10, 15, 30, 60 };
        int i;
        *n = (int)(sizeof(steps) / sizeof(steps[0]));
        for (i = 0; i < *n; i++) if (steps[i] == s->sleep_min) *cur = i;
        return 1;
    }
    case ROW_G_AUTOPLAY: if (!g) return 0; *n = 3; *cur = sf_clampi(g->autoplay, 0, 2); return 1;
    case ROW_G_OFFLINE: if (!g) return 0; *n = 3; *cur = sf_clampi(g->offline, 0, 2); return 1;
    case ROW_G_EMULATOR: if (!g) return 0; *n = 2; *cur = g->emulator ? 1 : 0; return 1;
    case ROW_G_CATEGORY: if (!g) return 0; *n = PLAT_COUNT; *cur = menu_category(plat, g); return 1;
    default: return 0;
    }
}

int menu_change(RowKind k, int plat, int dir, Settings *s, GameCfg *g)
{
    char before[64], after[64];
    int fx;
    menu_value_text(k, plat, s, g, before, sizeof(before));
    fx = menu_change_raw(k, plat, dir, s, g);
    if (fx == MENU_FX_CHANGED || fx == MENU_FX_RESORT || fx == MENU_FX_XMB_TOP || fx == MENU_FX_HIDDEN || fx == MENU_FX_PS3_ONLY || fx == MENU_FX_CONSOLES) {
        menu_value_text(k, plat, s, g, after, sizeof(after));
        if (strcmp(before, after) == 0) return MENU_FX_NONE;   /* at the end already: nothing changes */
    }
    return fx;
}

static int menu_change_raw(RowKind k, int plat, int dir, Settings *s, GameCfg *g)
{
    (void)plat;
    switch (k) {
    case ROW_D_DISC: return MENU_FX_NONE;   /* handled by the app (launch that disc) */
    case ROW_P_PKGI: return MENU_FX_NONE;   /* handled by the app (start that PKGi) */
    case ROW_F_LAUNCHER: s->launcher = cycle(sf_clampi(s->launcher, 0, LAUNCHER_COUNT - 1), LAUNCHER_COUNT, dir); return MENU_FX_CHANGED;
    case ROW_G_AUTOPLAY: g->autoplay = (signed char)cycle(g->autoplay, 3, dir); return MENU_FX_CHANGED;
    case ROW_G_EMULATOR: g->emulator = (signed char)cycle(g->emulator, 2, dir); return MENU_FX_CHANGED;
    case ROW_G_OFFLINE: g->offline = (signed char)cycle(g->offline, 3, dir); return MENU_FX_CHANGED;
    case ROW_G_PS2CFG: return MENU_FX_PS2CFG;   /* the app cycles through the configs that exist */
    case ROW_FG_LOOK: case ROW_FG_SOUND: case ROW_FG_GAMES: case ROW_FG_SYSTEM:
        return dir == 0 ? MENU_FX_GROUP : MENU_FX_NONE;
    case ROW_F_AUTOPLAY: s->autoplay = cycle(s->autoplay, 2, dir); return MENU_FX_CHANGED;
    case ROW_F_OFFLINE: s->offline = cycle(s->offline, 2, dir); return MENU_FX_CHANGED;
    case ROW_F_SFX: {
        int v = s->sfx_volume;
        if (dir == 0) v = v >= 100 ? 0 : v + 10;
        else v += dir * 5;
        v = sf_clampi(v, 0, 100);
        if (v == s->sfx_volume) return MENU_FX_NONE;
        s->sfx_volume = v;
        return MENU_FX_CHANGED;
    }
    case ROW_F_VOLUME: {
        int v = s->music_volume;
        if (dir == 0) v = v >= 100 ? 0 : v + 10;
        else v += dir * 5;
        v = sf_clampi(v, 0, 100);
        if (v == s->music_volume) return MENU_FX_NONE;
        s->music_volume = v;
        return MENU_FX_CHANGED;
    }
    case ROW_F_SHUFFLE: s->shuffle = cycle(s->shuffle, 2, dir); return MENU_FX_CHANGED;
    case ROW_F_THEME: s->theme = cycle(sf_clampi(s->theme, 0, THEME_COUNT - 1), THEME_COUNT, dir); return MENU_FX_THEME;
    case ROW_F_SFX_STYLE: s->sfx_style = cycle(sf_clampi(s->sfx_style, 0, SFX_STYLE_COUNT - 1), SFX_STYLE_COUNT, dir); return MENU_FX_CHANGED;
    case ROW_F_MUSIC_SRC: s->music_src = cycle(sf_clampi(s->music_src, 0, MUSIC_SRC_COUNT - 1), MUSIC_SRC_COUNT, dir); return MENU_FX_MUSIC_SRC;
    case ROW_F_BACKGROUND: {
        /* menu order */
        static const int order[] = { BG_STAGE, BG_ANIMATED, BG_AURORA, BG_FIREFLIES, BG_RIBBONS, BG_HALO, BG_TWILIGHT };
        const int n = (int)(sizeof(order) / sizeof(order[0]));
        int i, cur = 0;
        for (i = 0; i < n; i++) if (order[i] == s->background) cur = i;
        s->background = order[cycle(cur, n, dir)];
        return MENU_FX_CHANGED;
    }
    case ROW_F_UI_COLOR:                 /* 1.5.2: along the row of colours as shown */
        s->ui_color = settings_color_at(cycle(settings_color_place(s->ui_color), UI_COLOR_COUNT, dir));
        return MENU_FX_CHANGED;
    case ROW_F_INFO: s->show_info = cycle(s->show_info, 2, dir); return MENU_FX_CHANGED;
    case ROW_F_CASES: s->cases = cycle(s->cases, 2, dir); return MENU_FX_CHANGED;
    case ROW_F_REFLECT: s->reflections = cycle(s->reflections, 2, dir); return MENU_FX_CHANGED;
    case ROW_F_CASE_LIGHT: s->case_light = cycle(s->case_light != 0, 2, dir); return MENU_FX_CHANGED;   /* 1.2: On / Off */
    case ROW_F_HIDE_UI: s->hide_ui = cycle(s->hide_ui, 2, dir); return MENU_FX_CHANGED;
    case ROW_G_HIDE: g->hidden = (signed char)cycle(g->hidden, 2, dir); return MENU_FX_CHANGED;
    case ROW_G_FAVORITE: g->favorite = (signed char)cycle(g->favorite != 0, 2, dir); return MENU_FX_CHANGED;
    case ROW_G_DETAILS: return dir == 0 ? MENU_FX_DETAILS : MENU_FX_NONE;
    case ROW_G_CATEGORY: {          /* 1.4.1: the console it was found as is stored as 0 */
        int v = cycle(menu_category(plat, g), PLAT_COUNT, dir);
        g->category = (signed char)(v == plat ? 0 : v + 1);
        return MENU_FX_CHANGED;
    }
    case ROW_F_SHOW_HIDDEN: s->show_hidden = cycle(s->show_hidden, 2, dir); return MENU_FX_HIDDEN;
    case ROW_F_PS3_ONLY: s->ps3_only = cycle(s->ps3_only, 2, dir); if (s->ps3_only) s->all_flow = 0; return MENU_FX_PS3_ONLY;
    case ROW_F_CONSOLES: {
        int v = cycle(s->ps3_only ? 2 : s->all_flow ? 1 : 0, 3, dir);
        s->all_flow = v == 1; s->ps3_only = v == 2;
        return MENU_FX_CONSOLES;
    }
    case ROW_F_STORAGE: return dir == 0 ? MENU_FX_STORAGE : MENU_FX_NONE;
    case ROW_F_FLOW_STYLE: s->flow_style = cycle(sf_clampi(s->flow_style, 0, FLOW_STYLE_COUNT - 1), FLOW_STYLE_COUNT, dir); return MENU_FX_CHANGED;
    case ROW_F_CONTROLS: return dir == 0 ? MENU_FX_CONTROLS : MENU_FX_NONE;
    case ROW_F_FILES: return dir == 0 ? MENU_FX_FILES : MENU_FX_NONE;
    case ROW_G_LAUNCH: return dir == 0 ? MENU_FX_LAUNCH : MENU_FX_NONE;
    case ROW_F_SLEEP: {
        static const int steps[] = { 0, 1, 5, 10, 15, 30, 60 };
        int i, cur = 0, n = (int)(sizeof(steps) / sizeof(steps[0]));
        for (i = 0; i < n; i++) if (steps[i] == s->sleep_min) cur = i;
        s->sleep_min = steps[cycle(cur, n, dir)];
        return MENU_FX_CHANGED;
    }
    case ROW_F_COVERS: return dir == 0 ? MENU_FX_COVERS_STUB : MENU_FX_NONE;
    case ROW_F_IGNORE_THE: s->ignore_the = cycle(s->ignore_the, 2, dir); return MENU_FX_RESORT;
    case ROW_F_XMB_TOP: s->xmb_top = cycle(s->xmb_top, 2, dir); return MENU_FX_XMB_TOP;
    case ROW_F_RESCAN: return dir == 0 ? MENU_FX_RESCAN : MENU_FX_NONE;
    case ROW_F_ABOUT: return dir == 0 ? MENU_FX_ABOUT : MENU_FX_NONE;
    case ROW_F_QUIT: return dir == 0 ? MENU_FX_QUIT : MENU_FX_NONE;
    case ROW_F_POWEROFF: return dir == 0 ? MENU_FX_POWEROFF : MENU_FX_NONE;
    }
    return MENU_FX_NONE;
}

float menu_slider_value(RowKind k, const Settings *s)
{
    if (k == ROW_F_VOLUME) return (float)s->music_volume / 100.0f;
    if (k == ROW_F_SFX) return (float)s->sfx_volume / 100.0f;
    return 0.0f;
}

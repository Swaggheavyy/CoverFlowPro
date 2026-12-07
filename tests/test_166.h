/* test_166.h - 1.6.6: games mounted by Cover Flow Pro itself (no webMAN):
 * Game Library > Start Games With (Auto / webMAN MOD / Cover Flow Pro). */

static char g_own_path[512];
static int g_own_calls, g_own_rc;
static int fake_own_mount(int plat, const char *path)
{
    (void)plat;
    sf_strlcpy(g_own_path, path, sizeof(g_own_path));
    g_own_calls++;
    return g_own_rc;
}

static int find_game_path(int tab, const char *path)
{
    int i;
    for (i = 0; i < g_lib.tab[tab].count; i++)
        if (strcmp(lib_path(&g_lib, &g_lib.tab[tab].games[i]), path) == 0) return i;
    return -1;
}

/* select a game and press X; returns 1 if it started (either way) */
static int start_game(int tab, const char *path)
{
    int idx = find_game_path(tab, path);
    if (idx < 0) return -1;
    relaunch_reset();
    g_app.sect = SECT_GAMES;
    g_app.tab = g_app.tab_prev = tab;
    app_select(&g_app, tab, idx, 0);
    run_frames(0, TOAST_TIME + 0.3f);               /* no toast left from before */
    tap(SFB_CROSS);
    return g_app.launched;
}

static void test_166_own_mount(void)
{
    static const char *const kset = "/tmp/cfp166_settings.ini";
    static const char *const iso3 = "/dev_hdd0/PS3ISO/Test Game.iso";
    static const char *const iso3s = "/dev_hdd0/PS3ISO/Big Game.iso.0";
    static const char *const iso2 = "/dev_hdd0/PS2ISO/Old Game.iso";
    unsigned char blob[4096];
    AppHost host;
    RowKind rows[MENU_MAX_ROWS];
    char val[64];
    int i, n, found = 0, calls;
    Settings s;
    printf("1.6.6: Start Games With: Auto / webMAN MOD / Cover Flow Pro\n");

    /* the row, its values */
    n = menu_group_rows(ROW_FG_GAMES, rows, MENU_MAX_ROWS);
    for (i = 0; i < n; i++) if (rows[i] == ROW_F_LAUNCHER) found = 1;
    CHECK(found);
    CHECK_STR(menu_label(ROW_F_LAUNCHER), "Start Games With");
    memset(&s, 0, sizeof(s));
    menu_value_text(ROW_F_LAUNCHER, PLAT_PS3, &s, NULL, val, sizeof(val));
    CHECK_STR(val, "Auto");
    CHECK(menu_change(ROW_F_LAUNCHER, PLAT_PS3, +1, &s, NULL) == MENU_FX_CHANGED && s.launcher == LAUNCHER_WEBMAN);
    menu_value_text(ROW_F_LAUNCHER, PLAT_PS3, &s, NULL, val, sizeof(val));
    CHECK_STR(val, "webMAN MOD");
    menu_change(ROW_F_LAUNCHER, PLAT_PS3, +1, &s, NULL);
    menu_value_text(ROW_F_LAUNCHER, PLAT_PS3, &s, NULL, val, sizeof(val));
    CHECK_STR(val, "Cover Flow Pro");
    CHECK(s.launcher == LAUNCHER_OWN);

    /* a library: two PS3 images (one split) and a PS2 image */
    remove(kset);
    memfs_reset();
    lib_clear(&g_lib);
    memset(blob, 0, sizeof(blob));
    memfs_put(iso3, blob, sizeof(blob));
    memfs_put(iso3s, blob, sizeof(blob));
    memfs_put("/dev_hdd0/PS3ISO/Big Game.iso.1", blob, sizeof(blob));
    memfs_put(iso2, blob, sizeof(blob));
    memset(&host, 0, sizeof(host));
    host.fs_list = mem_list_dirs;
    host.read_at = mem_read_at;
    host.settings_path = kset;
    host.launch = fake_launch;
    host.own_mount = fake_own_mount;
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(find_game_path(PLAT_PS3, iso3) >= 0 && find_game_path(PLAT_PS2, iso2) >= 0);
    CHECK(g_app.settings.launcher == LAUNCHER_AUTO);

    /* Auto, webMAN answers: webMAN starts it, nothing mounted here */
    g_launch_fail = 0; g_own_rc = 0;
    calls = g_launch_calls; g_own_calls = 0;
    CHECK(start_game(PLAT_PS3, iso3) == 1);
    CHECK(g_launch_calls == calls + 1 && g_own_calls == 0);

    /* Auto, no webMAN: Cover Flow Pro mounts it */
    g_launch_fail = 1;
    calls = g_launch_calls; g_own_calls = 0;
    CHECK(start_game(PLAT_PS3, iso3) == 1);
    CHECK(g_launch_calls == calls + 1 && g_own_calls == 1);
    CHECK_STR(g_own_path, iso3);

    /* Auto, no webMAN, a PS2 image: not mounted here, the message */
    g_own_calls = 0;
    CHECK(start_game(PLAT_PS2, iso2) == 0);
    CHECK(g_own_calls == 0 && strstr(g_app.toast, "webMAN") != NULL);

    /* Cover Flow Pro: never webMAN; a split image's first part */
    g_app.settings.launcher = LAUNCHER_OWN;
    g_launch_fail = 0;
    calls = g_launch_calls; g_own_calls = 0;
    CHECK(start_game(PLAT_PS3, iso3s) == 1);
    CHECK(g_launch_calls == calls && g_own_calls == 1);
    CHECK_STR(g_own_path, iso3s);

    /* Cover Flow Pro, a PS2 image: the message, nothing started */
    calls = g_launch_calls; g_own_calls = 0;
    CHECK(start_game(PLAT_PS2, iso2) == 0);
    CHECK(g_launch_calls == calls && g_own_calls == 0 && strstr(g_app.toast, "PS1 and PS2") != NULL);

    /* Cover Flow Pro, the mount fails: it stays, says so */
    g_own_rc = -5; g_own_calls = 0;
    CHECK(start_game(PLAT_PS3, iso3) == 0);
    CHECK(g_own_calls == 1 && strstr(g_app.toast, "Couldn't mount") != NULL && !g_app.exiting);
    g_own_rc = 0;

    /* webMAN MOD: as before, no mount here even if webMAN doesn't answer */
    g_app.settings.launcher = LAUNCHER_WEBMAN;
    g_launch_fail = 1; g_own_calls = 0;
    CHECK(start_game(PLAT_PS3, iso3) == 0);
    CHECK(g_own_calls == 0 && strstr(g_app.toast, "webMAN MOD running") != NULL);
    g_launch_fail = 0;

    /* kept */
    g_app.settings.launcher = LAUNCHER_OWN;
    app_save(&g_app);
    {
        Settings s2;
        settings_defaults(&s2);
        CHECK(settings_load(&s2, kset) == 0 && s2.launcher == LAUNCHER_OWN);
    }
    relaunch_reset();
    remove(kset);
}

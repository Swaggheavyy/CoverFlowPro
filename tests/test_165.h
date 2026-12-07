/* test_165.h - 1.6.5: any PKGi that is installed is found, and with
 * several, ✖ on the PKGi tab asks which one to open. */

/* a PARAM.SFO with these keys (all strings) */
static size_t make_sfo_kv(unsigned char *b, int n, const char *const *k, const char *const *v)
{
    size_t kofs[8], dofs[8], kts = 20 + (size_t)n * 16, kp = 0, dp = 0, dts;
    int i;
    memset(b, 0, 1024);
    for (i = 0; i < n; i++) { kofs[i] = kp; kp += strlen(k[i]) + 1; }
    dts = kts + ((kp + 3) & ~(size_t)3);
    for (i = 0; i < n; i++) { dofs[i] = dp; dp += (strlen(v[i]) + 1 + 3) & ~(size_t)3; }
    b[1] = 'P'; b[2] = 'S'; b[3] = 'F'; b[4] = 1; b[5] = 1;
    put_le32(b + 8, (uint32_t)kts); put_le32(b + 12, (uint32_t)dts); put_le32(b + 16, (uint32_t)n);
    for (i = 0; i < n; i++) {
        unsigned char *e = b + 20 + i * 16;
        e[0] = (unsigned char)kofs[i]; e[2] = 4; e[3] = 2;
        put_le32(e + 4, (uint32_t)(strlen(v[i]) + 1)); put_le32(e + 8, (uint32_t)((strlen(v[i]) + 1 + 3) & ~(size_t)3));
        put_le32(e + 12, (uint32_t)dofs[i]);
        memcpy(b + kts + kofs[i], k[i], strlen(k[i]) + 1);
        memcpy(b + dts + dofs[i], v[i], strlen(v[i]) + 1);
    }
    return dts + dp;
}

static void put_app_sfo(const char *id, const char *cat, const char *title, const char *ver)
{
    static const char *const k[4] = { "CATEGORY", "TITLE", "TITLE_ID", "APP_VER" };
    const char *v[4];
    unsigned char sfo[1024];
    char path[96];
    size_t n;
    v[0] = cat; v[1] = title; v[2] = id; v[3] = ver;
    n = make_sfo_kv(sfo, 4, k, v);
    snprintf(path, sizeof(path), "/dev_hdd0/game/%s/PARAM.SFO", id);
    memfs_put(path, sfo, (uint32_t)n);
}

static int pkgi_kind_of(const char *cat, const char *title, const char *id, const char *ver, char *oid, char *otitle, char *over)
{
    static const char *const k[4] = { "CATEGORY", "TITLE", "TITLE_ID", "APP_VER" };
    const char *v[4];
    unsigned char sfo[1024];
    size_t n;
    v[0] = cat; v[1] = title; v[2] = id; v[3] = ver;
    n = make_sfo_kv(sfo, 4, k, v);
    return scanner_pkgi_kind(sfo, n, oid, 16, otitle, 64, over, 16);
}

static int fb_has_id(const char *id)
{
    char tmp[2048], want[64];
    MemFile *f = memfs_find(XMB_FB_PATH);
    uint32_t k;
    if (!f) return 0;
    k = f->len < sizeof(tmp) - 1 ? f->len : (uint32_t)sizeof(tmp) - 1;
    memcpy(tmp, f->data, k);
    tmp[k] = 0;
    snprintf(want, sizeof(want), "Game.titleId %s\"/>", id);
    return strstr(tmp, want) != NULL;
}

static void test_165_pkgi(void)
{
    static const char *const kset = "/tmp/cfp165_settings.ini";
    static const char fb[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><X version=\"1.0\"><V id=\"seg_fb\"><A>"
        "<T key=\"mgames\"><P key=\"title\"><>webMAN Games</></P></T></A><I>"
        "<Q class=\"type:x-xmb/folder-pixmap\" key=\"mgames\" attr=\"mgames\" src=\"xmb://localhost/dev_hdd0/xmlhost/game_plugin/mygames.xml#seg_mygames\"/>"
        "</I></V></X>\r\n";
    char id[16], title[64], ver[16];
    AppHost host;
    int i, j = -1, calls;
    printf("1.6.5: any PKGi, Choose PKGi\n");

    /* what counts as a PKGi */
    CHECK(pkgi_kind_of("HG", "PKGi PS3", "NP00PKGI3", "01.30", id, title, ver) == 1);
    CHECK_STR(id, "NP00PKGI3"); CHECK_STR(title, "PKGi PS3"); CHECK_STR(ver, "1.30");
    CHECK(pkgi_kind_of("HG", "pkgi ps3 RUS MOD", "RUSP00001", "1.10", id, title, ver) == 1);   /* any case, any ID */
    CHECK_STR(title, "pkgi ps3 RUS MOD"); CHECK_STR(ver, "1.10");
    CHECK(pkgi_kind_of("HG", "Store", "PKGI00007", "02.00", id, title, ver) == 1);              /* its ID says so */
    CHECK(pkgi_kind_of("HG", "PKGi\nPS3", "NP00PKGI3", "01.30", id, title, ver) == 1);
    CHECK_STR(title, "PKGi PS3");                                                               /* one line */
    CHECK(pkgi_kind_of("HG", "Package Launcher", "PKGLAUNCH", "01.00", id, title, ver) == 0);
    CHECK(pkgi_kind_of("GD", "PKGi PS3", "NP00PKGI3", "01.30", id, title, ver) == 0);           /* data, not the app */
    CHECK(pkgi_kind_of("HG", "Journey", "NPUA80472", "01.00", id, title, ver) == 0);
    CHECK(pkgi_kind_of("HG", "PKGi cover flow", SELF_TITLE_ID, "01.65", id, title, ver) == 0);

    /* two PKGi apps and a game: both found, neither in the PS3 tab */
    remove(kset);
    memfs_reset();
    lib_clear(&g_lib);
    put_app_sfo("NP00PKGI3", "HG", "PKGi PS3", "01.30");
    put_app_sfo("PKGI00001", "HG", "PKGi PS3 RUS MOD", "01.10");
    put_app_sfo("NPUA80472", "HG", "Journey", "01.00");
    memfs_put(XMB_FB_PATH, fb, sizeof(fb) - 1);
    memset(&host, 0, sizeof(host));
    host.fs_list = mem_list_dirs;
    host.read_at = mem_read_at;
    host.settings_path = kset;
    host.launch = fake_launch;
    host.write_file = memfs_write_file;
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(g_app.pkgi_installed && g_app.pkgi_n == 2);
    CHECK(g_lib.tab[PLAT_PS3].count == 1);
    for (i = 0; i < g_app.pkgi_n; i++) if (strcmp(g_app.pkgi[i].id, "PKGI00001") == 0) j = i;
    CHECK(j >= 0);
    CHECK_STR(g_app.pkgi_title, g_app.pkgi[g_app.pkgi_cur].title);
    if (j < 0) return;

    /* ✖ on the PKGi tab: Choose PKGi; ✖ on the second one starts it */
    g_app.sect = SECT_PKGI;
    run_frames(0, 0.3f);
    calls = g_launch_calls;
    tap(SFB_CROSS);
    CHECK(g_app.panel == PANEL_PKGI && g_app.nrows == 2 && g_app.rows[0] == ROW_P_PKGI && g_launch_calls == calls);
    CHECK(g_app.row == g_app.pkgi_cur);
    while (g_app.row < j) tap(SFB_DOWN);
    while (g_app.row > j) tap(SFB_UP);
    tap(SFB_CROSS);
    CHECK(g_launch_calls == calls + 1 && g_app.launched);
    CHECK(fb_has_id("PKGI00001"));
    CHECK_STR(g_app.settings.pkgi_id, "PKGI00001");
    CHECK(g_app.pkgi_cur == j);
    CHECK_STR(g_app.pkgi_title, "PKGi PS3 RUS MOD");
    CHECK_STR(g_app.pkgi_ver, "1.10");
    relaunch_reset();

    /* the next start shows the one last used; ◯ backs out of the list */
    lib_clear(&g_lib);
    memfs_put(XMB_FB_PATH, fb, sizeof(fb) - 1);
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(g_app.pkgi_n == 2 && strcmp(g_app.pkgi[g_app.pkgi_cur].id, "PKGI00001") == 0);
    g_app.sect = SECT_PKGI;
    run_frames(0, 0.3f);
    calls = g_launch_calls;
    tap(SFB_CROSS);
    CHECK(g_app.panel == PANEL_PKGI && g_app.row == j);
    tap(SFB_CIRCLE);
    run_frames(0, 0.6f);
    CHECK(g_app.panel == PANEL_NONE && g_launch_calls == calls && !g_app.launched);

    /* one PKGi (another fork's ID): ✖ starts it straight away */
    remove(kset);
    memfs_reset();
    lib_clear(&g_lib);
    put_app_sfo("PKGI00001", "HG", "PKGi PS3 RUS MOD", "01.10");
    memfs_put(XMB_FB_PATH, fb, sizeof(fb) - 1);
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(g_app.pkgi_installed && g_app.pkgi_n == 1);
    g_app.sect = SECT_PKGI;
    run_frames(0, 0.3f);
    calls = g_launch_calls;
    tap(SFB_CROSS);
    CHECK(g_app.panel == PANEL_NONE && g_launch_calls == calls + 1 && g_app.launched);
    CHECK(fb_has_id("PKGI00001"));
    relaunch_reset();

    /* none: a message, nothing starts */
    remove(kset);
    memfs_reset();
    lib_clear(&g_lib);
    put_app_sfo("NPUA80472", "HG", "Journey", "01.00");
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(!g_app.pkgi_installed && g_app.pkgi_n == 0);
    g_app.sect = SECT_PKGI;
    run_frames(0, 0.3f);
    calls = g_launch_calls;
    tap(SFB_CROSS);
    CHECK(g_launch_calls == calls && g_app.panel == PANEL_NONE && strstr(g_app.toast, "No PKGi") != NULL);
    g_app.sect = SECT_GAMES;
    remove(kset);
}

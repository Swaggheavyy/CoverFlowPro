/* test_142.h - 1.4.2: box art of the console a game is shown as (found by
 * its name in that console's list), Flow Style. Included by test_core.c
 * after test_141.h (memfs, CHECK). */

static const char k_ps2_index[] =
    "# a PCSX2-style game index\n"
    "SCAJ-20001:\n  name: \"Ratchet & Clank\"\n  region: \"NTSC-Unk\"\n"
    "SCED-51000:\n  name: \"Ratchet & Clank [Demo]\"\n  region: \"PAL-E\"\n"
    "SCES-50916:\n  name: \"Ratchet & Clank\"\n  name-sort: \"ratchet\"\n  region: \"PAL-M5\"\n"
    "SCUS-97199:\n  name: \"Ratchet & Clank\"\n  region: \"NTSC-U\"\n  gameFixes:\n    - EETimingHack\n"
    "SCUS-97268:\n  name: \"Ratchet & Clank - Going Commando\"\n  region: \"NTSC-U\"\n";

static const char k_ps1_list[] =
    "[\n {\n  \"name\": \"Crash Bandicoot (Europe, Australia)\",\n  \"codes\": [\n   \"SCES-00344\"\n  ]\n },\n"
    " {\n  \"name\": \"Crash Bandicoot (USA)\",\n  \"codes\": [\n   \"SCUS-94900\"\n  ]\n },\n"
    " {\n  \"name\": \"Crash Bandicoot (USA) (Demo)\",\n  \"codes\": [\n   \"SCUS-94901\"\n  ]\n },\n"
    " {\n  \"name\": \"Crash Bandicoot 2 - Cortex Strikes Back (USA)\",\n  \"codes\": [\n   \"SCUS-94154\"\n  ]\n },\n"
    " {\n  \"name\": \"Crash Bandicoot (Japan)\",\n  \"codes\": [\n   \"SCPS-10031\", \"SCPS-91033\"\n  ]\n }\n]\n";

static int g_142_calls, g_142_index_calls;
static int f142_http(void *ctx, const char *url, uint8_t *buf, uint32_t cap, uint32_t *len, char *loc, size_t loc_cap)
{
    /* a box cover, 512x736 (a JPEG's first bytes are enough for its size) */
    static const uint8_t jpg[80] = { 0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 'J', 'F', 0xFF, 0xC0, 0x00, 0x11, 0x08,
                                     0x02, 0xE0, 0x02, 0x00, 0x03 };
    (void)ctx; (void)loc; (void)loc_cap;
    g_142_calls++;
    *len = 0;
    if (strcmp(url, COVER_PS2_INDEX_URL) == 0) {
        static char big[2048];
        size_t k = sizeof(k_ps2_index) - 1;
        g_142_index_calls++;
        memset(big, '#', sizeof(big));
        memcpy(big, k_ps2_index, k);
        for (; k + 1 < sizeof(big); k += 32) big[k] = '\n';
        if (cap < sizeof(big)) return COVER_HTTP_BIG;
        memcpy(buf, big, sizeof(big)); *len = sizeof(big);
        return 200;
    }
    if (strcmp(url, "https://raw.githubusercontent.com/xlenore/ps2-covers/main/covers/default/SCES-50916.jpg") == 0) {
        memcpy(buf, jpg, 80); *len = 80;
        return 200;
    }
    return 404;
}
static int f142_write(void *ctx, const char *path, const void *a, uint32_t alen, const void *b, uint32_t blen)
{
    unsigned char *t = (unsigned char *)malloc((size_t)alen + blen + 1);
    int r;
    (void)ctx;
    if (!t) return -1;
    if (alen) memcpy(t, a, alen);
    if (blen) memcpy(t + alen, b, blen);
    r = memfs_put(path, t, alen + blen) ? 0 : -1;
    free(t);
    return r;
}
static int f142_remove(void *ctx, const char *path)
{
    MemFile *f = memfs_find(path);
    (void)ctx;
    if (!f) return -1;
    free(f->data); memset(f, 0, sizeof(*f));
    return 0;
}

static void test_console_art(void)
{
    char ids[6][16];
    int n;
    CoverIO io;
    CoverDl d;
    static CoverDlItem it[1];
    printf("1.4.2: the cover of the console a game is shown as\n");
    /* the PS2 list: the same name, its region first; demos and sequels left out */
    n = cover_console_ids(PLAT_PS2, k_ps2_index, sizeof(k_ps2_index) - 1, "Ratchet & Clank", 'E', ids, 6);
    CHECK(n == 3);
    if (n == 3) { CHECK_STR(ids[0], "SCES50916"); CHECK_STR(ids[1], "SCUS97199"); CHECK_STR(ids[2], "SCAJ20001"); }
    n = cover_console_ids(PLAT_PS2, k_ps2_index, sizeof(k_ps2_index) - 1, "Ratchet & Clank", 'U', ids, 6);
    CHECK(n == 3 && strcmp(ids[0], "SCUS97199") == 0 && strcmp(ids[1], "SCES50916") == 0);
    CHECK(cover_console_ids(PLAT_PS2, k_ps2_index, sizeof(k_ps2_index) - 1, "Ratchet & Clank", 'J', ids, 1) == 1 &&
          strcmp(ids[0], "SCAJ20001") == 0);
    CHECK(cover_console_ids(PLAT_PS2, k_ps2_index, sizeof(k_ps2_index) - 1, "Jak and Daxter", 'E', ids, 6) == 0);
    CHECK(cover_console_ids(PLAT_PS3, k_ps2_index, sizeof(k_ps2_index) - 1, "Ratchet & Clank", 'E', ids, 6) == 0);
    /* the PS1 list (JSON): names carry their region in brackets */
    n = cover_console_ids(PLAT_PS1, k_ps1_list, sizeof(k_ps1_list) - 1, "Crash Bandicoot", 'U', ids, 6);
    CHECK(n == 4);
    if (n == 4) { CHECK_STR(ids[0], "SCUS94900"); CHECK_STR(ids[1], "SCES00344"); CHECK_STR(ids[2], "SCPS10031"); CHECK_STR(ids[3], "SCPS91033"); }

    /* a PS3 game shown as PS2: its PS2 box art, kept as <ID>_ps2.jpg */
    memfs_reset();
    memset(&io, 0, sizeof(io));
    io.read_at = mem_read_at; io.is_file = mem_is_file; io.write_file = f142_write; io.remove = f142_remove; io.mkdir = mem_mkdir;
    io.cache_dir = "/cache";
    memset(&d, 0, sizeof(d));
    memset(it, 0, sizeof(it));
    it[0].plat = PLAT_PS3; it[0].shape = PLAT_PS2 + 1; it[0].is_dir = 1;
    sf_strlcpy(it[0].path, "/dev_hdd0/game/NPEA00385", sizeof(it[0].path));
    sf_strlcpy(it[0].id, "NPEA00385", sizeof(it[0].id));
    sf_strlcpy(it[0].title, "Ratchet & Clank", sizeof(it[0].title));
    {   /* it had a small PS3 cover and a cover made from it */
        char stem[COVER_PATH_MAX], f[COVER_PATH_MAX + 8];
        memfs_put(COVER_DL_DIR "/NPEA00385.jpg", "x", 1);
        cover_cache_stem("/cache", PLAT_PS2, it[0].path, 0, stem, sizeof(stem));
        snprintf(f, sizeof(f), "%s.cvr", stem);
        memfs_put(f, "x", 1);
        d.item = it; d.n = 1; d.io = &io; d.http = f142_http; d.only_missing = 1;   /* even the start-up check */
        g_142_calls = g_142_index_calls = 0;
        cover_dl_run(&d);
        CHECK(d.finished && it[0].state == DL_GOT && d.n_got == 1 && d.n_console == 1);
        CHECK(memfs_find(COVER_DL_DIR "/NPEA00385_ps2.jpg") != NULL);
        CHECK(memfs_find(COVER_DL_DIR "/NPEA00385.jpg") != NULL);   /* its own cover stays */
        CHECK(memfs_find(f) == NULL);                                 /* the cover made for its PS2 case is made again */
        CHECK(memfs_find(COVER_PS2_INDEX_FILE) != NULL && g_142_index_calls == 1);
    }
    {   /* the next time: it has it, nothing downloaded */
        CoverDl d2;
        memset(&d2, 0, sizeof(d2));
        it[0].state = DL_PENDING;
        d2.item = it; d2.n = 1; d2.io = &io; d2.http = f142_http;
        g_142_calls = 0;
        cover_dl_run(&d2);
        CHECK(it[0].state == DL_HAVE && g_142_calls == 0);
    }
    {   /* not in the list: on to its own console's covers (none here) */
        CoverDl d3;
        memset(&d3, 0, sizeof(d3));
        it[0].state = DL_PENDING;
        sf_strlcpy(it[0].id, "NPEA00999", sizeof(it[0].id));
        sf_strlcpy(it[0].title, "No Such Game", sizeof(it[0].title));
        d3.item = it; d3.n = 1; d3.io = &io; d3.http = f142_http;
        g_142_index_calls = 0;
        cover_dl_run(&d3);
        CHECK(it[0].state != DL_GOT && g_142_index_calls == 0);   /* the kept list is read, not downloaded again */
        CHECK(memfs_find(COVER_DL_DIR "/NPEA00999_ps2.jpg") == NULL);
    }
    memfs_reset();
}

static void test_flow_style(void)
{
    Settings s;
    RowKind rows[MENU_MAX_ROWS];
    char v[48];
    int n, i, at = -1;
    printf("1.4.2: Flow Style\n");
    settings_defaults(&s);
    CHECK(s.flow_style == FLOW_STYLE_AUTO);
    settings_parse_line(&s, "flow_style=2");
    CHECK(s.flow_style == FLOW_STYLE_FLAT);
    settings_parse_line(&s, "flow_style=9");
    CHECK(s.flow_style == FLOW_STYLE_CAROUSEL);            /* kept in range (1.5.0: Carousel is the last) */
    s.flow_style = FLOW_STYLE_AUTO;
    n = menu_group_rows(ROW_FG_GAMES, rows, MENU_MAX_ROWS);
    for (i = 0; i < n; i++) if (rows[i] == ROW_F_FLOW_STYLE) at = i;
    CHECK(at > 0 && rows[at - 1] == ROW_F_CONSOLES);
    CHECK_STR(menu_label(ROW_F_FLOW_STYLE), "Flow Style");
    menu_value_text(ROW_F_FLOW_STYLE, PLAT_PS3, &s, NULL, v, sizeof(v));
    CHECK_STR(v, "Match Background");
    CHECK(menu_change(ROW_F_FLOW_STYLE, PLAT_PS3, +1, &s, NULL) == MENU_FX_CHANGED && s.flow_style == FLOW_STYLE_FLOOR);
    menu_value_text(ROW_F_FLOW_STYLE, PLAT_PS3, &s, NULL, v, sizeof(v));
    CHECK_STR(v, "Floor");
    {   /* the cases stand where it says, whatever the background */
        AppHost host;
        lib_clear(&g_lib);
        memset(&host, 0, sizeof(host));
        app_init(&g_app, &g_lib, &host);
        run_frames(0, LOAD_MIN_TIME + 1.5f);
        g_app.settings.background = BG_AURORA;
        g_app.settings.flow_style = FLOW_STYLE_FLOOR;
        for (i = 0; i < 90; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
        CHECK(layout_floor_k() > 0.999f);
        g_app.settings.flow_style = FLOW_STYLE_FLAT;
        g_app.settings.background = BG_STAGE;
        for (i = 0; i < 90; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
        CHECK(layout_floor_k() < 0.001f);
        g_app.settings.flow_style = FLOW_STYLE_AUTO;
        for (i = 0; i < 90; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
        CHECK(layout_floor_k() > 0.999f);                 /* the Stage: its floor */
    }
}

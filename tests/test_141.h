/* test_141.h - 1.4.1: Category (a game in another console's tab), covers for
 * new games, the Background row's names, the PS3 settings file reader, Saved
 * Sites and button links in the Web tab. Included by test_core.c after
 * test_covers.h (memfs) and test_140.h. */
#include "xreg.h"

/* a small xRegistry.sys: names at 0x10, values at 0x10000 */
static size_t make_xreg(uint8_t *b, size_t cap, const char *const *names, const char *const *vals, int n)
{
    size_t o = 0x10, v = 0x10000;
    int i;
    memset(b, 0, cap);
    for (i = 0; i < n; i++) {
        size_t nl = strlen(names[i]), vl = strlen(vals[i]) + 1;
        unsigned off = (unsigned)(o - 0x10);
        b[o] = 0x12; b[o + 1] = 0x34; b[o + 2] = (uint8_t)(nl >> 8); b[o + 3] = (uint8_t)nl; b[o + 4] = 2;
        memcpy(b + o + 5, names[i], nl);
        o += 5 + nl + 1;
        b[v + 2] = (uint8_t)(off >> 8); b[v + 3] = (uint8_t)off;
        b[v + 6] = (uint8_t)(vl >> 8); b[v + 7] = (uint8_t)vl; b[v + 8] = 2;
        memcpy(b + v + 9, vals[i], vl);
        v += 9 + vl + 1;
    }
    memcpy(b + v, "\xAA\xBB\xCC\xDD\xEE", 5);
    return v + 5;
}

static void test_xreg(void)
{
    static uint8_t b[0x11000];
    static const char *const names[] = { "/setting/user/00000001/browser/cookieMode", "/setting/user/00000001/browser/homeUri",
                                          "/setting/net/httpProxyServer" };
    static const char *const vals[] = { "1", "http://example.org/menu", "proxy.local" };
    char out[128];
    size_t n;
    printf("PS3 settings file\n");
    n = make_xreg(b, sizeof(b), names, vals, 3);
    CHECK(xreg_get_str(b, n, "/browser/homeUri", out, sizeof(out)) == 0);
    CHECK_STR(out, "http://example.org/menu");
    CHECK(xreg_get_str(b, n, "/httpProxyServer", out, sizeof(out)) == 0);
    CHECK_STR(out, "proxy.local");
    CHECK(xreg_get_str(b, n, "/browser/startPage", out, sizeof(out)) == -1 && out[0] == '\0');
    CHECK(xreg_get_str(b, n, "/browser/homeUri", out, 8) == -1);            /* too long for out */
    CHECK(xreg_get_str(b, 0x8000, "/browser/homeUri", out, sizeof(out)) == -1);   /* cut short */
    CHECK(xreg_get_str(NULL, n, "/browser/homeUri", out, sizeof(out)) == -1);
    {   /* an empty home page: none */
        static const char *const v2[] = { "1", "", "proxy.local" };
        n = make_xreg(b, sizeof(b), names, v2, 3);
        CHECK(xreg_get_str(b, n, "/browser/homeUri", out, sizeof(out)) == -1);
    }
}

static void test_category_menu(void)
{
    GameCfg g;
    Settings s;
    const char *const *names = NULL;
    RowKind rows[MENU_MAX_ROWS];
    int cur = -1, n;
    char v[32];
    printf("Category row\n");
    n = menu_rows(PANEL_GAME, PLAT_PS3, rows, MENU_MAX_ROWS);
    CHECK(n >= 5 && rows[0] == ROW_G_LAUNCH && rows[3] == ROW_G_CATEGORY);   /* 1.5.0: after About, Favorite */
    CHECK_STR(menu_label(ROW_G_CATEGORY), "Category");
    memset(&g, 0, sizeof(g));
    settings_defaults(&s);
    CHECK(menu_segments(ROW_G_CATEGORY, PLAT_PS3, &g, &names, &cur) == 3 && cur == PLAT_PS3);
    CHECK_STR(names[0], "PS1");
    CHECK(menu_change(ROW_G_CATEGORY, PLAT_PS3, -1, &s, &g) == MENU_FX_CHANGED && g.category == 1 + PLAT_PS2);
    menu_value_text(ROW_G_CATEGORY, PLAT_PS3, &s, &g, v, sizeof(v));
    CHECK_STR(v, "PS2");
    CHECK(menu_change(ROW_G_CATEGORY, PLAT_PS3, +1, &s, &g) == MENU_FX_CHANGED && g.category == 0);   /* its own: 0 */
    CHECK(menu_change(ROW_G_CATEGORY, PLAT_PS3, +1, &s, &g) == MENU_FX_NONE);                         /* the last one */
    CHECK(menu_change(ROW_G_CATEGORY, PLAT_PS3, 0, &s, &g) == MENU_FX_CHANGED && g.category == 1 + PLAT_PS1);   /* ✖ wraps */
    CHECK(menu_category(PLAT_PS2, NULL) == PLAT_PS2);
    /* stored on its own line; a default game has no lines */
    settings_parse_line(&s, "category 2 BLUS30001");
    CHECK(settings_game_get(&s, "BLUS30001").category == 2 && s.game_count == 1);
    settings_parse_line(&s, "category 9 BLUS30002");                    /* not a console */
    settings_parse_line(&s, "category 1");                              /* no key */
    CHECK(s.game_count == 1);
    g = settings_game_get(&s, "BLUS30001");
    g.category = 0;
    settings_game_set(&s, &g);
    CHECK(s.game_count == 0);
    {   /* lib_move: to another tab, shown again there */
        Library *lib = &g_lib;
        int i;
        lib_clear(lib);
        lib_add(lib, PLAT_PS3, "/dev_hdd0/PS3ISO/A.iso", "A.iso", 1, NULL, 0, 0, 0);
        lib_add(lib, PLAT_PS3, "/dev_hdd0/PS3ISO/B.iso", "B.iso", 1, NULL, 0, 0, 0);
        lib_add(lib, PLAT_PS2, "/dev_hdd0/PS2ISO/C.iso", "C.iso", 1, NULL, 0, 0, 0);
        i = lib_move(lib, PLAT_PS3, 0, PLAT_PS2);
        CHECK(i == 1 && lib->tab[PLAT_PS3].count == 1 && lib->tab[PLAT_PS2].count == 2);
        CHECK(lib->tab[PLAT_PS2].games[1].plat == PLAT_PS2 && lib->tab[PLAT_PS2].games[1].kind == PLAT_PS3);
        CHECK_STR(lib_title(lib, &lib->tab[PLAT_PS3].games[0]), "B");
        CHECK(lib_move(lib, PLAT_PS3, 5, PLAT_PS2) == -1 && lib_move(lib, PLAT_PS3, 0, PLAT_PS3) == -1);
        CHECK(lib_move(lib, PLAT_PS3, 0, TAB_ALL) == -1);
        lib_clear(lib);
    }
}

/* the PS3 tab's Journey shown as a PS2 game, and back */
static void test_category_app(void)
{
    static const char *const kset = "/tmp/cfp141_settings.ini";
    unsigned char sfo[1024];
    size_t n;
    AppHost host;
    int idx;
    const Game *g;
    printf("Category: a game in another console's tab\n");
    remove(kset);
    memfs_reset();
    lib_clear(&g_lib);
    n = make_sfo3(sfo, "HG", "Journey", "NPUA80472");        memfs_put("/dev_hdd0/game/NPUA80472/PARAM.SFO", sfo, (uint32_t)n);
    n = make_sfo3(sfo, "HG", "Flower", "NPUA80083");         memfs_put("/dev_hdd0/game/NPUA80083/PARAM.SFO", sfo, (uint32_t)n);
    n = make_sfo3(sfo, "2P", "Ape Escape 2", "NPUD20372");   memfs_put("/dev_hdd0/game/NPUD20372/PARAM.SFO", sfo, (uint32_t)n);
    memset(&host, 0, sizeof(host));
    host.fs_list = mem_list_dirs;
    host.read_at = mem_read_at;
    host.settings_path = kset;
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(g_lib.tab[PLAT_PS3].count == 2 && g_lib.tab[PLAT_PS2].count == 1);
    idx = lib_find_key(&g_lib, PLAT_PS3, "NPUA80472");
    CHECK(idx >= 0);
    g_app.tab = g_app.tab_prev = PLAT_PS3;
    app_select(&g_app, PLAT_PS3, idx, 0);
    run_frames(0, 0.3f);
    tap(SFB_SQUARE);                                          /* Game Settings */
    CHECK(g_app.panel == PANEL_GAME && g_app.rows[3] == ROW_G_CATEGORY);   /* 1.5.0: after About This Game, Favorite */
    tap(SFB_DOWN); tap(SFB_DOWN); tap(SFB_DOWN);
    tap(SFB_LEFT);                                            /* PS3 -> PS2 */
    CHECK(g_app.panel_cfg.category == 1 + PLAT_PS2);
    CHECK(g_lib.tab[PLAT_PS3].count == 2);                    /* not under the open panel */
    tap(SFB_CIRCLE);
    run_frames(0, 0.6f);
    CHECK(g_lib.tab[PLAT_PS3].count == 1 && g_lib.tab[PLAT_PS2].count == 2);
    CHECK(g_app.tab == PLAT_PS2);                              /* the flow follows it */
    g = app_selected_game(&g_app, PLAT_PS2);
    CHECK(g && strcmp(lib_id(&g_lib, g), "NPUA80472") == 0 && g->plat == PLAT_PS2 && app_game_kind(g) == PLAT_PS3);
    CHECK(settings_game_get(&g_app.settings, "NPUA80472").category == 1 + PLAT_PS2);
    {   /* Game Settings shows what it is (an installed PS3 game: no Emulator row) and where it is */
        int i, emu = 0;
        tap(SFB_SQUARE);
        for (i = 0; i < g_app.nrows; i++) if (g_app.rows[i] == ROW_G_EMULATOR || g_app.rows[i] == ROW_G_PS2CFG) emu = 1;
        CHECK(!emu && g_app.panel_plat == PLAT_PS3);
        CHECK(menu_category(g_app.panel_plat, &g_app.panel_cfg) == PLAT_PS2);
        tap(SFB_CIRCLE);
        run_frames(0, 0.6f);
    }
    /* the next start: it is in the PS2 tab straight away */
    lib_clear(&g_lib);
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(g_lib.tab[PLAT_PS3].count == 1 && g_lib.tab[PLAT_PS2].count == 2);
    idx = lib_find_key(&g_lib, PLAT_PS2, "NPUA80472");
    CHECK(idx >= 0 && idx < g_lib.tab[PLAT_PS2].count && g_lib.tab[PLAT_PS2].games[idx].kind == PLAT_PS3);
    CHECK(lib_find_key(&g_lib, TAB_ALL, "NPUA80472") >= 0);
    /* back to PS3: its own console again, nothing stored */
    g_app.tab = g_app.tab_prev = PLAT_PS2;
    app_select(&g_app, PLAT_PS2, idx, 0);
    run_frames(0, 0.3f);
    tap(SFB_SQUARE);
    tap(SFB_DOWN); tap(SFB_DOWN); tap(SFB_DOWN);
    tap(SFB_RIGHT);
    CHECK(g_app.panel_cfg.category == 0);
    tap(SFB_CIRCLE);
    run_frames(0, 0.6f);
    CHECK(g_lib.tab[PLAT_PS3].count == 2 && g_lib.tab[PLAT_PS2].count == 1 && g_app.tab == PLAT_PS3);
    CHECK(settings_game_get(&g_app.settings, "NPUA80472").category == 0 && g_app.settings.game_count == 0);
    remove(kset);
    memfs_reset();
    lib_clear(&g_lib);
}

static void test_141_misc(void)
{
    char v[64];
    CoverCache cc;
    printf("1.4.1: background names, cover reload\n");
    app_bg_label("web_73ea00bf.jpg", v, sizeof(v));
    CHECK_STR(v, "Downloads");
    app_bg_label("web_00ABCDEF.png", v, sizeof(v));
    CHECK_STR(v, "Downloads");
    app_bg_label("Aurora Lake.jpg", v, sizeof(v));
    CHECK_STR(v, "Picture: Aurora Lake");
    app_bg_label("web_holiday.jpg", v, sizeof(v));             /* the user's own name */
    CHECK_STR(v, "Picture: web_holiday");
    /* a slot showing a picture (a game's XMB icon) is loaded again once its cover is downloaded */
    cc_init(&cc, 8, NULL, NULL);
    cc_update(&cc, 0, 0, 3);
    CHECK(cc.slot[cc_lookup(&cc, 0, 1)].state == CC_READY);
    cc_forget(&cc, 0, 1);
    CHECK(cc_lookup(&cc, 0, 1) < 0);
    cc_update(&cc, 0, 0, 3);
    CHECK(cc_lookup(&cc, 0, 1) >= 0);
}

/* ---- the Web tab: button links, Saved Sites ----------------------------- */
static const char k_menu_page[] =
    "<html><head><title>TOOLS MENU</title></head><body>"
    "<div><button onclick=\"location.href='http://menu.example/a'\">Option A</button>"
    "<button onclick=\"location.href='http://menu.example/b'\">Option B</button></div>"
    "<button onclick=\"window.location = 'c/'\">Option C</button>"
    "<button class=\"x\" onclick=\"location.href='http://menu.example/d'\">Option D</button>"
    "<button onclick=\"document.location.href=&quot;http://menu.example/e&quot;\">Option E</button>"
    "<button onclick=\"location.assign('http://menu.example/f')\">Option F</button>"
    "<button onclick=\"doSomething()\">Not a link</button>"
    "<button onclick=\"location.href='loja'\">Store</button>"
    "<p>MENU FOR THE CONSOLE</p></body></html>";

static int g_wf_writes;
/* a memfs file's text holds needle (the files aren't NUL-terminated) */
static int memfs_has(const char *path, const char *needle)
{
    static char t[8192];
    const MemFile *f = memfs_find(path);
    uint32_t n;
    if (!f) return 0;
    n = f->len < sizeof(t) - 1 ? f->len : (uint32_t)sizeof(t) - 1;
    memcpy(t, f->data, n);
    t[n] = '\0';
    return strstr(t, needle) != NULL;
}
static int wf_read(const char *path, uint8_t *buf, uint32_t cap) { return mem_read_at(NULL, path, 0, buf, cap); }
static int wf_write(const char *path, const void *data, uint32_t len) { g_wf_writes++; return memfs_put(path, data, len) ? 0 : -1; }
static int wf_get(const char *url, const char *headers, uint8_t *buf, uint32_t cap, uint32_t *len,
                  char *final_url, size_t fu_cap, char *ctype, size_t ct_cap)
{
    (void)headers;
    if (strncmp(url, "http://menu.example/", 20) != 0) return 404;
    *len = (uint32_t)sizeof(k_menu_page) - 1;
    if (*len > cap) return WEB_E_BIG;
    memcpy(buf, k_menu_page, *len);
    sf_strlcpy(final_url, url, fu_cap);
    sf_strlcpy(ctype, "text/html; charset=UTF-8", ct_cap);
    return 200;
}
static int wf_decode(const char *path, int max_w, int max_h, int *w, int *h, uint8_t **rgba)
{
    (void)path; (void)max_w; (void)max_h; (void)w; (void)h; (void)rgba;
    return -1;
}

static int web_press(uint32_t b, char *arg, size_t cap)
{
    Input in;
    int ev;
    memset(&in, 0, sizeof(in));
    in.pressed = in.fired = in.held = b;
    ev = web_input(&in, arg, cap);
    web_update(1.0, 1.0f / 60.0f, NULL, 0);
    return ev;
}

static void test_web_141(void)
{
    static uint8_t reg[0x11000];
    static const char *const names[] = { "/setting/user/00000001/browser/homeUri" };
    static const char *const vals[] = { "http://menu.example/" };
    WebHost h;
    WebDoc *d;
    char arg[WEB_URL_MAX], text[64];
    int i, k, ev;
    const MemFile *f;
    printf("Web tab: button links, Saved Sites\n");
    /* buttons that open a page read as links, and a page that is only a menu keeps it */
    d = web_parse_html(k_menu_page, sizeof(k_menu_page) - 1, "http://menu.example/");
    CHECK(d != NULL);
    if (d) {
        CHECK_STR(d->title, "TOOLS MENU");
        CHECK(d->nlinks == 7);
        if (d->nlinks == 7) {
            CHECK_STR(d->str + d->link[0].href, "http://menu.example/a");
            CHECK_STR(d->str + d->link[2].href, "http://menu.example/c/");
            CHECK_STR(d->str + d->link[4].href, "http://menu.example/e");
            CHECK_STR(d->str + d->link[5].href, "http://menu.example/f");
            CHECK_STR(d->str + d->link[6].href, "http://menu.example/loja");
            k = (int)(d->link[1].end - d->link[1].start);
            sf_strlcpy(text, d->text + d->link[1].start, (size_t)k + 1 < sizeof(text) ? (size_t)k + 1 : sizeof(text));
            CHECK_STR(text, "Option B");
        }
        for (i = 0, k = 0; i < d->nblocks; i++)
            if (d->block[i].kind != WB_PIC && strstr(d->text + d->block[i].off, "Not a link")) k++;
        CHECK(k == 0);                                    /* other buttons stay out */
        web_doc_free(d);
    }
    /* Saved Sites: the first time, the PS3 browser's home page */
    memfs_reset();
    memfs_put(XREG_PATH, reg, (uint32_t)make_xreg(reg, sizeof(reg), names, vals, 1));
    memset(&h, 0, sizeof(h));
    h.get = wf_get; h.decode = wf_decode; h.read_file = wf_read; h.write_file = wf_write;
    h.dir = "/web"; h.bg_dir = "/bg"; h.sites_path = "/sites.txt";
    g_wf_writes = 0;
    web_init(&h);
    CHECK(web_sites() == 1);
    CHECK_STR(web_site_url(0), "http://menu.example/");
    CHECK_STR(web_site_title(0), "menu.example");
    f = memfs_find("/sites.txt");
    CHECK(f && f->len > 0 && memfs_has("/sites.txt", "http://menu.example/\tmenu.example\n"));
    /* the start page: down twice to the sites */
    web_home_focus(0, 0);
    web_press(SFB_DOWN, arg, sizeof(arg));
    web_press(SFB_DOWN, arg, sizeof(arg));
    {
        int icons[8];
        const char *labels[8];
        int nb = web_bar(icons, labels, 8);
        CHECK(nb >= 3 && icons[0] == ICON_CROSS && icons[1] == ICON_SQUARE && strcmp(labels[1], "Open in PS3 Browser") == 0);
        CHECK(icons[2] == ICON_TRIANGLE && strcmp(labels[2], "Remove") == 0);
    }
    /* □: the PS3's browser */
    ev = web_press(SFB_SQUARE, arg, sizeof(arg));
    CHECK(ev == WEB_EV_BROWSER);
    CHECK_STR(arg, "http://menu.example/");
    /* ✖: the page in the reader, and the site takes its name */
    ev = web_press(SFB_CROSS, arg, sizeof(arg));
    for (i = 0; i < 4; i++) web_update(1.0, 1.0f / 60.0f, NULL, 0);
    CHECK_STR(web_site_title(0), "TOOLS MENU");
    CHECK(memfs_has("/sites.txt", "\tTOOLS MENU\n"));
    {
        int icons[8];
        const char *labels[8];
        int nb = web_bar(icons, labels, 8), sq = 0;
        for (i = 0; i < nb; i++) if (icons[i] == ICON_SQUARE && strcmp(labels[i], "Saved") == 0) sq = 1;
        CHECK(sq);                                         /* this page is saved */
    }
    /* a link on it: Option A, then □ saves that page (the page is laid out as it's drawn) */
    web_draw(0.0f, 1.0f, 0x3399FFFFu);
    ev = web_press(SFB_CROSS, arg, sizeof(arg));
    for (i = 0; i < 4; i++) web_update(1.0, 1.0f / 60.0f, NULL, 0);
    ev = web_press(SFB_SQUARE, arg, sizeof(arg));
    CHECK(ev == WEB_EV_TOAST && strstr(arg, "Saved to Saved Sites") != NULL);
    CHECK(web_sites() == 2);
    CHECK_STR(web_site_url(1), "http://menu.example/a");
    ev = web_press(SFB_SQUARE, arg, sizeof(arg));
    CHECK(ev == WEB_EV_TOAST && strstr(arg, "already") != NULL && web_sites() == 2);
    /* back home; △ twice removes the second site */
    web_press(SFB_CIRCLE, arg, sizeof(arg));
    web_press(SFB_CIRCLE, arg, sizeof(arg));
    CHECK(web_at_home());
    web_home_focus(2, 1);
    web_press(SFB_TRIANGLE, arg, sizeof(arg));
    CHECK(web_sites() == 2);
    {
        int icons[8];
        const char *labels[8];
        web_bar(icons, labels, 8);
        CHECK(strcmp(labels[2], "Press Again to Remove") == 0);
    }
    web_press(SFB_TRIANGLE, arg, sizeof(arg));
    CHECK(web_sites() == 1);
    CHECK_STR(web_site_url(0), "http://menu.example/");
    CHECK(memfs_has("/sites.txt", "menu.example/\t") && !memfs_has("/sites.txt", "/a\t"));
    /* moving away disarms it: the last site stays after one press here and one there */
    web_press(SFB_TRIANGLE, arg, sizeof(arg));
    web_press(SFB_UP, arg, sizeof(arg));
    web_press(SFB_DOWN, arg, sizeof(arg));
    web_press(SFB_TRIANGLE, arg, sizeof(arg));
    CHECK(web_sites() == 1);
    memfs_reset();
}

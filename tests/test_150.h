/* test_150.h - 1.5.0: Search, Favorites (and the games played lately), About
 * This Game (Wikipedia), Tilted and Carousel. Included by test_core.c after
 * test_142.h (memfs, CHECK, fake_list). */

static void test_search_rank(void)
{
    printf("1.5.0: Search: which titles match, best first\n");
    CHECK(app_search_rank("Ace Combat 04 - Shattered Skies", "ace") == 0);       /* starts with it */
    CHECK(app_search_rank("Ace Combat 04 - Shattered Skies", "ACE  combat") == 0);
    CHECK(app_search_rank("Ace Combat 04 - Shattered Skies", "combat") == 1);    /* a word starts with it */
    CHECK(app_search_rank("Ace Combat 04 - Shattered Skies", "skies 04") == 1);  /* every word, any order */
    CHECK(app_search_rank("Dead Space", "ace") == 2);                            /* only inside a word */
    CHECK(app_search_rank("Okami", "ace") == -1);
    CHECK(app_search_rank("Ratchet & Clank", "ratchet clank") == 0);             /* the & is a space */
    CHECK(app_search_rank("Ratchet & Clank", "ratchet & clank") == 0);
    CHECK(app_search_rank("Grand Theft Auto - San Andreas", "san auto") == 1);
    CHECK(app_search_rank("Grand Theft Auto - San Andreas", "san vice") == -1);  /* every word must be there */
    CHECK(app_search_rank("Demon's Souls", "demons") == -1);                     /* the ' splits the word */
    CHECK(app_search_rank("Demon's Souls", "demon s") == 0);
    CHECK(app_search_rank("Final Fantasy VII", "") == -1);                       /* nothing typed */
    CHECK(app_search_rank("Final Fantasy VII", " - ") == -1);
    CHECK(app_search_rank("", "a") == -1);
    CHECK(app_search_rank("Caf\xC3\xA9 Racer", "caf\xC3\xA9") == 0);            /* UTF-8 kept as it is */
}

static void test_fav_recent_settings(void)
{
    static Settings s, s2;
    static const char *const kset = "/tmp/cfp150_settings.ini";
    GameCfg g;
    int i;
    printf("1.5.0: Favorites and the games played lately (settings)\n");
    settings_defaults(&s);
    CHECK(s.nrecent == 0);
    settings_parse_line(&s, "fav BLUS30443");
    settings_parse_line(&s, "recent SCUS97328");
    settings_parse_line(&s, "recent Okami (USA).iso");
    settings_parse_line(&s, "recent SCUS97328");                 /* twice: once */
    settings_parse_line(&s, "recent ");                          /* nothing */
    settings_parse_line(&s, "fav ");
    CHECK(settings_game_get(&s, "BLUS30443").favorite == 1);
    CHECK(s.game_count == 1);
    CHECK(s.nrecent == 2);
    CHECK_STR(s.recent[0], "SCUS97328");
    CHECK_STR(s.recent[1], "Okami (USA).iso");
    CHECK(settings_recent_index(&s, "Okami (USA).iso") == 1 && settings_recent_index(&s, "BLUS30443") == -1);
    /* a launch puts the game first, once */
    settings_recent_push(&s, "BLUS30443");
    CHECK(s.nrecent == 3 && strcmp(s.recent[0], "BLUS30443") == 0 && strcmp(s.recent[2], "Okami (USA).iso") == 0);
    settings_recent_push(&s, "Okami (USA).iso");
    CHECK(s.nrecent == 3 && strcmp(s.recent[0], "Okami (USA).iso") == 0 && strcmp(s.recent[1], "BLUS30443") == 0 &&
          strcmp(s.recent[2], "SCUS97328") == 0);
    settings_recent_push(&s, "Okami (USA).iso");                 /* already first */
    CHECK(s.nrecent == 3 && strcmp(s.recent[0], "Okami (USA).iso") == 0 && strcmp(s.recent[1], "BLUS30443") == 0);
    settings_recent_push(&s, "");
    settings_recent_push(&s, NULL);
    CHECK(s.nrecent == 3);
    /* the list keeps the newest SET_RECENT_MAX */
    for (i = 0; i < SET_RECENT_MAX + 2; i++) {
        char k[16];
        snprintf(k, sizeof(k), "GAME%02d", i);
        settings_recent_push(&s, k);
    }
    CHECK(s.nrecent == SET_RECENT_MAX);
    CHECK_STR(s.recent[0], "GAME11");
    CHECK_STR(s.recent[SET_RECENT_MAX - 1], "GAME02");
    CHECK(settings_recent_index(&s, "Okami (USA).iso") == -1);
    /* saved and read back the same, newest first */
    remove(kset);
    CHECK(settings_save(&s, kset) == 0);
    settings_defaults(&s2);
    CHECK(settings_load(&s2, kset) == 0);
    CHECK(s2.nrecent == SET_RECENT_MAX);
    for (i = 0; i < SET_RECENT_MAX && i < s2.nrecent; i++) CHECK_STR(s2.recent[i], s.recent[i]);
    CHECK(settings_game_get(&s2, "BLUS30443").favorite == 1);
    /* a favorite alone is kept; turned off, the game has nothing stored */
    g = settings_game_get(&s2, "BLUS30443");
    g.favorite = 0;
    settings_game_set(&s2, &g);
    CHECK(s2.game_count == 0);
    remove(kset);
}

static int rank_by_len(void *ctx, const Library *lib, const Game *g)
{
    size_t n = strlen(lib_title(lib, g));
    (void)ctx;
    return n > 12 ? -1 : n > 5 ? 1 : 0;               /* long names left out; short ones first */
}

static void test_build_ranked(void)
{
    int n;
    printf("1.5.0: a list ranked from every console (Favorites, Search)\n");
    lib_clear(&g_lib);
    lib_add(&g_lib, PLAT_PS2, "Rez", "Rez", 1, NULL, 0, 0, 0);
    lib_add(&g_lib, PLAT_PS2, "Okami", "Okami", 1, NULL, 0, 0, 0);
    lib_add(&g_lib, PLAT_PS2, "Gran Turismo 4", "Gran Turismo 4", 1, NULL, 0, 0, 0);
    lib_add(&g_lib, PLAT_PS1, "Ape Escape", "Ape Escape", 1, NULL, 0, 0, 0);
    lib_add(&g_lib, PLAT_PS3, "Flower", "Flower", 1, NULL, 0, 0, 0);
    lib_add(&g_lib, PLAT_PS3, "Journey", "Journey", 1, NULL, 0, 0, 0);
    n = lib_build_ranked(&g_lib, TAB_FAV, rank_by_len, NULL, 0);
    CHECK(n == 5 && g_lib.tab[TAB_FAV].count == 5);
    if (n == 5) {
        const GameList *gl = &g_lib.tab[TAB_FAV];
        CHECK_STR(lib_title(&g_lib, &gl->games[0]), "Okami");     /* rank 0, A-Z */
        CHECK_STR(lib_title(&g_lib, &gl->games[1]), "Rez");
        CHECK_STR(lib_title(&g_lib, &gl->games[2]), "Ape Escape");/* rank 1, A-Z */
        CHECK_STR(lib_title(&g_lib, &gl->games[3]), "Flower");
        CHECK_STR(lib_title(&g_lib, &gl->games[4]), "Journey");
        CHECK(gl->games[0].plat == PLAT_PS2 && gl->games[2].plat == PLAT_PS1 && gl->games[3].plat == PLAT_PS3);
        CHECK(gl->first[gl->games[0].bucket] == 0);               /* L2/R2 letters work there too */
    }
    CHECK(lib_build_ranked(&g_lib, PLAT_PS2, rank_by_len, NULL, 0) == 0);   /* only the lists of their own */
    CHECK(g_lib.tab[PLAT_PS2].count == 3);
    lib_clear_tab(&g_lib, TAB_FAV);
    CHECK(g_lib.tab[TAB_FAV].count == 0);
    lib_clear(&g_lib);
}

#define JS(lit) lit, sizeof(lit) - 1   /* a string literal and its length */
static void test_details(void)
{
    char url[DETAILS_URL_MAX], page[160], out[64], buf[2048];
    static Details d, d2;
    size_t m;
    static const char k_search[] =
        "{\"batchcomplete\":\"\",\"continue\":{\"sroffset\":5},\"query\":{\"searchinfo\":{\"totalhits\":120},\"search\":["
        "{\"ns\":0,\"title\":\"List of Ace Combat media\",\"pageid\":1},"
        "{\"ns\":0,\"title\":\"Ace Combat (series)\",\"pageid\":2},"
        "{\"ns\":0,\"subtitle\":\"Nope\",\"title\":\"Ace Combat 04: Shattered Skies\",\"pageid\":3},"
        "{\"ns\":0,\"title\":\"Ace Combat 5: The Unsung War\",\"pageid\":4}]}}";
    static const char k_summary[] =
        "{\"type\":\"standard\",\"title\":\"Ace Combat 04: Shattered Skies\",\"displaytitle\":\"<i>Ace Combat 04</i>\","
        "\"titles\":{\"canonical\":\"Ace_Combat_04:_Shattered_Skies\"},\"description\":\"2001 video game\","
        "\"extract\":\"Ace Combat 04 is a 2001 flight video game by Namco \\u2014 for the \\\"PlayStation 2\\\".\\nIt sold well \\ud83c\\udfae.\","
        "\"extract_html\":\"<p>x</p>\"}";
    static const char k_film[] =
        "{\"title\":\"Shattered Skies\",\"description\":\"2010 film\",\"extract\":\"Shattered Skies is a 2010 film.\"}";
    printf("1.5.0: About This Game (Wikipedia)\n");
    /* the look-ups */
    CHECK(details_search_url("Ratchet & Clank", PLAT_PS2, url, sizeof(url)) == 0);
    CHECK(strstr(url, "https://en.wikipedia.org/w/api.php?action=query&list=search&srsearch=") == url);
    CHECK(strstr(url, "srsearch=Ratchet+%26+Clank+video+game+PlayStation+2&") != NULL);
    CHECK(details_search_url("Okami", PLAT_PS1, url, sizeof(url)) == 0 && strstr(url, "Okami+video+game+PlayStation&") != NULL);
    CHECK(details_search_url("Okami", 9, url, sizeof(url)) == 0 && strstr(url, "PlayStation+3") != NULL);
    CHECK(details_search_url("Okami", PLAT_PS2, url, 40) == -1);                   /* too small: no half URL */
    CHECK(details_summary_url("Ace Combat 04: Shattered Skies", url, sizeof(url)) == 0);
    CHECK_STR(url, "https://en.wikipedia.org/api/rest_v1/page/summary/Ace_Combat_04%3A_Shattered_Skies");
    CHECK(details_summary_url("", url, sizeof(url)) == -1);
    CHECK(details_summary_url(NULL, url, sizeof(url)) == -1);
    /* the first page about one game */
    CHECK(details_pick(k_search, sizeof(k_search) - 1, page, sizeof(page)) == 0);
    CHECK_STR(page, "Ace Combat 04: Shattered Skies");
    CHECK(details_pick(JS("{\"query\":{\"search\":[]}}"), page, sizeof(page)) == -1 && page[0] == '\0');
    CHECK(details_pick(JS("{\"error\":\"x\"}"), page, sizeof(page)) == -1);
    /* JSON strings: escapes and UTF-8 */
    CHECK(details_json_str(k_summary, sizeof(k_summary) - 1, "description", out, sizeof(out)) == 0);
    CHECK_STR(out, "2001 video game");
    CHECK(details_json_str(k_summary, sizeof(k_summary) - 1, "title", out, sizeof(out)) == 0);
    CHECK_STR(out, "Ace Combat 04: Shattered Skies");                 /* not "displaytitle" or "titles" */
    CHECK(details_json_str(k_summary, sizeof(k_summary) - 1, "nothing", out, sizeof(out)) == -1 && out[0] == '\0');
    CHECK(details_json_str(JS("{\"a\":\"Caf\\u00e9\"}"), "a", out, 5) == 0 && strlen(out) < 5);   /* cut short, still ends */
    CHECK(details_json_str(JS("{\"a\":\"x\\u12G4y\"}"), "a", out, sizeof(out)) == 0);             /* a bad escape: no crash */
    CHECK(details_json_str(JS("{\"a\":\"open"), "a", out, sizeof(out)) == -1);                    /* never closed */
    /* the summary */
    CHECK(details_parse_summary(k_summary, sizeof(k_summary) - 1, &d) == 0);
    CHECK_STR(d.page, "Ace Combat 04: Shattered Skies");
    CHECK_STR(d.desc, "2001 video game");
    CHECK_STR(d.text, "Ace Combat 04 is a 2001 flight video game by Namco \xE2\x80\x94 for the \"PlayStation 2\". It sold well \xF0\x9F\x8E\xAE.");
    CHECK(details_parse_summary(k_film, sizeof(k_film) - 1, &d2) == -1);        /* a film of the same name */
    CHECK(details_parse_summary(JS("{\"title\":\"X\",\"description\":\"video game\"}"), &d2) == -1);   /* no text */
    /* kept on the drive and read back */
    m = details_format(&d, buf, sizeof(buf));
    CHECK(m > 0 && buf[m - 1] == '\n');
    CHECK(details_parse_cache(buf, m, &d2) == 0);
    CHECK_STR(d2.page, d.page);
    CHECK_STR(d2.desc, d.desc);
    CHECK_STR(d2.text, d.text);
    CHECK(details_parse_cache(JS("page\ndesc\n"), &d2) == -1);                 /* no text */
    CHECK(details_parse_cache(JS("page\n"), &d2) == -1);
    CHECK(details_format(&d, buf, 8) == 7 && strlen(buf) == 7);                /* a small buffer: cut, ended */
}

/* the system keyboard: 1 = open, 2 = done (text), 3 = cancelled */
static int g150_osk_state, g150_osk_opens;
static char g150_osk_text[96];
static int f150_osk_open(const char *title, const char *initial)
{
    (void)title; (void)initial;
    g150_osk_opens++;
    g150_osk_state = 1;
    return 0;
}
static int f150_osk_poll(char *out, size_t cap)
{
    int s = g150_osk_state;
    if (s == 1) return 0;
    g150_osk_state = 0;
    if (s == 2) { snprintf(out, cap, "%s", g150_osk_text); return 1; }
    return -1;
}
static void osk_answer(const char *text)
{
    if (text) { sf_strlcpy(g150_osk_text, text, sizeof(g150_osk_text)); g150_osk_state = 2; }
    else g150_osk_state = 3;
    run_frames(0, 0.3f);
}

static void test_search_app(void)
{
    AppHost host;
    int sel, idx, i;
    printf("1.5.0: START opens Search; its tab comes and goes\n");
    lib_clear(&g_lib);
    memset(&host, 0, sizeof(host));
    host.fs_list = fake_list;
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(g_app.mode == MODE_FLOW && !g_lib.tab[PLAT_PS2].demo);
    tap(SFB_START);                                           /* no keyboard here: a message */
    CHECK(!g_app.osk_search && strstr(g_app.toast, "keyboard") != NULL);

    host.osk_open = f150_osk_open; host.osk_poll = f150_osk_poll;
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(g_app.tab == PLAT_PS2 && g_lib.tab[TAB_SEARCH].count == 0);
    g150_osk_opens = 0;
    tap(SFB_START);
    CHECK(g_app.osk_search && g150_osk_opens == 1);
    sel = g_app.view[PLAT_PS2].sel;
    tap(SFB_RIGHT); tap(SFB_TRIANGLE);                        /* the keyboard has the pad */
    run_frames(SFB_CIRCLE, 3.0f);                             /* holding O doesn't leave the app */
    CHECK(g_app.view[PLAT_PS2].sel == sel && g_app.panel == PANEL_NONE && g_app.mode == MODE_FLOW && !g_app.exiting);
    osk_answer("  II ");
    CHECK(!g_app.osk_search);
    CHECK_STR(g_app.search_q, "II");
    CHECK(g_app.tab == TAB_SEARCH && g_app.sect == SECT_GAMES && app_bar_current(&g_app) == BAR_SEARCH);
    CHECK(g_lib.tab[TAB_SEARCH].count == 2);
    if (g_lib.tab[TAB_SEARCH].count == 2) {
        CHECK_STR(lib_title(&g_lib, &g_lib.tab[TAB_SEARCH].games[0]), "God of War II");               /* a word starts with it */
        CHECK_STR(lib_title(&g_lib, &g_lib.tab[TAB_SEARCH].games[1]), "Final Fantasy VII (Disc 1)");  /* inside a word */
        CHECK(g_lib.tab[TAB_SEARCH].games[0].plat == PLAT_PS2 && g_lib.tab[TAB_SEARCH].games[1].plat == PLAT_PS1);
    }
    CHECK(strstr(g_app.toast, "2 games found") != NULL);
    CHECK(app_bar_pos(&g_app, BAR_SEARCH) < app_bar_pos(&g_app, BAR_FAV) &&
          app_bar_pos(&g_app, BAR_FAV) < app_bar_pos(&g_app, PLAT_PS1));   /* the magnifier, the star, then the consoles */
    for (i = 0; i < 10; i++) ui_draw(&g_app);
    /* nothing found: a message, the last results stay */
    tap(SFB_START);
    osk_answer("zzzz");
    CHECK(strstr(g_app.toast, "No games match") != NULL);
    CHECK_STR(g_app.search_q, "II");
    CHECK(g_lib.tab[TAB_SEARCH].count == 2 && g_app.tab == TAB_SEARCH);
    /* cancelled: nothing changes */
    tap(SFB_START);
    osk_answer(NULL);
    CHECK(!g_app.osk_search && g_lib.tab[TAB_SEARCH].count == 2 && g_app.tab == TAB_SEARCH);
    /* the right words: one game */
    tap(SFB_START);
    osk_answer("Gran");
    CHECK(g_lib.tab[TAB_SEARCH].count == 1 && strstr(g_app.toast, "1 game found") != NULL);
    /* L1 / R1 from there: the star, then the consoles */
    tap(SFB_R1); run_frames(0, 0.5f);
    CHECK(g_app.tab == TAB_FAV);
    tap(SFB_R1); run_frames(0, 0.5f);
    CHECK(g_app.tab == PLAT_PS1);
    tap(SFB_L1); run_frames(0, 0.5f);
    tap(SFB_L1); run_frames(0, 0.5f);
    CHECK(g_app.tab == TAB_SEARCH);
    /* nothing typed: the Search tab goes, the star is shown */
    tap(SFB_START);
    osk_answer("");
    CHECK(g_app.search_q[0] == '\0' && g_lib.tab[TAB_SEARCH].count == 0 && g_app.tab == TAB_FAV);
    tap(SFB_L1); run_frames(0, 0.5f);
    CHECK(g_app.tab == TAB_FAV);                              /* the star is the first */
    for (i = 0; i < 10; i++) ui_draw(&g_app);

    /* Favorites: Game Settings > Favorite */
    tap(SFB_R1); run_frames(0, 0.5f);
    tap(SFB_R1); run_frames(0, 0.5f);
    CHECK(g_app.tab == PLAT_PS2);
    idx = idx_of(PLAT_PS2, "Okami");
    app_select(&g_app, PLAT_PS2, idx, 0);
    run_frames(0, 0.3f);
    tap(SFB_SQUARE);
    CHECK(g_app.panel == PANEL_GAME && g_app.nrows > 3);
    CHECK(g_app.rows[0] == ROW_G_LAUNCH && g_app.rows[1] == ROW_G_DETAILS && g_app.rows[2] == ROW_G_FAVORITE &&
          g_app.rows[3] == ROW_G_CATEGORY);
    tap(SFB_DOWN); tap(SFB_DOWN); tap(SFB_RIGHT);
    CHECK(g_app.panel_cfg.favorite == 1);
    tap(SFB_CIRCLE); run_frames(0, 0.6f);
    CHECK(g_lib.tab[TAB_FAV].count == 1);
    if (g_lib.tab[TAB_FAV].count == 1) CHECK_STR(lib_title(&g_lib, &g_lib.tab[TAB_FAV].games[0]), "Okami");
    CHECK(g_app.tab == PLAT_PS2 && app_selected_game(&g_app, PLAT_PS2) == &g_lib.tab[PLAT_PS2].games[idx]);
    /* About This Game: the card; no network here */
    tap(SFB_SQUARE);
    tap(SFB_DOWN); tap(SFB_CROSS);
    CHECK(g_app.about && g_app.card == CARD_DETAILS && g_app.det_state == DET_OFFLINE);
    for (i = 0; i < 30; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
    tap(SFB_CIRCLE); run_frames(0, 0.5f);
    CHECK(!g_app.about && g_app.panel == PANEL_GAME);
    tap(SFB_CIRCLE); run_frames(0, 0.6f);
    CHECK(g_app.panel == PANEL_NONE);
    lib_clear(&g_lib);
}

static void test_fav_recent_app(void)
{
    static const char *const kset = "/tmp/cfp150_app.ini";
    AppHost host;
    char k_okami[SET_KEY_MAX], k_ico[SET_KEY_MAX], k_rez[SET_KEY_MAX];
    printf("1.5.0: the star tab: favorites A-Z, then the games played lately\n");
    remove(kset);
    lib_clear(&g_lib);
    memset(&host, 0, sizeof(host));
    host.fs_list = fake_list;
    host.settings_path = kset;
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(g_lib.tab[TAB_FAV].count == 0);
    sf_strlcpy(k_okami, lib_key(&g_lib, &g_lib.tab[PLAT_PS2].games[idx_of(PLAT_PS2, "Okami")]), sizeof(k_okami));
    sf_strlcpy(k_ico, lib_key(&g_lib, &g_lib.tab[PLAT_PS2].games[idx_of(PLAT_PS2, "Ico")]), sizeof(k_ico));
    sf_strlcpy(k_rez, lib_key(&g_lib, &g_lib.tab[PLAT_PS2].games[idx_of(PLAT_PS2, "Rez")]), sizeof(k_rez));
    {
        GameCfg g = settings_game_get(&g_app.settings, k_okami);
        g.favorite = 1;
        settings_game_set(&g_app.settings, &g);
    }
    settings_recent_push(&g_app.settings, k_ico);
    settings_recent_push(&g_app.settings, k_okami);       /* a favorite too: once, with the favorites */
    settings_recent_push(&g_app.settings, k_rez);
    CHECK(settings_save(&g_app.settings, kset) == 0);
    lib_clear(&g_lib);
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(g_lib.tab[TAB_FAV].count == 3);
    if (g_lib.tab[TAB_FAV].count == 3) {
        CHECK_STR(lib_title(&g_lib, &g_lib.tab[TAB_FAV].games[0]), "Okami");
        CHECK_STR(lib_title(&g_lib, &g_lib.tab[TAB_FAV].games[1]), "Rez");   /* played last */
        CHECK_STR(lib_title(&g_lib, &g_lib.tab[TAB_FAV].games[2]), "Ico");
    }
    remove(kset);
    lib_clear(&g_lib);
}

static void test_flow_3d(void)
{
    AppHost host;
    char v[48];
    Settings s;
    int i, st;
    long v0;
    extern long g_null_vertices;
    printf("1.5.0: Flow Style: Tilted and Carousel\n");
    settings_defaults(&s);
    settings_parse_line(&s, "flow_style=3");
    CHECK(s.flow_style == FLOW_STYLE_TILTED);
    settings_parse_line(&s, "flow_style=4");
    CHECK(s.flow_style == FLOW_STYLE_CAROUSEL);
    menu_value_text(ROW_F_FLOW_STYLE, PLAT_PS3, &s, NULL, v, sizeof(v));
    CHECK_STR(v, "Carousel");
    menu_change(ROW_F_FLOW_STYLE, PLAT_PS3, +1, &s, NULL);
    CHECK(s.flow_style == FLOW_STYLE_CAROUSEL);                 /* the last: no wrap */
    s.flow_style = FLOW_STYLE_FLAT;
    CHECK(menu_change(ROW_F_FLOW_STYLE, PLAT_PS3, +1, &s, NULL) == MENU_FX_CHANGED && s.flow_style == FLOW_STYLE_TILTED);
    menu_value_text(ROW_F_FLOW_STYLE, PLAT_PS3, &s, NULL, v, sizeof(v));
    CHECK_STR(v, "Tilted");
    /* drawn still and while moving, every style, with no floor */
    lib_clear(&g_lib);
    memset(&host, 0, sizeof(host));
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    for (st = FLOW_STYLE_TILTED; st <= FLOW_STYLE_CAROUSEL; st++) {
        g_app.settings.flow_style = st;
        for (i = 0; i < 60; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
        CHECK(layout_floor_k() < 0.001f);
        v0 = g_null_vertices;
        ui_draw(&g_app);
        CHECK(g_null_vertices - v0 > 500);
        tap(SFB_RIGHT);
        for (i = 0; i < 12; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
        run_frames(SFB_STICK_RIGHT, 0.6f);                      /* fast */
        for (i = 0; i < 12; i++) { ui_draw(&g_app); run_frames(SFB_STICK_LEFT, 1.0f / 60.0f); }
        run_frames(0, 0.6f);
    }
    g_app.settings.flow_style = FLOW_STYLE_AUTO;
}

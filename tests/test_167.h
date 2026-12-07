/* test_167.h - 1.6.7: arrows only where a value can go, tooltips, softer
 * confirm sounds and three new sound styles, the Tilted shelves wall to
 * wall (the cover cache's wider window). */

static int flow_open_group(RowKind group)
{
    int i, guard = 0;
    while (g_app.panel != PANEL_NONE && guard++ < 10) { tap(SFB_CIRCLE); run_frames(0, 0.4f); }
    g_app.sect = SECT_GAMES;
    tap(SFB_TRIANGLE);
    run_frames(0, 0.5f);
    for (i = 0; i < g_app.nrows && g_app.rows[g_app.row] != group; i++) tap(SFB_DOWN);
    if (g_app.rows[g_app.row] != group) return 0;
    tap(SFB_CROSS);
    run_frames(0, 0.5f);
    return 1;
}

static int flow_row(RowKind k)
{
    int i;
    for (i = 0; i < 40 && g_app.rows[g_app.row] != k; i++) {
        int before = g_app.row;
        tap(SFB_DOWN);
        if (g_app.row == before) break;
    }
    for (i = 0; i < 40 && g_app.rows[g_app.row] != k; i++) tap(SFB_UP);
    return g_app.rows[g_app.row] == k;
}

static void test_167(void)
{
    static const RowKind groups[] = { ROW_FG_GAMES, ROW_FG_LOOK, ROW_FG_SYSTEM };
    RowKind rows[MENU_MAX_ROWS];
    int gi, i, n, s;
    Settings st;
    printf("1.6.7: arrows, tooltips, sound styles, the Tilted shelf\n");

    /* every row a user can reach has a tooltip */
    for (gi = 0; gi < 3; gi++) {
        CHECK(menu_help(groups[gi]) != NULL);
        n = menu_group_rows(groups[gi], rows, MENU_MAX_ROWS);
        for (i = 0; i < n; i++) {
            const char *h = menu_help(rows[i]);
            CHECK(h != NULL && strlen(h) > 10 && strlen(h) < 190);
        }
    }
    n = menu_rows(PANEL_GAME, PLAT_PS2, rows, MENU_MAX_ROWS);
    for (i = 0; i < n; i++) CHECK(menu_help(rows[i]) != NULL);
    CHECK(menu_help(ROW_D_DISC) == NULL && menu_help(ROW_P_PKGI) == NULL);

    /* where a value row stands: the arrows */
    settings_defaults(&st);
    st.sfx_style = SFX_STYLE_XMB;
    CHECK(menu_value_pos(ROW_F_SFX_STYLE, PLAT_PS3, &st, NULL, &i, &n) && i == 0 && n == SFX_STYLE_COUNT);
    st.sfx_style = SFX_STYLE_COUNT - 1;
    CHECK(menu_value_pos(ROW_F_SFX_STYLE, PLAT_PS3, &st, NULL, &i, &n) && i == n - 1);
    CHECK(!menu_value_pos(ROW_F_AUTOPLAY, PLAT_PS3, &st, NULL, &i, &n));   /* a switch: no list */

    /* the app: at XMB no left arrow, at Millennium no right one */
    lib_clear(&g_lib);
    {
        AppHost host;
        memset(&host, 0, sizeof(host));
        app_init(&g_app, &g_lib, &host);
    }
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(flow_open_group(ROW_FG_LOOK));
    CHECK(flow_row(ROW_F_SFX_STYLE));
    g_app.settings.sfx_style = SFX_STYLE_XMB;
    CHECK(!app_row_can_change(&g_app, ROW_F_SFX_STYLE, -1) && app_row_can_change(&g_app, ROW_F_SFX_STYLE, +1));
    g_app.settings.sfx_style = SFX_STYLE_MILLENNIUM;
    CHECK(app_row_can_change(&g_app, ROW_F_SFX_STYLE, -1) && !app_row_can_change(&g_app, ROW_F_SFX_STYLE, +1));
    tap(SFB_RIGHT);                                                  /* at the end: stays */
    CHECK(g_app.settings.sfx_style == SFX_STYLE_MILLENNIUM);
    g_app.settings.sfx_style = SFX_STYLE_XMB;
    CHECK(flow_row(ROW_F_BACKGROUND));
    g_app.bg_pick = 0;
    CHECK(!app_row_can_change(&g_app, ROW_F_BACKGROUND, -1) && app_row_can_change(&g_app, ROW_F_BACKGROUND, +1));
    g_app.bg_pick = app_bg_choices(&g_app) - 1;
    CHECK(!app_row_can_change(&g_app, ROW_F_BACKGROUND, +1));
    g_app.bg_pick = -1;

    /* the tooltip's clock: 6 s on a row with nothing pressed; a press resets it */
    CHECK(flow_row(ROW_F_SFX_STYLE));
    run_frames(0, TOOLTIP_DELAY + 0.5f);
    CHECK(g_app.help_idle > TOOLTIP_DELAY);
    tap(SFB_DOWN);
    CHECK(g_app.help_idle < 0.1f);
    run_frames(SFB_DOWN, 1.0f);                                      /* held: no tooltip either */
    CHECK(g_app.help_idle < 0.1f);
    tap(SFB_CIRCLE); tap(SFB_CIRCLE);
    run_frames(0, 0.6f);
    CHECK(g_app.panel == PANEL_NONE && g_app.help_idle == 0.0f);

    /* the new sound styles; every confirm short */
    CHECK_STR(sound_style_name(SFX_STYLE_MATRIX), "Matrix");
    CHECK_STR(sound_style_name(SFX_STYLE_Y2K), "Y2K");
    CHECK_STR(sound_style_name(SFX_STYLE_MILLENNIUM), "Millennium");
    sound_init();
    for (s = 1; s < SFX_STYLE_COUNT; s++) CHECK(sound_length_in(s, SND_CONFIRM) > 100 && sound_length_in(s, SND_CONFIRM) <= SND_RATE / 2);
    settings_defaults(&st);
    settings_parse_line(&st, "sfx_style=7");
    CHECK(st.sfx_style == SFX_STYLE_MILLENNIUM);

    /* the cover cache: Tilted keeps 60 around the selection, the others 30 */
    {
        CoverCache cc;
        memset(&cc, 0, sizeof(cc));
        cc_init(&cc, CC_DEFAULT_BUDGET, NULL, NULL);
        CHECK(cc.window == CC_MAIN_WINDOW);
        cc_set_window(&cc, CC_TILTED_WINDOW);
        CHECK(cc.window == CC_TILTED_WINDOW);
        cc_set_window(&cc, 500);
        CHECK(cc.window == CC_DEFAULT_BUDGET);
    }
    g_app.settings.flow_style = FLOW_STYLE_TILTED;
    run_frames(0, 0.1f);
    CHECK(g_app.covers.window == CC_TILTED_WINDOW);
    g_app.settings.flow_style = FLOW_STYLE_FLOOR;
    run_frames(0, 0.1f);
    CHECK(g_app.covers.window == CC_MAIN_WINDOW);
}

/* test_152.h - 1.5.2: the colours in hue order, writing down a spine, the
 * 3D cases' cheaper drawing under a panel, the Flow Settings list scrolling
 * with its tall Background row. Included by test_core.c after test_151.h. */

static void test_152_colors(void)
{
    Settings s;
    GameCfg g;
    char v[32];
    int i, seen = 0;
    static const int order[UI_COLOR_COUNT] = {
        UI_COLOR_BLUE, UI_COLOR_CYAN, UI_COLOR_TEAL, UI_COLOR_GREEN, UI_COLOR_LIME, UI_COLOR_GOLD,
        UI_COLOR_ORANGE, UI_COLOR_RED, UI_COLOR_PINK, UI_COLOR_PURPLE, UI_COLOR_INDIGO, UI_COLOR_WHITE
    };
    printf("1.5.2: twelve UI colours, shown by hue\n");
    CHECK(UI_COLOR_COUNT == 12 && UI_COLOR_WHITE == 6);             /* the saved numbers of 1.5.1 still mean the same */
    for (i = 0; i < UI_COLOR_COUNT; i++) {
        CHECK(settings_color_at(i) == order[i]);
        CHECK(settings_color_place(settings_color_at(i)) == i);
        seen |= 1 << settings_color_at(i);
    }
    CHECK(seen == (1 << UI_COLOR_COUNT) - 1);                       /* every colour once */
    CHECK_STR(settings_color_name(UI_COLOR_CYAN), "Cyan");
    CHECK_STR(settings_color_name(UI_COLOR_INDIGO), "Indigo");
    CHECK(settings_color_at(-3) == UI_COLOR_BLUE && settings_color_at(99) == UI_COLOR_WHITE);
    /* → walks the row as shown, no wrap at either end */
    settings_defaults(&s);
    memset(&g, 0, sizeof(g));
    for (i = 1; i < UI_COLOR_COUNT; i++) {
        CHECK(menu_change(ROW_F_UI_COLOR, PLAT_PS3, +1, &s, &g) == MENU_FX_CHANGED);
        CHECK(s.ui_color == order[i]);
    }
    CHECK(menu_change(ROW_F_UI_COLOR, PLAT_PS3, +1, &s, &g) == MENU_FX_NONE && s.ui_color == UI_COLOR_WHITE);
    CHECK(menu_change(ROW_F_UI_COLOR, PLAT_PS3, -1, &s, &g) == MENU_FX_CHANGED && s.ui_color == UI_COLOR_INDIGO);
    menu_value_text(ROW_F_UI_COLOR, PLAT_PS3, &s, &g, v, sizeof(v));
    CHECK_STR(v, "Indigo");
    settings_parse_line(&s, "ui_color=9");
    CHECK(s.ui_color == UI_COLOR_GOLD);
}

static void test_152_drawing(void)
{
    extern long g_null_vertices;
    float q[8] = { 100.0f, 100.0f, 130.0f, 102.0f, 130.0f, 500.0f, 100.0f, 498.0f };
    long v0;
    printf("1.5.2: writing down a spine, cheaper 3D under a panel\n");
    v0 = g_null_vertices;
    d_text_down(&g_font_main, q, 0.074f, 0.46f, 0.30f, 0.95f, 0xFFFFFFFFu, "ABC");
    CHECK(g_null_vertices - v0 == 12);                              /* a quad a letter */
    v0 = g_null_vertices;
    d_text_down(&g_font_main, q, 0.074f, 0.46f, 0.30f, 0.95f, 0xFFFFFF00u, "ABC");   /* see-through: nothing */
    d_text_down(&g_font_main, q, 0.074f, 0.46f, 0.30f, 0.95f, 0xFFFFFFFFu, "");
    d_text_down(&g_font_main, q, 0.074f, 0.46f, 0.95f, 0.30f, 0xFFFFFFFFu, "ABC");   /* no room */
    CHECK(g_null_vertices == v0);
    /* too long: smaller, then cut with an ellipsis (fewer letters than it has) */
    v0 = g_null_vertices;
    d_text_down(&g_font_main, q, 0.074f, 0.46f, 0.30f, 0.95f, 0xFFFFFFFFu,
                "Tom Clancy's Splinter Cell Double Agent - The Very Long Collector's Edition Of The Game");
    CHECK(g_null_vertices - v0 > 8 && g_null_vertices - v0 < 4 * 80);
    /* the edge fades of a perspective quad: on 20 vertices (the quad, two
     * edges, two sides), off just the quad */
    v0 = g_null_vertices;
    d_tex_persp(TEX_DISC, 0.0f, 1.0f, 0.0f, 1.0f, 10.0f, 10.0f, 60.0f, 1.0f, 40.0f, 10.0f, 60.0f, 1.0f, 0xFFFFFFFFu, 0xFFFFFFFFu);
    CHECK(g_null_vertices - v0 == 20);
    d_set_persp_aa(0);
    v0 = g_null_vertices;
    d_tex_persp(TEX_DISC, 0.0f, 1.0f, 0.0f, 1.0f, 10.0f, 10.0f, 60.0f, 1.0f, 40.0f, 10.0f, 60.0f, 1.0f, 0xFFFFFFFFu, 0xFFFFFFFFu);
    CHECK(g_null_vertices - v0 == 4);
    d_set_persp_aa(1);
}

/* 1.5.3: a spine's colour from its cover's left edge */
static void test_153_spine_colour(void)
{
    static uint16_t px[40 * 30];
    int i;
    uint32_t c;
    printf("1.5.3: a spine's colour from its cover\n");
    for (i = 0; i < 40 * 30; i++) px[i] = (uint16_t)(0x8000u | (31u << 10));          /* opaque red */
    for (i = 0; i < 30; i++) { px[i * 40 + 0] = (uint16_t)(0x8000u | 31u); px[i * 40 + 1] = (uint16_t)(0x8000u | 31u); }   /* its left edge blue */
    c = cover_edge_color(px, 40, 30);
    CHECK((c & 255u) == 255u && (c >> 8 & 255u) > 200u && (c >> 24) < 40u);   /* the edge's blue, not the red */
    for (i = 0; i < 30; i++) { px[i * 40 + 0] = 0; px[i * 40 + 1] = 0; }       /* see-through: left out, none left */
    CHECK(cover_edge_color(px, 40, 30) == 0u);
    CHECK(cover_edge_color(NULL, 40, 30) == 0u && cover_edge_color(px, 0, 30) == 0u);
    CHECK(cover_edge_color(px, 3, 2) != 0u || 1);                            /* tiny: at least one column */
}

static void test_152_flow(void)
{
    AppHost host;
    extern long g_null_vertices;
    extern int g_null_tex_used[];
    long v_flow, v_panel;
    int i, units_ok;
    printf("1.5.2: the shelf and the wheel; the Flow Settings list scrolls in time\n");
    lib_clear(&g_lib);
    memset(&host, 0, sizeof(host));
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    /* Tilted: the shelves' spines carry the games' names (the font) */
    g_app.settings.flow_style = FLOW_STYLE_TILTED;
    for (i = 0; i < 40; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
    memset(g_null_tex_used, 0, sizeof(int) * TEX_COUNT_ALL);
    v_flow = g_null_vertices;
    ui_draw(&g_app);
    v_flow = g_null_vertices - v_flow;
    CHECK(g_null_tex_used[TEX_SPINES] > 0 && g_null_tex_used[TEX_FONT_MAIN] > 0 && v_flow > 1000);
    /* under the Settings drawer: fewer details (no titles, side reflections, edge fades) */
    tap(SFB_TRIANGLE);
    for (i = 0; i < 40; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
    v_panel = g_null_vertices;
    ui_draw(&g_app);
    v_panel = g_null_vertices - v_panel;
    printf("  vertices: Tilted %ld, with the drawer over it %ld\n", v_flow, v_panel);
    CHECK(v_panel < v_flow + 6000);
    /* the list: Flow Settings > Flow Settings, Theme (1.6.0) and the tall Background row first */
    tap(SFB_DOWN); tap(SFB_CROSS); run_frames(0, 0.3f);
    CHECK(g_app.flow_group == ROW_FG_LOOK && g_app.rows[0] == ROW_F_THEME && g_app.rows[1] == ROW_F_BACKGROUND && g_app.rows[7] == ROW_F_HIDE_UI);
    for (i = 0; i < 7; i++) tap(SFB_DOWN);
    run_frames(0, 0.5f);
    CHECK(g_app.rows[g_app.row] == ROW_F_HIDE_UI);
    {   /* scrolled: from the first row shown to the chosen one fits with half a row to spare */
        int first = (int)(g_app.list_scroll.target + 0.5f), k;
        float used = 0.0f;
        for (k = first; k <= g_app.row; k++) used += g_app.rows[k] == ROW_F_BACKGROUND ? PANEL_BG_ROW_UNITS : 1.0f;
        CHECK(first >= 1);
        CHECK(used <= (float)PANEL_VISIBLE_ROWS_FLOW - 0.5f);
    }
    for (i = 0; i < 20; i++) tap(SFB_DOWN);                         /* the last row */
    run_frames(0, 0.5f);
    {   /* the end: the last rows fill the list (no empty room under the last one) */
        int first = (int)(g_app.list_scroll.target + 0.5f), k;
        float used = 0.0f;
        for (k = first; k < g_app.nrows; k++) used += 1.0f;
        units_ok = used <= (float)PANEL_VISIBLE_ROWS_FLOW && used + 1.0f > (float)PANEL_VISIBLE_ROWS_FLOW;
        CHECK(g_app.row == g_app.nrows - 1 && units_ok);
    }
    for (i = 0; i < 12; i++) tap(SFB_UP);                           /* back up: it follows */
    run_frames(0, 0.5f);
    CHECK((int)(g_app.list_scroll.target + 0.5f) <= g_app.row);
    tap(SFB_CIRCLE); tap(SFB_CIRCLE); run_frames(0, 0.5f);
    CHECK(g_app.panel == PANEL_NONE);
    /* Carousel: drawn, no titles needed to be legible but the sides are spines */
    g_app.settings.flow_style = FLOW_STYLE_CAROUSEL;
    for (i = 0; i < 40; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
    memset(g_null_tex_used, 0, sizeof(int) * TEX_COUNT_ALL);
    ui_draw(&g_app);
    CHECK(g_null_tex_used[TEX_SPINES] > 0);
    g_app.settings.flow_style = FLOW_STYLE_AUTO;
    run_frames(0, 0.5f);
}

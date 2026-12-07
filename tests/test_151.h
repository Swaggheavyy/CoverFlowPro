/* test_151.h - 1.5.1: the case sides and the DualShock 3 picture, the
 * anti-aliased polygon, the Controls mapping kept out of menus and its
 * Keep / Undo question, the 3D cases drawn. Included by test_core.c after
 * test_150.h (CHECK, tap, run_frames, flow_goto, fake_list). */

static void test_151_art(void)
{
    static unsigned char rgba[512 * 1024 * 4], text[512 * 1024];   /* 1.5.2: seven sides; 1.5.3: 64 x 1024 each; 1.5.4: eight */
    extern long g_null_vertices;
    float u0, u1, xs[3] = { 10.0f, 50.0f, 30.0f }, ys[3] = { 10.0f, 10.0f, 40.0f };
    long v0;
    int i, ok;
    unsigned char *big;
    printf("1.5.1: case sides, the DualShock 3, anti-aliased polygons\n");
    /* the sides: eight of them (1.5.2: + the PS3 and PS1 clear edges; 1.5.4: + the PS3 case over a printed spine), 64 x 1024 */
    CHECK(g_spines.w * g_spines.count == 512 && g_spines.h == 1024 && g_spines.count == SPINE_COUNT);
    CHECK(spines_make(rgba, text, sizeof(rgba)) == 0);
    CHECK(spines_make(rgba, text, 100) == -1);                      /* too small: refused */
    {
#define SPX(y, side, x) (rgba + ((size_t)(y) * 512 + (size_t)((side) * 64 + (x))) * 4)
        const unsigned char *ps2 = SPX(600, SPINE_PS2, 32), *shade = SPX(600, SPINE_SHADE, 32);
        const unsigned char *ps3paper = SPX(800, SPINE_PS3, 32), *ps3band = SPX(150, SPINE_PS3, 4), *ps3clear = SPX(8, SPINE_PS3, 20);
        const unsigned char *blue = SPX(600, SPINE_EDGE_PS3, 12), *tray = SPX(600, SPINE_EDGE_PS1, 32);
        const unsigned char *corner = SPX(0, SPINE_PS2, 0), *rim = SPX(600, SPINE_PS2, 0);
        CHECK(ps2[3] == 255 && ps2[0] < 60);                         /* a dark, solid DVD spine */
        CHECK(shade[3] < 60);                                        /* see-through in its middle */
        CHECK(ps3band[3] == 255 && ps3band[0] < 40);                 /* PS3: the paper's black band */
        CHECK(ps3paper[3] < 90);                                     /* below it the game's own colour shows (1.5.3) */
        /* 1.6.3: the case's clear top: the front picture's grey (128 at 57%), not lighter */
        CHECK(ps3clear[3] > 130 && ps3clear[3] < 160 && ps3clear[0] > 70 && ps3clear[0] < 175 && ps3clear[0] == ps3clear[2]);
        CHECK(blue[3] < 140 && blue[2] > blue[0]);                   /* a Blu-ray case's edge: clear (1.5.5: colourless, a touch cool) */
        {   /* 1.5.5: the thin red line under the band */
            const unsigned char *red = SPX((int)(SPINE_PS3_TOP * 1024 + 0.5f) + (int)(SPINE_PS3_BAND * 1024 + 0.5f) + 1, SPINE_PS3, 32);
            CHECK(red[0] > 150 && red[1] < 60 && red[3] == 255);
        }
        CHECK(tray[3] > 200 && tray[0] < 40);                        /* a jewel case's: the black tray inside */
        CHECK(corner[3] == 255);                                     /* 1.5.4: square: the case model rounds the case */
        CHECK(SPX(600, SPINE_PS3_CASE, 32)[3] < 60 && SPX(8, SPINE_PS3_CASE, 32)[3] > 60);   /* over a printed spine: clear, blue ends */
        CHECK(rim[0] > ps2[0]);                                      /* and a bright rim along each edge */
#undef SPX
    }
    for (i = 0, ok = 0; i < 512 * 240; i++) if (text[i] > 200) ok++;
    CHECK(ok > 200);                                                 /* the writing is there */
    spines_u(SPINE_PS1, &u0, &u1);
    CHECK(u0 > 0.0f && u1 < 0.2f && u1 > u0);
    spines_u(99, &u0, &u1);                                          /* out of range: the edge */
    CHECK(u0 > 0.37f && u1 < 0.50f);                               /* 1.5.4: eight sides, SPINE_EDGE the fourth */
    /* the DualShock 3: its picture decodes, every button is on it */
    CHECK(g_ds3.w == 682 && g_ds3.h == 433);
    big = (unsigned char *)malloc((size_t)g_ds3.w * g_ds3.h * 8u);
    CHECK(big != NULL);
    if (big) {
        unsigned n = (unsigned)(g_ds3.w * g_ds3.h) * 4u;
        CHECK(ds3_decode_rgba(big, big + n, n) == 0);
        CHECK(ds3_decode_rgba(big, big + n, 16) == -1);
        CHECK(big[3] == 0);                                          /* a see-through corner */
        {   /* the middle of the body is solid */
            const unsigned char *p = big + ((size_t)(g_ds3.h / 2) * (size_t)g_ds3.w + (size_t)(g_ds3.w / 2)) * 4u;
            CHECK(p[3] == 255);
        }
        free(big);
    }
    for (i = 0; i < CTL_COUNT; i++)
        CHECK(g_ds3.spot[i][0] > 0.0f && g_ds3.spot[i][0] < 1.0f && g_ds3.spot[i][1] >= 0.0f && g_ds3.spot[i][1] < 1.0f &&
              g_ds3.spot[i][2] > 0.01f && g_ds3.spot[i][2] < 0.2f);
    CHECK(g_ds3.spot[CTL_CROSS][1] > g_ds3.spot[CTL_TRIANGLE][1]);           /* ✖ below △ */
    CHECK(g_ds3.spot[CTL_SQUARE][0] < g_ds3.spot[CTL_CIRCLE][0]);            /* □ left of ◯ */
    CHECK(g_ds3.spot[CTL_L1][0] < 0.5f && g_ds3.spot[CTL_R1][0] > 0.5f && g_ds3.spot[CTL_L2][1] < g_ds3.spot[CTL_L1][1]);
    /* d_poly: the fill and a fade outside each edge; nonsense draws nothing */
    v0 = g_null_vertices;
    d_poly(xs, ys, 3, 0xFFFFFFFFu);
    CHECK(g_null_vertices - v0 == 3 + 3 * 6);
    v0 = g_null_vertices;
    d_poly(xs, ys, 2, 0xFFFFFFFFu);
    d_poly(xs, ys, 3, 0xFFFFFF00u);
    CHECK(g_null_vertices == v0);
    /* 1.5.1: edge fades and glows count as anti-aliasing: a switch's glow starts inside it */
    v0 = g_null_vertices;
    d_rrect_glow(0.0f, 0.0f, 100.0f, 30.0f, 15.0f, 10.0f, 0xFFFFFFFFu);
    CHECK(g_null_vertices - v0 > 0);
}

static void test_151_controls(void)
{
    AppHost host;
    int i;
    printf("1.5.1: Controls: never locked out of the menus; changes need a yes\n");
    lib_clear(&g_lib);
    memset(&host, 0, sizeof(host));
    host.fs_list = fake_list;
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK_STR(ctl_function_name(CTL_CROSS), "Launch");
    CHECK_STR(ctl_function_name(CTL_CIRCLE), "Exit (hold)");
    CHECK(ctl_mask() == (SFB_CROSS | SFB_CIRCLE | SFB_TRIANGLE | SFB_SQUARE | SFB_L1 | SFB_R1 | SFB_L2 | SFB_R2 | SFB_SELECT | SFB_START));
    /* what happened on the PS3: ✖ given Search's job, □ given Flow Settings' */
    ctl_assign(g_app.ctl_map, CTL_CROSS, CTL_START);
    ctl_assign(g_app.ctl_map, CTL_SQUARE, CTL_TRIANGLE);
    CHECK(g_app.ctl_map[CTL_START] == CTL_CROSS && g_app.ctl_map[CTL_TRIANGLE] == CTL_SQUARE);
    /* in the cover flow the mapping counts: □ opens Settings */
    tap(SFB_SQUARE); run_frames(0, 0.3f);
    CHECK(g_app.panel == PANEL_FLOW && g_app.flow_group == -1);
    /* in the menu ✖ selects, as always (it used to open Search) */
    tap(SFB_CROSS); run_frames(0, 0.2f);
    CHECK(g_app.panel == PANEL_FLOW && g_app.flow_group >= 0 && !g_app.osk_search);
    tap(SFB_CIRCLE); run_frames(0, 0.1f);
    CHECK(g_app.panel == PANEL_FLOW && g_app.flow_group == -1);     /* ◯ goes back */
    tap(SFB_CIRCLE); run_frames(0, 0.4f);
    CHECK(g_app.panel == PANEL_NONE && !g_app.exiting);
    /* a button held while the menu opens counts once: holding □ opens it, and
     * as the menu's own □ it does nothing until let go */
    run_frames(SFB_SQUARE, 0.8f);
    CHECK(g_app.panel == PANEL_FLOW && g_app.flow_group == -1);
    run_frames(0, 0.1f);
    tap(SFB_CIRCLE); run_frames(0, 0.4f);
    CHECK(g_app.panel == PANEL_NONE);
    /* ◯ held to close a menu doesn't go on to exit the app (mapped or not) */
    tap(SFB_SQUARE); run_frames(0, 0.3f);
    run_frames(SFB_CIRCLE, HOLD_EXIT_TIME + 0.5f);
    CHECK(g_app.panel == PANEL_NONE && !g_app.exiting);
    run_frames(0, 0.2f);
    /* the Controls page: leaving after a change asks; ✖ keeps it */
    ctl_defaults(g_app.ctl_map);
    CHECK(flow_goto(ROW_F_CONTROLS));
    tap(SFB_CROSS);
    CHECK(g_app.about && g_app.card == CARD_CONTROLS && g_app.ctl_row == 0 && !g_app.ctl_confirm);
    tap(SFB_RIGHT);                                                  /* ✖ = Exit (hold) */
    CHECK(g_app.ctl_map[CTL_CROSS] == CTL_CIRCLE);
    tap(SFB_CIRCLE);
    CHECK(g_app.ctl_confirm && g_app.about);                         /* not closed: "Keep these controls?" */
    for (i = 0; i < 10; i++) { ui_draw(&g_app); run_frames(0, 0.05f); }
    tap(SFB_RIGHT); tap(SFB_DOWN);                                   /* nothing but ✖ / ◯ counts now */
    CHECK(g_app.ctl_confirm && g_app.ctl_row == 0 && g_app.ctl_map[CTL_CROSS] == CTL_CIRCLE);
    tap(SFB_CROSS);
    CHECK(!g_app.ctl_confirm && !g_app.about && g_app.ctl_map[CTL_CROSS] == CTL_CIRCLE);
    CHECK_STR(g_app.settings.buttons, "1023456789");
    CHECK(strstr(g_app.toast, "saved") != NULL);
    /* ◯ undoes it */
    tap(SFB_CROSS);                                                  /* Controls again (the row is still chosen) */
    CHECK(g_app.about && g_app.card == CARD_CONTROLS);
    tap(SFB_LEFT);                                                   /* ✖ back to Launch */
    CHECK(g_app.ctl_map[CTL_CROSS] == CTL_CROSS);
    tap(SFB_CIRCLE);
    CHECK(g_app.ctl_confirm);
    tap(SFB_CIRCLE);
    CHECK(!g_app.ctl_confirm && !g_app.about && g_app.ctl_map[CTL_CROSS] == CTL_CIRCLE);   /* as it was when it opened */
    CHECK_STR(g_app.settings.buttons, "1023456789");
    /* no answer: put back on its own */
    tap(SFB_CROSS);
    for (i = 0; i < CTL_COUNT; i++) tap(SFB_DOWN);
    tap(SFB_CROSS);                                                  /* Reset to Default */
    CHECK(ctl_is_default(g_app.ctl_map));
    tap(SFB_CIRCLE);
    CHECK(g_app.ctl_confirm);
    run_frames(0, CTL_CONFIRM_TIME - 1.0f);
    CHECK(g_app.ctl_confirm);
    run_frames(0, 1.5f);
    CHECK(!g_app.ctl_confirm && !g_app.about && g_app.ctl_map[CTL_CROSS] == CTL_CIRCLE);
    CHECK(strstr(g_app.toast, "No answer") != NULL);
    /* the controls bar: the cover flow's shows the mapped buttons, the menus' the real ✖ / ◯ */
    {
        BarLayout L;
        ui_draw(&g_app);
        ui_bar_layout(0, &L);
        CHECK(L.g[0].item[0].icon == ICON_CIRCLE && strcmp(L.g[0].label, "Launch") == 0);
        ui_bar_layout(1, &L);                                       /* a menu's: Back is the real ◯ (it was ✖ here) */
        CHECK(L.n >= 2 && strcmp(L.g[1].label, "Back") == 0 && L.g[1].item[0].icon == ICON_CIRCLE);
    }
    ctl_defaults(g_app.ctl_map);
    ctl_format(g_app.ctl_map, g_app.settings.buttons);
    tap(SFB_CIRCLE); run_frames(0, 0.4f);
    lib_clear(&g_lib);
}

static void test_151_cases(void)
{
    AppHost host;
    extern long g_null_vertices;
    extern int g_null_tex_used[];
    int st, i;
    printf("1.5.1: 3D cases (their sides) in Tilted and Carousel\n");
    lib_clear(&g_lib);
    memset(&host, 0, sizeof(host));
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    for (st = FLOW_STYLE_TILTED; st <= FLOW_STYLE_CAROUSEL; st++) {
        long v0;
        g_app.settings.flow_style = st;
        for (i = 0; i < 40; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
        memset(g_null_tex_used, 0, sizeof(int) * TEX_COUNT_ALL);
        v0 = g_null_vertices;
        ui_draw(&g_app);
        CHECK(g_null_vertices - v0 > 500);
        CHECK(g_null_tex_used[TEX_SPINES] > 0);                        /* the cases' sides are drawn */
    }
    g_app.settings.flow_style = FLOW_STYLE_FLAT;                        /* flat: no sides */
    for (i = 0; i < 40; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
    memset(g_null_tex_used, 0, sizeof(int) * TEX_COUNT_ALL);
    ui_draw(&g_app);
    CHECK(g_null_tex_used[TEX_SPINES] == 0);
    g_app.settings.flow_style = FLOW_STYLE_AUTO;
}

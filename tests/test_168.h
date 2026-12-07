/* 1.6.8: tests for 60 fps work that the host can check */

/* vertices one ui_draw sends, with the current row gliding at `flat` */
static long draw_vertices_gliding(float flat)
{
    extern long g_null_vertices;
    TabView *v = &g_app.view[g_app.tab];
    float f0 = v->flat, s0 = v->scroll.v;
    long v0;
    v->flat = flat;
    v->scroll.v = flat > 0.0f ? 30.0f : 0.0f;     /* 30 cases a second: well past the blur's threshold */
    v0 = g_null_vertices;
    ui_draw(&g_app);
    v->flat = f0; v->scroll.v = s0;
    return g_null_vertices - v0;
}

static void test_168(void)
{
    AppHost host;
    int st, i;
    printf("1.6.8: Tilted / Carousel draw their shelf once while gliding fast\n");
    build_small_lib();
    lib_sort(&g_lib, PLAT_PS2, 0);
    memset(&host, 0, sizeof(host));
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    g_app.tab = PLAT_PS2;
    for (st = FLOW_STYLE_FLOOR; st <= FLOW_STYLE_CAROUSEL; st++) {
        long still, glide;
        g_app.settings.flow_style = st;
        for (i = 0; i < 90; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
        still = draw_vertices_gliding(0.0f);
        glide = draw_vertices_gliding(1.0f);
        CHECK(still > 300);
        if (st >= FLOW_STYLE_TILTED) CHECK(glide <= still);          /* once (the title fades while gliding) */
        else CHECK(glide > still * 5 / 4);                            /* the flat row: three copies, a motion blur (the background is most of it) */
    }
    g_app.settings.flow_style = FLOW_STYLE_FLOOR;
}

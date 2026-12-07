/* test_154.h - 1.5.4: All in One Flow by console (PS3, PS2, PS1), a PS3
 * game's own spine cut from its full cover scan, the real cases' shape, the
 * case model printing a game's spine. Included by test_core.c after
 * test_152.h (and test_covers.h: mem_io). */

static void test_154_spines(void)
{
    static uint8_t scan[600 * 300 * 4];
    static uint16_t out[R_SPINE_W * R_SPINE_H], back[R_SPINE_W * R_SPINE_H];
    static unsigned char cas[400 * 560 * 4];
    CoverIO io;
    int x, y, i, blue = 0;
    printf("1.5.4: a spine cut from a cover scan, the real cases\n");
    /* a scan 600 x 300: the back (red) | the spine (blue, 28 wide: about a
     * tenth of the height, 1.5.8: in the middle, as on the real scans, the
     * back and the front the same width) | the front (green) */
    for (y = 0; y < 300; y++)
        for (x = 0; x < 600; x++) {
            uint8_t *p = scan + ((size_t)y * 600 + (size_t)x) * 4;
            int sp = x >= 286 && x < 314;
            p[0] = (uint8_t)(sp ? 20 : x < 286 ? 200 : 30);
            p[1] = (uint8_t)(sp ? 30 : x < 286 ? 30 : 190);
            p[2] = (uint8_t)(sp ? 210 : 40);
            p[3] = 255;
            if ((x + y) % 7 == 0) p[0] ^= 8;                     /* a little texture */
        }
    CHECK(cover_spine_cut(scan, 600, 300, out, R_SPINE_W, R_SPINE_H) == 0);
    for (i = 0; i < R_SPINE_W * R_SPINE_H; i++) {
        uint16_t v = out[i];
        if ((v & 0x8000u) && (v & 31u) > 20u && ((v >> 10) & 31u) < 8u && ((v >> 5) & 31u) < 10u) blue++;
    }
    CHECK(blue == R_SPINE_W * R_SPINE_H);                         /* the spine only: none of the back or the front */
    CHECK(cover_spine_cut(scan, 300, 300, out, R_SPINE_W, R_SPINE_H) == -1);   /* square: not a full scan */
    /* kept as a small file, read back into a slot */
    mem_io(&io, "/cache");
    CHECK(cover_spine_write(&io, "/dl/BLUS30557.spine", out, R_SPINE_W, R_SPINE_H) == 0);
    memset(back, 0, sizeof(back));
    CHECK(cover_spine_read(&io, "/dl/BLUS30557.spine", back, R_SPINE_W, R_SPINE_H) == 1);
    CHECK(memcmp(back, out, sizeof(out)) == 0);
    CHECK(cover_spine_read(&io, "/dl/BLUS30557.spine", back, 32, R_SPINE_H) == 0);   /* another size: not used */
    CHECK(cover_spine_read(&io, "/dl/NPEB01042.spine", back, R_SPINE_W, R_SPINE_H) == 0);   /* none */
    /* the real cases: their shape, their corners on the built-in pictures */
    CHECK(sf_absf(spines_case_aspect(PLAT_PS3) - 135.0f / 171.5f) < 0.001f);
    CHECK(sf_absf(spines_case_aspect(PLAT_PS2) - 135.0f / 190.0f) < 0.001f);
    CHECK(sf_absf(spines_case_aspect(PLAT_PS1) - 142.0f / 125.0f) < 0.001f);
    memset(cas, 255, sizeof(cas));
    spines_round_case(cas, 400, 560, PLAT_PS2);                   /* 3 mm of 135: about 9 px */
    CHECK(cas[3] == 0);                                           /* the corner: rounded off */
    CHECK(cas[((size_t)280 * 400 + 200) * 4 + 3] == 255 && cas[((size_t)0 * 400 + 200) * 4 + 3] == 255);   /* the rest kept */
    CHECK(cas[((size_t)559 * 400 + 399) * 4 + 3] == 0);
}

static void test_154_all_order(void)
{
    GameList *gl = &g_lib.tab[TAB_ALL];
    int i, ok_order = 1, ok_next = 1, ok_prev = 1;
    printf("1.5.4: All in One Flow: the PS3's games, the PS2's, the PS1's\n");
    lib_build_all(&g_lib, 0);
    for (i = 1; i < gl->count; i++) {
        int ra = 2 - gl->games[i - 1].plat, rb = 2 - gl->games[i].plat;
        if (ra > rb || (ra == rb && title_compare(lib_title(&g_lib, &gl->games[i - 1]), lib_title(&g_lib, &gl->games[i]), 0) > 0)) ok_order = 0;
    }
    CHECK(gl->count > 10 && ok_order);
    CHECK(gl->games[0].plat == PLAT_PS3 && gl->games[gl->count - 1].plat == PLAT_PS1);
    /* A-Z (L2 / R2): to the start of the next letter along the row, each console's A..Z in turn */
    for (i = 0; i < gl->count; i++) {
        int n = lib_letter_next(gl, i), p = lib_letter_prev(gl, i);
        if (n != i && (n < i || (n > 0 && gl->games[n].bucket == gl->games[n - 1].bucket))) ok_next = 0;
        if (n == i && i < gl->count - 1 && gl->games[i + 1].bucket != gl->games[i].bucket) ok_next = 0;
        if (p > i || (p > 0 && gl->games[p].bucket == gl->games[p - 1].bucket)) ok_prev = 0;
    }
    CHECK(ok_next && ok_prev);
    CHECK(lib_letter_prev(gl, 0) == 0 && lib_letter_next(gl, gl->count - 1) == gl->count - 1);   /* no wrap */
}

static void test_154_model(void)
{
    extern int g_null_tex_used[];
    int s, right = -1, left = -1, i;
    printf("1.5.4: the case model: a game's own spine on the right, the opening edge on the left\n");
    layout_set_case_image(PLAT_PS3, 270.0f, 340.0f, 0.0f, 30.0f, 260.0f, 300.0f);
    ui_set_case_image(PLAT_PS3, TEX_CASE_PS3);
    g_app.settings.cases = 1;
    g_app.settings.all_flow = 0;
    g_app.tab = g_app.tab_prev = PLAT_PS3;
    g_app.settings.flow_style = FLOW_STYLE_CAROUSEL;
    app_select(&g_app, PLAT_PS3, 3, 0);
    for (i = 0; i < 40; i++) { ui_draw(&g_app); run_frames(0, 1.0f / 60.0f); }
    for (s = 0; s < CC_MAX_SLOTS; s++) {                           /* every PS3 cover in: each with its own spine */
        CcSlot *cs = &g_app.covers.slot[s];
        if (cs->state != CC_READY || cs->tab != PLAT_PS3) continue;
        cs->tex = TEX_COVER0 + s; cs->spine_tex = TEX_SPINE0 + s;
        if (cs->index == 4) right = s;
        if (cs->index == 2) left = s;
    }
    memset(g_null_tex_used, 0, sizeof(int) * TEX_COUNT_ALL);
    ui_draw(&g_app);
    CHECK(right >= 0 && left >= 0);
    if (right >= 0) CHECK(g_null_tex_used[TEX_SPINE0 + right] > 0);   /* the case to the right turns its spine to us */
    if (left >= 0) CHECK(g_null_tex_used[TEX_SPINE0 + left] == 0);    /* the one to the left its opening edge */
    CHECK(g_null_tex_used[TEX_SPINES] > 0);
    cc_invalidate(&g_app.covers);
    ui_clear_case_images();
    g_app.settings.flow_style = FLOW_STYLE_AUTO;
    run_frames(0, 0.3f);
}

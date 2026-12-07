/* test_160.h - 1.6.0: the built-in music stations, the sound styles (the
 * console's XMB sounds read from its system files), themes, the Music
 * setting, the code-rain intro. Included by test_core.c after test_154.h
 * (and test_music.h: memfs, mus_pump, fake_bg_load). Run last: it loads
 * test sounds as the XMB's. */

static void test_160_ambient(void)
{
    static float buf[1024 * 2];
    int st, i;
    printf("1.6.0: the built-in music stations\n");
    CHECK(ambient_station_count() == 6);
    for (st = 0; st < ambient_station_count(); st++) {
        int j, frames = 0, ended = 0, bad = 0;
        double sum = 0.0, peak = 0.0;
        long nsum = 0;
        CHECK(ambient_station_name(st)[0] != '\0');
        for (j = 0; j < st; j++) CHECK(strcmp(ambient_station_name(st), ambient_station_name(j)) != 0);
        ambient_start(st, 1234u + (uint32_t)st, 4.0f);              /* 4 s asked: 20 s at least, the fade out in it */
        for (i = 0; i < 2000 && !ended; i++) {
            int n = ambient_render(buf, 1024), k;
            if (n <= 0) { ended = 1; break; }
            for (k = 0; k < n * 2; k++) {
                float v = buf[k];
                if (!(v == v) || v > 1.0f || v < -1.0f) bad++;
                if (fabs(v) > peak) peak = fabs(v);
                if (frames > AMB_RATE * 3) { sum += (double)v * v; nsum++; }
            }
            frames += n;
        }
        printf("  %-12s %5.1f s  rms %.3f  peak %.2f  notes %u\n", ambient_station_name(st), frames / (double)AMB_RATE,
               nsum ? sqrt(sum / (double)nsum) : 0.0, peak, (unsigned)ambient_notes());
        CHECK(bad == 0);                                            /* never past full scale, never NaN */
        CHECK(ended && frames == AMB_RATE * 20);                    /* it ends after its fade */
        {   /* the last second has faded out */
            CHECK(fabsf(buf[0]) < 0.05f);
        }
        CHECK(nsum > 0 && sqrt(sum / (double)nsum) > 0.01);         /* not silent */
        CHECK(peak < 0.95);
        CHECK(ambient_notes() > 3);
        CHECK(ambient_render(buf, 1024) == 0);                     /* and stays ended */
    }
    {   /* the same seed plays the same piece; another seed another one */
        static float a[4096 * 2], b[4096 * 2];
        int k, diff = 0;
        ambient_start(2, 77u, 30.0f);
        for (i = 0; i < 30; i++) ambient_render(a, 4096);
        ambient_start(2, 77u, 30.0f);
        for (i = 0; i < 30; i++) ambient_render(b, 4096);
        CHECK(memcmp(a, b, sizeof(a)) == 0);
        ambient_start(2, 78u, 30.0f);
        for (i = 0; i < 30; i++) ambient_render(b, 4096);
        for (k = 0; k < 4096 * 2; k++) if (a[k] != b[k]) diff++;
        CHECK(diff > 1000);
    }
    ambient_start(99, 1u, 10.0f);                                   /* no such station: the first one */
    CHECK(ambient_render(buf, 1024) == 1024);
}

/* a VAG (PS-ADPCM): its header, then `blocks` blocks of the one nibble
 * (filter 0, shift 0: every sample nib * 4096), the last one flagged */
static size_t make_vag(unsigned char *b, const char *name, int nib, int blocks)
{
    size_t size = (size_t)blocks * 16;
    int i;
    memset(b, 0, 48 + size);
    memcpy(b, "VAGp", 4);
    b[7] = 0x20;
    b[12] = (unsigned char)(size >> 24); b[13] = (unsigned char)(size >> 16); b[14] = (unsigned char)(size >> 8); b[15] = (unsigned char)size;
    b[17] = 0x00; b[18] = 0xBB; b[19] = 0x80;                      /* 48000 */
    memcpy(b + 32, name, strlen(name));
    for (i = 0; i < blocks; i++) {
        unsigned char *p = b + 48 + (size_t)i * 16;
        p[0] = 0x00;
        p[1] = (unsigned char)(i == blocks - 1 ? 1 : 0);
        memset(p + 2, (nib & 15) | ((nib & 15) << 4), 14);
    }
    return 48 + size;
}

static float mix_peak(int frames)
{
    static float out[4096 * 2];
    float pk = 0.0f;
    int i;
    if (frames > 4096) frames = 4096;
    memset(out, 0, sizeof(out));
    sound_mix(out, frames);
    for (i = 0; i < frames * 2; i++) {
        float a = out[i] < 0.0f ? -out[i] : out[i];
        if (!(a == a)) return 99.0f;
        if (a > pk) pk = a;
    }
    return pk;
}

static void test_160_sounds(void)
{
    static unsigned char rco[4096];
    static short pcm[512];
    size_t n = 0;
    int s, id, i, n2;
    float pk;
    printf("1.6.0: sound styles, the XMB's own sounds\n");
    CHECK_STR(sound_style_name(SFX_STYLE_XMB), "XMB");
    CHECK_STR(sound_style_name(SFX_STYLE_ALIEN), "Alien");
    CHECK_STR(sound_style_name(SFX_STYLE_IMPERIAL), "Imperial");
    CHECK_STR(sound_style_name(SFX_STYLE_CODE), "Code");
    CHECK_STR(sound_style_name(SFX_STYLE_AERO), "Aero");
    CHECK_STR(sound_style_name(42), "XMB");
    sound_init();
    for (s = 0; s < SFX_STYLE_COUNT; s++)
        for (id = 0; id < SND_COUNT; id++) CHECK(sound_length_in(s, (SoundId)id) > 100 && sound_length_in(s, (SoundId)id) <= SND_RATE * 2);
    for (s = 1; s < SFX_STYLE_COUNT; s++) {                        /* each style its own sounds */
        int differ = 0;
        for (id = 0; id < SND_COUNT; id++) if (sound_length_in(s, (SoundId)id) != sound_length_in(0, (SoundId)id)) differ++;
        CHECK(differ >= 3);
    }
    sound_set_style(SFX_STYLE_CODE);
    CHECK(sound_style() == SFX_STYLE_CODE && sound_length(SND_CONFIRM) == sound_length_in(SFX_STYLE_CODE, SND_CONFIRM));
    sound_set_style(9);
    CHECK(sound_style() == SFX_STYLE_XMB);
    /* every style as loud as the others: each sound's peak where it's meant to be */
    sound_set_enabled(1);
    sound_set_volume(1.0f);
    for (s = 0; s < SFX_STYLE_COUNT; s++) {
        sound_set_style(s);
        mix_peak(4096); mix_peak(4096); mix_peak(4096);            /* nothing left playing */
        sound_play(SND_CONFIRM);
        pk = 0.0f;
        for (i = 0; i < 24; i++) { float p = mix_peak(4096); if (p > pk) pk = p; }
        CHECK(pk > 0.18f && pk < 0.26f);                           /* 1.6.7: confirm softer */
        sound_play(SND_CHANGE);                                    /* (an earlier test made move a WAV of its own) */
        pk = 0.0f;
        for (i = 0; i < 24; i++) { float p = mix_peak(4096); if (p > pk) pk = p; }
        CHECK(pk > 0.21f && pk < 0.26f);
    }
    /* scrolling fast with everything else playing: no clipping, no crackle */
    sound_set_style(SFX_STYLE_ALIEN);
    for (id = 0; id < SND_COUNT; id++) sound_play((SoundId)id);
    pk = 0.0f;
    for (i = 0; i < 200; i++) {
        float p;
        if (i % 3 == 0) sound_play(SND_MOVE);
        if (i % 7 == 0) sound_play(SND_TAB);
        p = mix_peak(256);
        if (p > pk) pk = p;
    }
    CHECK(pk < 1.0f);
    /* a style change while a sound plays: it plays on to its end */
    for (i = 0; i < 40; i++) mix_peak(4096);
    sound_set_style(SFX_STYLE_IMPERIAL);
    sound_play(SND_CONFIRM);
    mix_peak(256);
    sound_set_style(SFX_STYLE_AERO);
    CHECK(mix_peak(256) > 0.0f);

    /* VAG decoding */
    n2 = (int)make_vag(rco, "SE02_Cursor", 3, 3);
    CHECK(sound_vag_decode(rco, (size_t)n2, pcm, 512) == 84);
    CHECK(pcm[0] == 12288 && pcm[83] == 12288);
    CHECK(sound_vag_decode(rco, (size_t)n2, pcm, 10) == 10);         /* stops at the room there is */
    rco[3] = 'x';
    CHECK(sound_vag_decode(rco, (size_t)n2, pcm, 512) == 0);         /* not a VAG */
    {   /* filter 1 (60/64 of the last sample) after a block of 4096s */
        n2 = (int)make_vag(rco, "x", 1, 2);
        rco[48 + 16] = 0x10;                                          /* the second block: filter 1, shift 0 */
        memset(rco + 48 + 16 + 2, 0, 14);                             /* nibbles 0: only the prediction */
        CHECK(sound_vag_decode(rco, (size_t)n2, pcm, 512) == 56);
        CHECK(pcm[27] == 4096 && pcm[28] == 4096 * 60 / 64 && pcm[29] == (4096 * 60 / 64) * 60 / 64);
    }
    /* a file like system_plugin.rco: other data, then the sounds, each one
     * twice (its two channels); not every sound there */
    memset(rco, 0, sizeof(rco));
    memcpy(rco, "RCOF...VAGx..V..", 16);                              /* a 'V' that isn't a VAG */
    n = 200;
    n += make_vag(rco + n, "SE02_Cursor", 3, 4);                     /* left: 12288 */
    n += 40;
    n += make_vag(rco + n, "SE02_Cursor", 5, 4);                     /* right: 20480 */
    n += make_vag(rco + n, "SE03_Normal_OK", 2, 5);
    n += make_vag(rco + n, "SE99_Other", 7, 3);
    n += 64;
    CHECK(sound_load_xmb(rco, n) == 3);                              /* move and change (SE02), confirm (SE03) */
    CHECK(sound_xmb_loaded() == 3);
    CHECK(sound_length_in(SFX_STYLE_XMB, SND_MOVE) == 112 && sound_length_in(SFX_STYLE_XMB, SND_CHANGE) == 112);
    CHECK(sound_length_in(SFX_STYLE_XMB, SND_CONFIRM) == 140);
    CHECK(sound_length_in(SFX_STYLE_XMB, SND_TAB) > 1000);           /* still the built-in one */
    CHECK(sound_load_xmb(rco, 50) == 0 && sound_load_xmb(NULL, 0) == 0);
    sound_load_xmb(rco, n);
    sound_init();                                                    /* the console's sounds stay */
    CHECK(sound_length_in(SFX_STYLE_XMB, SND_MOVE) == 112);
    /* the two channels averaged (16384), levelled to the change sound's peak */
    sound_set_style(SFX_STYLE_XMB);
    for (i = 0; i < 40; i++) mix_peak(4096);
    sound_play(SND_CHANGE);
    CHECK_NEAR(mix_peak(256), 0.24, 0.002);
    sound_set_volume(0.5f);
    sound_play(SND_CONFIRM);
    CHECK_NEAR(mix_peak(256), 0.11, 0.002);                          /* 1.6.7: confirm 0.22 (was 0.34) */
    sound_set_volume(0.8f);
}

static void test_160_settings(void)
{
    Settings s, t;
    GameCfg g;
    char v[64];
    printf("1.6.0: settings: Theme, Sound Style, Music\n");
    settings_defaults(&s);
    CHECK(s.sfx_style == SFX_STYLE_XMB && s.music_src == MUSIC_SRC_BOTH && s.theme == THEME_OFF);
    settings_parse_line(&s, "sfx_style=3");
    settings_parse_line(&s, "music_src=1");
    settings_parse_line(&s, "theme=2");
    CHECK(s.sfx_style == SFX_STYLE_CODE && s.music_src == MUSIC_SRC_MINE && s.theme == THEME_AERO);
    settings_parse_line(&s, "sfx_style=9");                       /* out of range: the nearest */
    settings_parse_line(&s, "theme=-1");
    CHECK(s.sfx_style == SFX_STYLE_COUNT - 1 && s.theme == THEME_OFF);   /* 1.6.7: Millennium is last */
    settings_parse_line(&s, "sfx_style=loud");                    /* not a number: the default */
    CHECK(s.sfx_style == SFX_STYLE_XMB);
    s.sfx_style = SFX_STYLE_AERO; s.music_src = MUSIC_SRC_BUILTIN; s.theme = THEME_Y2K;
    CHECK(settings_save(&s, "/tmp/cfp_test_160.ini") == 0);
    settings_defaults(&t);
    settings_load(&t, "/tmp/cfp_test_160.ini");
    remove("/tmp/cfp_test_160.ini");
    CHECK(t.sfx_style == SFX_STYLE_AERO && t.music_src == MUSIC_SRC_BUILTIN && t.theme == THEME_Y2K);
    CHECK_STR(settings_theme_name(THEME_Y2K), "Y2K");
    CHECK_STR(settings_theme_name(THEME_AERO), "Frutiger Aero");
    CHECK_STR(settings_music_src_name(MUSIC_SRC_BOTH), "Both");
    /* the rows */
    settings_defaults(&s);
    memset(&g, 0, sizeof(g));
    CHECK_STR(menu_label(ROW_F_THEME), "Theme");
    CHECK_STR(menu_label(ROW_F_SFX_STYLE), "Sound Style");
    CHECK_STR(menu_label(ROW_F_MUSIC_SRC), "Music");
    CHECK(menu_group_of(ROW_F_THEME) == ROW_FG_LOOK && menu_group_of(ROW_F_SFX_STYLE) == ROW_FG_LOOK);
    CHECK(menu_change(ROW_F_SFX_STYLE, 0, +1, &s, &g) == MENU_FX_CHANGED && s.sfx_style == SFX_STYLE_ALIEN);
    menu_value_text(ROW_F_SFX_STYLE, 0, &s, &g, v, sizeof(v));
    CHECK_STR(v, "Alien");
    CHECK(menu_change(ROW_F_THEME, 0, +1, &s, &g) == MENU_FX_THEME && s.theme == THEME_Y2K);
    CHECK(menu_change(ROW_F_MUSIC_SRC, 0, -1, &s, &g) == MENU_FX_MUSIC_SRC && s.music_src == MUSIC_SRC_MINE);
    menu_value_text(ROW_F_MUSIC_SRC, 0, &s, &g, v, sizeof(v));
    CHECK_STR(v, "My Music");
}

/* a backgrounds folder with the theme pictures in it */
static int th_list(void *ctx, const char *dir, FsEntry *out, int max)
{
    static const char *const k[] = { "Aero - Bubbles.jpg", "Mine.png", "Y2K - Liquid Chrome.jpg" };
    int i;
    if (strcmp(dir, "/bgs") != 0) return mus_app_list(ctx, dir, out, max);
    for (i = 0; i < 3 && i < max; i++) { sf_strlcpy(out[i].name, k[i], FS_NAME_MAX); out[i].is_dir = 0; out[i].size = 1; }
    return 3;
}

static void test_160_themes(void)
{
    AppHost host;
    char name[96];
    int i;
    printf("1.6.0: themes; the Music setting\n");
    memfs_reset();                                                   /* the music folder: three songs */
    memfs_put(MUS_DIR "/b tone.mp3", k_s44_mp3, sizeof(k_s44_mp3));
    memfs_put(MUS_DIR "/A Song.WAV", k_w44_wav, sizeof(k_w44_wav));
    memfs_put(MUS_DIR "/Album/01 tagged.mp3", k_t22_mp3, sizeof(k_t22_mp3));
    music_reset();
    lib_clear(&g_lib);
    memset(&host, 0, sizeof(host));
    host.fs_list = th_list;
    host.read_at = mem_read_at;
    host.music_dir = MUS_DIR;
    host.bg_dir = "/bgs";
    host.load_bg_image = fake_bg_load;
    g_bg_loads = 0; g_bg_fail = 0;
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(g_app.mode == MODE_FLOW);
    CHECK(music_track_count() == 3 + ambient_station_count());      /* Music: Both */
    while (g_app.flow_t < INTRO_TIME + MUSIC_START_DELAY + 0.3f) run_frames(0, 0.05f);
    mus_pump(4);
    CHECK(music_buffered() > 0);
    /* Theme: Y2K: its colour, its sounds, its picture, its station */
    CHECK(flow_goto(ROW_F_THEME));
    tap(SFB_RIGHT);
    CHECK(g_app.settings.theme == THEME_Y2K);
    CHECK(g_app.settings.ui_color == UI_COLOR_PINK && g_app.settings.sfx_style == SFX_STYLE_Y2K);   /* 1.6.7: its own style */
    CHECK(strstr(g_app.toast, "Y2K") != NULL);
    run_frames(0, 0.05f);
    CHECK(sound_style() == SFX_STYLE_Y2K);
    for (i = 0; i < 4; i++) ui_draw(&g_app);
    run_frames(0, 0.4f);
    CHECK(g_app.settings.background == BG_CUSTOM && strcmp(g_app.settings.bg_image, "Y2K - Liquid Chrome.jpg") == 0);
    CHECK(strcmp(g_bg_last, "/bgs/Y2K - Liquid Chrome.jpg") == 0);
    mus_pump(4);
    music_decoder_current(name, sizeof(name));
    CHECK_STR(name, "Y2K Lounge");
    CHECK(music_buffered() > 0);
    /* Frutiger Aero */
    tap(SFB_RIGHT);
    CHECK(g_app.settings.theme == THEME_AERO && g_app.settings.ui_color == UI_COLOR_CYAN && g_app.settings.sfx_style == SFX_STYLE_AERO);
    for (i = 0; i < 4; i++) ui_draw(&g_app);
    run_frames(0, 0.4f);
    CHECK(strcmp(g_app.settings.bg_image, "Aero - Bubbles.jpg") == 0);
    mus_pump(4);
    music_decoder_current(name, sizeof(name));
    CHECK_STR(name, "Aero Sky");
    /* back past Y2K (its look again) to Off: what was set stays (it can be
     * changed row by row) */
    tap(SFB_LEFT);
    tap(SFB_LEFT);
    CHECK(g_app.settings.theme == THEME_OFF && g_app.settings.ui_color == UI_COLOR_PINK && g_app.settings.sfx_style == SFX_STYLE_Y2K);
    /* Music: My Music only, then the built-in stations only */
    CHECK(flow_goto(ROW_F_MUSIC_SRC));
    tap(SFB_LEFT);
    CHECK(g_app.settings.music_src == MUSIC_SRC_MINE && music_track_count() == 3);
    tap(SFB_LEFT);
    CHECK(g_app.settings.music_src == MUSIC_SRC_BUILTIN && music_track_count() == ambient_station_count());
    CHECK(flow_goto(ROW_F_THEME));
    tap(SFB_RIGHT);                                                  /* a theme's station with Built-in: fine */
    mus_pump(4);
    music_decoder_current(name, sizeof(name));
    CHECK_STR(name, "Y2K Lounge");
    /* the Sound Style row */
    CHECK(flow_goto(ROW_F_SFX_STYLE));
    tap(SFB_LEFT);
    run_frames(0, 0.05f);
    CHECK(g_app.settings.sfx_style == SFX_STYLE_MATRIX && sound_style() == SFX_STYLE_MATRIX);   /* 1.6.7: left of Y2K */
    tap(SFB_CIRCLE); tap(SFB_CIRCLE);
    run_frames(0, 0.5f);
    g_app.settings.ui_color = UI_COLOR_BLUE;
    g_app.settings.background = BG_STAGE;
    g_app.settings.theme = THEME_OFF;
    g_app.settings.sfx_style = SFX_STYLE_XMB;
    g_app.settings.music_src = MUSIC_SRC_BOTH;
    relaunch_reset();
    music_reset();
    memfs_reset();
}

static void test_160_intro(void)
{
    AppHost host;
    extern long g_null_vertices;
    extern int g_null_tex_used[];
    long v0, v1, v2;
    printf("1.6.0: the intro: the name falls into place as code\n");
    lib_clear(&g_lib);
    memset(&host, 0, sizeof(host));
    app_init(&g_app, &g_lib, &host);
    while (g_app.mode == MODE_LOADING && g_app.load_t < 2.0f + 0.02f) run_frames(0, 1.0f / 60.0f);   /* ENTRANCE_START */
    v0 = g_null_vertices; ui_draw(&g_app); v0 = g_null_vertices - v0;
    run_frames(0, 0.6f);
    memset(g_null_tex_used, 0, sizeof(int) * TEX_COUNT_ALL);
    v1 = g_null_vertices; ui_draw(&g_app); v1 = g_null_vertices - v1;
    CHECK(g_null_tex_used[TEX_FONT_MAIN] > 0);                       /* the rain is letters */
    run_frames(0, 1.2f);
    v2 = g_null_vertices; ui_draw(&g_app); v2 = g_null_vertices - v2;
    printf("  vertices: %ld at the start, %ld raining, %ld settled\n", v0, v1, v2);
    CHECK(v1 > v0 + 200);
    CHECK(v2 > 0);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(g_app.mode == MODE_FLOW);
    /* 1.6.2: the start-up sound went with it, once */
    CHECK(g_app.intro_sound == 1);
    CHECK(sound_intro_length() > 48000 * 6 && sound_intro_length() < 48000 * 9);
    {   /* it plays through the mixer at the Sound Effects volume */
        static float buf[4096 * 2];
        float pk = 0.0f;
        int i, k;
        sound_set_enabled(1);
        sound_set_volume(1.0f);
        for (i = 0; i < 40; i++) sound_mix(buf, 4096);     /* whatever was waiting */
        sound_play_intro();
        for (i = 0; i < 90; i++) {                          /* 7.7 s */
            sound_mix(buf, 4096);
            for (k = 0; k < 4096 * 2; k++) { float v = buf[k] < 0.0f ? -buf[k] : buf[k]; if (v > pk) pk = v; }
        }
        CHECK(pk > 0.40f && pk < 0.70f);
        sound_set_volume(0.8f);
    }
}

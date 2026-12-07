/* test_140.h - 1.4.0: button mapping, File Manager, background thumbnails,
 * the Controls page, the drawer's round buttons. Included by test_core.c. */
#include "bgthumb.h"

static void test_ctl(void)
{
    unsigned char m[CTL_COUNT];
    char s[CTL_COUNT + 1];
    printf("controls mapping\n");
    CHECK(ctl_parse(CTL_MAP_DEFAULT, m) == 0 && ctl_is_default(m));
    CHECK(ctl_apply(m, SFB_CROSS | SFB_LEFT) == (SFB_CROSS | SFB_LEFT));
    /* bad strings: the defaults */
    CHECK(ctl_parse("0123", m) == -1 && ctl_is_default(m));
    CHECK(ctl_parse("0023456789", m) == -1 && ctl_is_default(m));        /* a function twice */
    CHECK(ctl_parse("012345678x", m) == -1 && ctl_is_default(m));
    CHECK(ctl_parse(NULL, m) == -1 && ctl_is_default(m));
    /* Cross gets Back: Circle gets Launch (a swap: nothing is lost) */
    ctl_assign(m, CTL_CROSS, CTL_CIRCLE);
    CHECK(m[CTL_CROSS] == CTL_CIRCLE && m[CTL_CIRCLE] == CTL_CROSS && !ctl_is_default(m));
    CHECK(ctl_apply(m, SFB_CROSS) == SFB_CIRCLE && ctl_apply(m, SFB_CIRCLE) == SFB_CROSS);
    CHECK(ctl_apply(m, SFB_CROSS | SFB_CIRCLE | SFB_UP | SFB_STICK_LEFT) == (SFB_CROSS | SFB_CIRCLE | SFB_UP | SFB_STICK_LEFT));
    CHECK(ctl_button_of(m, CTL_CROSS) == CTL_CIRCLE);
    ctl_format(m, s);
    CHECK_STR(s, "1023456789");
    CHECK(ctl_parse(s, m) == 0 && m[0] == 1 && m[1] == 0);
    /* every function stays on exactly one button whatever is chosen */
    {
        int b, f, k, seen;
        for (b = 0; b < CTL_COUNT; b++)
            for (f = 0; f < CTL_COUNT; f++) {
                ctl_assign(m, b, f);
                CHECK(m[b] == f);
                seen = 0;
                for (k = 0; k < CTL_COUNT; k++) seen |= 1 << m[k];
                CHECK(seen == (1 << CTL_COUNT) - 1);
            }
    }
    CHECK(strcmp(ctl_button_name(CTL_START), "Start") == 0 && strcmp(ctl_function_name(CTL_SQUARE), "Game Settings") == 0);
    CHECK(strcmp(ctl_function_name(CTL_TRIANGLE), "Flow Settings") == 0);
}

/* a small pretend drive for the File Manager */
static int fm_list(void *ctx, const char *dir, FsEntry *out, int max)
{
    static const struct { const char *dir, *name; int is_dir; uint64_t size; } k[] = {
        { "/", "dev_hdd0", 1, 0 }, { "/", "dev_usb001", 1, 0 }, { "/", "dev_usb000", 1, 0 }, { "/", "dev_bdvd", 1, 0 },
        { "/", "app_home", 1, 0 }, { "/", "dev_flash2", 1, 0 }, { "/", "host_root", 1, 0 },
        { "/dev_hdd0", "packages", 1, 0 }, { "/dev_hdd0", "game", 1, 0 }, { "/dev_hdd0", "zz.txt", 0, 12 },
        { "/dev_hdd0", "Alpha.PKG", 0, 1048576 },
        { "/dev_hdd0/packages", "My Game (EU).pkg", 0, 3000000000ull }, { "/dev_hdd0/packages", "cover.jpg", 0, 50000 },
        { "/dev_usb000", "song.mp3", 0, 4000000 },
    };
    int n = 0, i;
    (void)ctx;
    if (strcmp(dir, "/dev_bdvd") == 0) return -1;            /* no disc in */
    for (i = 0; i < (int)(sizeof(k) / sizeof(k[0])) && n < max; i++) {
        if (strcmp(k[i].dir, dir) != 0) continue;
        memset(&out[n], 0, sizeof(out[n]));
        strcpy(out[n].name, k[i].name);
        out[n].is_dir = k[i].is_dir;
        out[n].size = k[i].size;
        n++;
    }
    return n;
}

static Fm g_tfm;
static void test_fm(void)
{
    char p[FM_PATH_MAX], t[FM_PATH_MAX + 64], lb[32];
    printf("file manager\n");
    CHECK(fm_kind_of("a.PKG", 0) == FM_K_PKG && fm_kind_of("x.jpeg", 0) == FM_K_IMAGE && fm_kind_of("Game.iso", 0) == FM_K_DISC);
    CHECK(fm_kind_of("music", 1) == FM_K_DIR && fm_kind_of("readme", 0) == FM_K_OTHER && fm_kind_of("a.mp3", 0) == FM_K_AUDIO);
    CHECK(strcmp(fm_device_label("dev_usb000", lb, sizeof(lb)), "USB Drive 1") == 0);
    CHECK(strcmp(fm_device_label("dev_hdd0", lb, sizeof(lb)), "Internal Hard Drive") == 0);
    CHECK(fm_device_label("app_home", lb, sizeof(lb))[0] == '\0');
    /* the drives: only real ones, in order */
    fm_open_root(&g_tfm, fm_list, NULL);
    CHECK(g_tfm.n == 4 && strcmp(g_tfm.e[0].name, "dev_hdd0") == 0 && strcmp(g_tfm.e[1].name, "dev_usb000") == 0 &&
          strcmp(g_tfm.e[2].name, "dev_usb001") == 0 && strcmp(g_tfm.e[3].name, "dev_bdvd") == 0);
    fm_title(&g_tfm, t, sizeof(t));
    CHECK_STR(t, "Drives");
    CHECK(fm_up(&g_tfm, fm_list, NULL) == 0);                /* already at the top */
    /* into the hard drive: folders first, then files by name */
    CHECK(fm_enter(&g_tfm, fm_list, NULL) == 1 && strcmp(g_tfm.path, "/dev_hdd0") == 0);
    CHECK(g_tfm.n == 4 && g_tfm.e[0].kind == FM_K_DIR && strcmp(g_tfm.e[0].name, "game") == 0 &&
          strcmp(g_tfm.e[1].name, "packages") == 0 && strcmp(g_tfm.e[2].name, "Alpha.PKG") == 0 && g_tfm.e[2].kind == FM_K_PKG);
    fm_title(&g_tfm, t, sizeof(t));
    CHECK_STR(t, "Internal Hard Drive");
    g_tfm.sel = 2;
    CHECK(fm_enter(&g_tfm, fm_list, NULL) == 0);              /* a file: not a folder */
    CHECK(fm_selected_path(&g_tfm, p, sizeof(p)) == 0 && strcmp(p, "/dev_hdd0/Alpha.PKG") == 0);
    g_tfm.sel = 1;
    CHECK(fm_enter(&g_tfm, fm_list, NULL) == 1 && g_tfm.n == 2 && g_tfm.e[1].kind == FM_K_PKG);
    fm_title(&g_tfm, t, sizeof(t));
    CHECK_STR(t, "Internal Hard Drive/packages");
    /* back up: the folder we came from is selected again */
    CHECK(fm_up(&g_tfm, fm_list, NULL) == 1 && strcmp(g_tfm.path, "/dev_hdd0") == 0 && g_tfm.sel == 1);
    CHECK(fm_up(&g_tfm, fm_list, NULL) == 1 && g_tfm.path[0] == '\0' && g_tfm.sel == 0);
    /* a drive that can't be read */
    g_tfm.sel = 3;
    CHECK(fm_enter(&g_tfm, fm_list, NULL) == 1 && g_tfm.failed && g_tfm.n == 0);
    CHECK(fm_up(&g_tfm, fm_list, NULL) == 1 && g_tfm.sel == 3);
}

/* background thumbnails: made by the worker, nearest first, read back from the cache */
static int g_thumb_decodes;
static int fake_thumb(const char *path, int w, int h, unsigned char *rgba)
{
    (void)path;
    g_thumb_decodes++;
    memset(rgba, 0x80, (size_t)w * h * 4u);
    return strstr(path, "bad") ? -1 : 0;
}

static void test_bgthumb(void)
{
    static const char names[3][128] = { "a.jpg", "bad.jpg", "c.png" };
    BgtHost h;
    printf("background thumbnails\n");
    memfs_reset();
    memset(&h, 0, sizeof(h));
    h.decode = fake_thumb;
    h.read_at = mem_read_at;
    h.write_file = memfs_write_file;
    h.dir = "/bgs";
    bgt_setup(&h);
    bgt_set_files(names, 3);
    CHECK(bgt_state(0) == BGT_NONE && bgt_tex(0) == -1);
    g_thumb_decodes = 0;
    bgt_focus(2);
    bgt_run_now();
    CHECK(g_thumb_decodes == 3 && bgt_state(0) == BGT_READY && bgt_state(1) == BGT_FAILED && bgt_state(2) == BGT_READY);
    CHECK(memfs_find("/bgs/.a.jpg.thumb") && memfs_find("/bgs/.c.png.thumb") && !memfs_find("/bgs/.bad.jpg.thumb"));
    bgt_tick();
    CHECK(bgt_tex(0) == TEX_BGT0 && bgt_tex(2) == TEX_BGT0 + 1 && bgt_tex(0) == TEX_BGT0);
    CHECK(bgt_tex(1) == -1);
    /* a new list keeps what's made; the next start reads the cache instead of decoding */
    {
        static const char names2[2][128] = { "c.png", "d.jpg" };
        bgt_set_files(names2, 2);
        CHECK(bgt_state(0) == BGT_READY && bgt_state(1) == BGT_NONE);
    }
    bgt_set_files(NULL, 0);
    bgt_set_files(names, 3);
    g_thumb_decodes = 0;
    bgt_run_now();
    CHECK(g_thumb_decodes == 1 && bgt_state(0) == BGT_READY && bgt_state(2) == BGT_READY);   /* only bad.jpg again */
    bgt_set_files(NULL, 0);
    memfs_reset();
}

/* the Controls page, the File Manager and the drawer's round buttons in the app */
static int g_fm_launches;
static char g_fm_req[LAUNCH_CMD_MAX];
static int fm_launch(const char *req) { g_fm_launches++; sf_strlcpy(g_fm_req, req, sizeof(g_fm_req)); return 0; }

static void test_app_140(void)
{
    AppHost host;
    int i;
    printf("1.4.0 pages\n");
    lib_clear(&g_lib);
    memset(&host, 0, sizeof(host));
    host.fs_list = fm_list;
    host.launch = fm_launch;
    g_fm_launches = 0;
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(ctl_is_default(g_app.ctl_map));
    /* Controls: Cross does Back from now on (Circle launches) */
    CHECK(flow_goto(ROW_F_CONTROLS));
    tap(SFB_CROSS);
    CHECK(g_app.about && g_app.card == CARD_CONTROLS && g_app.ctl_row == 0);
    for (i = 0; i < 4; i++) { ui_draw(&g_app); run_frames(0, 0.05f); }
    tap(SFB_RIGHT);
    CHECK(g_app.ctl_map[CTL_CROSS] == CTL_CIRCLE && g_app.ctl_map[CTL_CIRCLE] == CTL_CROSS);
    CHECK_STR(g_app.settings.buttons, "1023456789");
    {   /* the controls bar shows the button that does it now */
        BarLayout L;
        ui_draw(&g_app);
        ui_bar_layout(0, &L);
        CHECK(L.g[0].item[0].icon == ICON_CIRCLE && strcmp(L.g[0].label, "Launch") == 0);
    }
    /* 1.5.1: menus aren't mapped: ✖ still selects and ◯ still goes back here */
    for (i = 0; i < CTL_COUNT; i++) tap(SFB_DOWN);
    CHECK(g_app.ctl_row == CTL_COUNT);
    for (i = 0; i < 4; i++) { ui_draw(&g_app); run_frames(0, 0.05f); }
    tap(SFB_CROSS);                                           /* Reset to Default */
    CHECK(ctl_is_default(g_app.ctl_map) && g_app.about);
    CHECK_STR(g_app.settings.buttons, "0123456789");
    tap(SFB_CIRCLE);                                          /* back: as it was when it opened, so no question */
    CHECK(!g_app.about && !g_app.ctl_confirm);
    tap(SFB_CIRCLE); run_frames(0, 0.1f);                     /* to the sections */
    /* File Manager: drives, a folder, a package */
    CHECK(flow_goto(ROW_F_FILES));
    tap(SFB_CROSS);
    CHECK(g_app.about && g_app.card == CARD_FILES && app_fm()->n == 4);
    for (i = 0; i < 4; i++) { ui_draw(&g_app); run_frames(0, 0.05f); }
    tap(SFB_CROSS);                                           /* the hard drive */
    CHECK(strcmp(app_fm()->path, "/dev_hdd0") == 0);
    tap(SFB_DOWN); tap(SFB_CROSS);                            /* packages */
    CHECK(strcmp(app_fm()->path, "/dev_hdd0/packages") == 0 && app_fm()->n == 2);
    for (i = 0; i < 4; i++) { ui_draw(&g_app); run_frames(0, 0.05f); }
    tap(SFB_DOWN);                                            /* My Game (EU).pkg (folders, then by name: cover.jpg first) */
    CHECK(app_fm()->e[app_fm()->sel].kind == FM_K_PKG);
    tap(SFB_CROSS);
    CHECK(g_app.fm_confirm);
    for (i = 0; i < 4; i++) { ui_draw(&g_app); run_frames(0, 0.05f); }
    tap(SFB_CIRCLE);                                          /* not now */
    CHECK(!g_app.fm_confirm && g_app.about && g_fm_launches == 0);
    tap(SFB_UP); tap(SFB_CROSS);                              /* a picture: nothing to open */
    CHECK(!g_app.fm_confirm && strcmp(app_fm()->path, "/dev_hdd0/packages") == 0);
    tap(SFB_DOWN); tap(SFB_CROSS); tap(SFB_CROSS);            /* install */
    CHECK(g_fm_launches == 1 && g_app.exiting && g_app.launched);
    CHECK_STR(g_fm_req, "/wait.ps3?xmb;/install_ps3/dev_hdd0/packages/My%20Game%20(EU).pkg");
    run_frames(0, EXIT_FADE_TIME + 0.2f);
    CHECK(g_app.quit);

    /* ◯ in the File Manager goes up a folder, at the drives it closes */
    app_init(&g_app, &g_lib, &host);
    run_frames(0, LOAD_MIN_TIME + 1.5f);
    CHECK(flow_goto(ROW_F_FILES));
    tap(SFB_CROSS); tap(SFB_CROSS);
    CHECK(strcmp(app_fm()->path, "/dev_hdd0") == 0);
    tap(SFB_CIRCLE);
    CHECK(g_app.about && app_fm()->path[0] == '\0');
    tap(SFB_CIRCLE);
    CHECK(!g_app.about && g_app.panel_open);
    /* the About card draws */
    tap(SFB_CIRCLE); run_frames(0, 0.1f);
    for (i = 0; i < 8 && g_app.rows[g_app.row] != ROW_F_ABOUT; i++) tap(SFB_DOWN);
    tap(SFB_CROSS);
    CHECK(g_app.about && g_app.card == CARD_ABOUT);
    for (i = 0; i < 6; i++) { ui_draw(&g_app); run_frames(0, 0.05f); }
    tap(SFB_CIRCLE);
    /* the round Home button: back to the XMB */
    for (i = 0; i < 8; i++) tap(SFB_UP);
    CHECK(g_app.hdr_sel == HDR_HOME);
    tap(SFB_CROSS);
    CHECK(g_app.exiting && !g_app.poweroff);
    run_frames(0, EXIT_FADE_TIME + 0.2f);
    CHECK(g_app.quit);
    /* a saved mapping is read at the next start */
    {
        Settings s2;
        settings_defaults(&s2);
        settings_parse_line(&s2, "buttons=2103456789");
        CHECK_STR(s2.buttons, "2103456789");
    }
}

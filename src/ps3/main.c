/* main.c - Cover Flow Pro PS3 entry point (PSL1GHT + Tiny3D).
 *
 * Frame: read pads -> app_update (portable core) -> ui_draw (portable,
 * through render_tiny3d.c) -> tiny3d_Flip (waits for vblank, also runs
 * sysUtilCheckCallback).
 *
 * Exit paths (all end in a normal return from main = back to XMB):
 *   - hold ◯ 1.5 s on the cover flow  -> fade -> loop ends
 *   - Flow settings > Quit to XMB      -> fade -> loop ends
 *   - XMB "Quit game" (SYSUTIL_EXIT_GAME): our slot-0 callback saves settings
 *     and logs first; Tiny3D's own slot-3 callback then calls exit(0)
 *     (see tiny3d.c), which runs our atexit handler. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/systime.h>
#include <sys/thread.h>
#include <sys/file.h>
#include <stdint.h>
#include <ppu-lv2.h>
#include <sysutil/sysutil.h>
#include <tiny3d.h>

#include "app.h"
#include "audio_out.h"
#include "draw.h"
#include "log.h"
#include "sound.h"
#include "ps3_platform.h"
#include "ps3_cobra.h"
#include "ui.h"

#define VERTEX_BUFFER_BYTES (8u * 1024u * 1024u)   /* 1.6.8: two 4 MB halves, one per frame in flight (was one 4 MB buffer) */
#define TEXTURE_POOL_BYTES  (48u * 1024u * 1024u)   /* UI atlases, case images, the background (1.3.0: 1920x1080, was 32 MB) */

static Library g_lib;
static App g_app;
static unsigned char g_scratch[UI_SCRATCH_BYTES];
static volatile int g_sys_exit;
static int g_saved_on_exit;
static unsigned free_ram_kb(void);           /* 1.6.8 */

static double now_seconds(void)
{
    u64 sec = 0, nsec = 0;
    sysGetCurrentTime(&sec, &nsec);
    return (double)sec + (double)nsec * 1e-9;
}

static void sysutil_cb(u64 status, u64 param, void *usrdata)
{
    (void)param; (void)usrdata;
    switch (status) {
    case SYSUTIL_EXIT_GAME:
        g_sys_exit = 1;
        log_printf("sysutil: exit requested from XMB");
        /* Tiny3D's callback (slot 3) calls exit(0) right after this one */
        if (!g_saved_on_exit) { app_save(&g_app); g_saved_on_exit = 1; }
        break;
    case SYSUTIL_MENU_OPEN:
        log_printf("sysutil: XMB menu opened");
        break;
    case SYSUTIL_MENU_CLOSE:
        log_printf("sysutil: XMB menu closed");
        break;
    case SYSUTIL_OSK_LOADED: case SYSUTIL_OSK_DONE: case SYSUTIL_OSK_UNLOADED:
    case SYSUTIL_OSK_INPUT_ENTERED: case SYSUTIL_OSK_INPUT_CANCELED:
        ps3_osk_event(status);           /* 1.3.0: the Web tab's keyboard */
        break;
    default:
        break;
    }
}

/* Background thread for the library scan (sys/thread.h, verified against
 * PSL1GHT: sysThreadCreate(id, entry, arg, prio, stack, flags, name),
 * sysThreadExit(u64)). Priority 1500 is below the main thread's usual 1000
 * so drawing always wins. */
typedef struct { void (*fn)(void *); void *arg; int owned; } AsyncJob;

static void async_entry(void *p)
{
    AsyncJob *j = (AsyncJob *)p;
    void (*fn)(void *) = j->fn;
    void *arg = j->arg;
    if (j->owned) free(j);
    fn(arg);
    sysThreadExit(0);
}

/* 1.4.0: every job its own record (the scan and the background pictures can
 * run at the same time; one shared record let the second overwrite the first) */
static int run_async(void (*fn)(void *), void *arg)
{
    sys_ppu_thread_t tid;
    AsyncJob *j = (AsyncJob *)malloc(sizeof(*j));
    if (!j) return -1;
    j->fn = fn; j->arg = arg; j->owned = 1;
    if (sysThreadCreate(&tid, async_entry, j, 1500, 256 * 1024, 0, (char *)"sf_job") != 0) { free(j); return -1; }
    return 0;
}

/* 1.4.0: start-up trace. Each step is written to boot.txt and flushed to the
 * disk at once (lv2 calls, no stdio buffer), so a start that hangs shows how
 * far it got even after the console is switched off. A boot.txt that never
 * reached "running" is kept as boot_fail.txt, so starting again doesn't
 * write over it. */
#define BOOT_PATH      SF_DATA_DIR "/boot.txt"
#define BOOT_FAIL_PATH SF_DATA_DIR "/boot_fail.txt"
static s32 g_boot_fd = -1;
static double g_boot_t0;
static char g_boot_prev[160];      /* what the last start's trace ended with, if it didn't finish */

static double now_seconds(void);

static void boot_open(void)
{
    s32 fd;
    char buf[2048];
    u64 got = 0;
    g_boot_t0 = now_seconds();
    if (sysLv2FsOpen(BOOT_PATH, SYS_O_RDONLY, &fd, 0, NULL, 0) == 0) {
        if (sysLv2FsRead(fd, buf, sizeof(buf) - 1, &got) != 0) got = 0;
        sysLv2FsClose(fd);
        buf[got] = '\0';
        if (got > 0 && !strstr(buf, " running")) {
            const char *last = buf;
            char *nl;
            while ((nl = strchr(last, '\n')) && nl[1]) last = nl + 1;
            snprintf(g_boot_prev, sizeof(g_boot_prev), "%s", last);
            if ((nl = strchr(g_boot_prev, '\n'))) *nl = '\0';
            sysLv2FsUnlink(BOOT_FAIL_PATH);
            sysLv2FsRename(BOOT_PATH, BOOT_FAIL_PATH);
        }
    }
    if (sysLv2FsOpen(BOOT_PATH, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &g_boot_fd, 0666, NULL, 0) != 0) g_boot_fd = -1;
}

static void boot_step(const char *what)
{
    char line[96];
    u64 wr = 0;
    int n;
    if (g_boot_fd < 0) return;
    n = snprintf(line, sizeof(line), "%7.3f %s\n", now_seconds() - g_boot_t0, what);
    if (n > 0 && sysLv2FsWrite(g_boot_fd, line, (u64)n, &wr) == 0) sysLv2FsFsync(g_boot_fd);
}

static void boot_close(void)
{
    if (g_boot_fd < 0) return;
    sysLv2FsClose(g_boot_fd);
    g_boot_fd = -1;
}

/* 1.3.0: the Web tab's own thread (downloads and decoding), below drawing */
static AsyncJob g_web_job;
static int web_thread_start(void (*fn)(void *), void *arg)
{
    sys_ppu_thread_t tid;
    g_web_job.fn = fn;
    g_web_job.arg = arg;
    if (sysThreadCreate(&tid, async_entry, &g_web_job, 1600, 256 * 1024, 0, (char *)"cfp_web") != 0) return -1;
    return 0;
}

static void ms_sleep(int ms) { sysUsleep(ms > 0 ? (u32)ms * 1000u : 200u); }

static WebHost g_webhost;

/* 1.2.1: the log is written by its own low-priority thread, so a slow HDD
 * write never holds up a frame (see log.c). */
static sys_ppu_thread_t g_log_tid;
static volatile int g_log_run;

static void log_thread(void *p)
{
    (void)p;
    while (g_log_run) { log_pump(); sysUsleep(250 * 1000); }
    log_pump();
    sysThreadExit(0);
}

static void log_thread_start(void)
{
    g_log_run = 1;
    if (sysThreadCreate(&g_log_tid, log_thread, NULL, 2500, 64 * 1024, THREAD_JOINABLE, (char *)"sf_log") != 0) {
        g_log_run = 0;              /* no thread: keep writing each line at once */
        return;
    }
    log_set_async(1);
}

static void log_thread_stop(void)
{
    u64 rv;
    if (!g_log_run) return;
    g_log_run = 0;
    sysThreadJoin(g_log_tid, &rv);
    log_set_async(0);
}

/* Clean power off: webMAN MOD's /shutdown.ps3 shuts down through the VSH,
 * exactly like the XMB's "Turn Off System". (lv2 syscall 379 with 0x1100,
 * used in fix 12, cuts power without the VSH saving its state, so the next
 * boot reported "The system was not turned off properly".) */
static int power_off_via_webman(void)
{
    return ps3_webman_get("/shutdown.ps3");
}

/* 1.6.6: a game mounted by Cover Flow Pro itself (ps3_cobra.c) */
static int own_mount(int plat, const char *path)
{
    if (plat != PLAT_PS3) return -1;
    return ps3_cobra_mount_ps3_iso(path);
}

/* Launch: webMAN mounts and starts the game once Cover Flow Pro is back at the XMB */
static int launch_via_webman(const char *request)
{
    return ps3_webman_send(request);
}

/* webMAN re-indexes every NTFS drive it has mounted; its answer reads
 * "NTFS VOLUMES: <n> ... <games> ..." (include/cmd/refresh.h) */
static int ntfs_refresh(void)
{
    char resp[600];
    const char *p;
    int games = -1;
    if (ps3_webman_get_wait("/refresh.ps3?prepntfs", 180, resp, sizeof(resp)) != 0) return -1;
    p = strstr(resp, "NTFS VOLUMES:");
    log_printf("ntfs: webMAN: %.120s", p ? p : resp);
    if (p) {
        const char *q = strstr(p, "\">");                    /* " - <a href=...>N</a> games" */
        if (q) games = atoi(q + 2);
        else games = 0;
    }
    return games < 0 ? 0 : games;
}

static void read_wm_config(WmConfig *cfg)
{
    unsigned char buf[1024];
    size_t n = 0;
    FILE *f = fopen(WM_CONFIG_PATH, "rb");
    if (f) { n = fread(buf, 1, sizeof(buf), f); fclose(f); }
    if (!launch_parse_wm_config(buf, n, cfg) && f)
        log_printf("launch: %s not understood (%u bytes, starts %02x %02x %02x %02x)", WM_CONFIG_PATH, (unsigned)n,
                   n > 0 ? buf[0] : 0, n > 1 ? buf[1] : 0, n > 2 ? buf[2] : 0, n > 3 ? buf[3] : 0);
}

static void on_exit_handler(void)
{
    static int done;
    if (done) return;           /* called directly before power-off, then again by atexit */
    done = 1;
    if (!g_saved_on_exit) { app_save(&g_app); g_saved_on_exit = 1; }
    web_shutdown();
    ps3_covers_stop();
    ps3_audio_stop();
    log_printf("shutdown");
    log_thread_stop();
    log_close();
    sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
    ps3_pad_end();
}

/* 1.5.1: a developer's screenshot. webMAN can only photograph the XMB, so
 * when <data>/shot.req appears (put there over FTP) the last finished frame
 * is saved as <data>/shot.bmp (24-bit, full size) and the request removed.
 * Checked once a second; costs nothing otherwise. Call it once the last
 * flip has happened: the frame shown is then complete. */
#define SHOT_REQ APP_DATA_DIR "/shot.req"
#define SHOT_BMP APP_DATA_DIR "/shot.bmp"
static void put_le32(unsigned char *p, uint32_t v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }
static void dev_screenshot_poll(void)
{
    static int tick;
    sysFSStat st;
    const u32 *fb;
    int w = (int)Video_Resolution.width, h = (int)Video_Resolution.height, x, y, rowb;
    unsigned char hdr[54], *row;
    FILE *f;
    if (++tick < 60) return;
    tick = 0;
    if (sysLv2FsStat(SHOT_REQ, &st) != 0) return;
    sysLv2FsUnlink(SHOT_REQ);
    ps3_render_wait_frame_done();   /* 1.6.8: the frame just sent is still being drawn: wait until it is shown */
    fb = (const u32 *)Video_buffer[Video_currentBuffer ^ 1];    /* the one just shown (Tiny3D swaps after its flip) */
    rowb = (w * 3 + 3) & ~3;
    row = (unsigned char *)malloc((size_t)rowb);
    f = fopen(SHOT_BMP, "wb");
    if (!row || !f || !fb) { if (f) fclose(f); free(row); log_printf("shot: couldn't save"); return; }
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    put_le32(hdr + 2, (uint32_t)(54 + rowb * h)); put_le32(hdr + 10, 54); put_le32(hdr + 14, 40);
    put_le32(hdr + 18, (uint32_t)w); put_le32(hdr + 22, (uint32_t)h);
    hdr[26] = 1; hdr[28] = 24;
    put_le32(hdr + 34, (uint32_t)(rowb * h));
    fwrite(hdr, 1, sizeof(hdr), f);
    memset(row, 0, (size_t)rowb);
    for (y = h - 1; y >= 0; y--) {                               /* BMP rows go bottom-up */
        const u32 *src = (const u32 *)((const unsigned char *)fb + (size_t)y * (size_t)Video_pitch);
        for (x = 0; x < w; x++) {
            u32 c = src[x];                                      /* A8R8G8B8 */
            row[x * 3] = (unsigned char)c; row[x * 3 + 1] = (unsigned char)(c >> 8); row[x * 3 + 2] = (unsigned char)(c >> 16);
        }
        fwrite(row, 1, (size_t)rowb, f);
    }
    fclose(f);
    free(row);
    log_printf("shot: saved %dx%d to %s", w, h, SHOT_BMP);
}

/* Frame-time log: a summary every 10 s plus any frame slower than 50 ms
 * (rate-limited), so a pasted log shows whether the app keeps 60 fps. */
static void frame_stats(float dt, double upd_s, double draw_s, double wait_s)
{
    static float acc, worst;
    static double draw_acc, wait_acc, draw_worst, upd_acc;
    static int frames, slow_logged;
    acc += dt; frames++;
    draw_acc += draw_s; wait_acc += wait_s; upd_acc += upd_s;
    if (dt > worst) worst = dt;
    if (draw_s > draw_worst) draw_worst = draw_s;
    if (dt >= 0.05f && slow_logged < 40) {
        log_printf("perf: slow frame %.0f ms (update %.1f ms, draw %.1f ms, flip wait %.1f ms)", dt * 1000.0f, upd_s * 1000.0, draw_s * 1000.0, wait_s * 1000.0);
        slow_logged++;
    }
    if (acc >= 10.0f) {
        /* 1.6.8: CPU time = update + draw; the RSX draws the frame before
         * meanwhile, and "flip wait" is what is left of the frame after both
         * (near 0: the CPU is the limit; the RSX's own time isn't measured) */
        log_printf("perf: %.1f fps average, worst frame %.0f ms; update avg %.1f ms, draw avg %.1f ms (worst %.1f), flip wait avg %.1f ms; vertices %u KB, commands %u KB, texture waits %u, RAM free %u KB",
                   (float)frames / acc, worst * 1000.0f, upd_acc * 1000.0 / frames, draw_acc * 1000.0 / frames, draw_worst * 1000.0,
                   wait_acc * 1000.0 / frames, g_r3_frame.vbytes_peak / 1024u, g_r3_frame.cmd_peak / 1024u, g_r3_frame.tex_waits, free_ram_kb());
        memset(&g_r3_frame, 0, sizeof(g_r3_frame));
        acc = 0.0f; worst = 0.0f; frames = 0;
        draw_acc = wait_acc = draw_worst = upd_acc = 0.0;
    }
}

static void setup_screen(void)
{
    Screen s;
    float vw = (float)Video_Resolution.width, vh = (float)Video_Resolution.height;
    float display_aspect;
    /* HD modes have square pixels. For SD (480/576) use the console's TV
     * aspect setting. UNVERIFIED: Tiny3D's Video_aspect == 1 means 4:3
     * (VIDEO_ASPECT_4_3) as in PSL1GHT's video.h. */
    if (vh >= 700.0f) display_aspect = vw / vh;
    else display_aspect = (Video_aspect == 1) ? (4.0f / 3.0f) : (16.0f / 9.0f);
    s.W = 848.0f;            /* Tiny3D 2D virtual space */
    s.H = 512.0f;
    s.pa = display_aspect * 512.0f / 848.0f;
    s.px = vh / 512.0f;
    d_set_screen(&s);
    /* Map the 848x512 virtual space onto the WHOLE screen (Tiny3D's default
     * 720p viewport leaves an overscan border). UNVERIFIED semantics:
     * scale = output pixels per virtual unit, inferred from tiny3d.c's own
     * defaults (e.g. 848/611 at 720p). */
    tiny3d_UserViewport(1, 0.0f, 0.0f, vw / 848.0f, vh / 512.0f, vw / 1920.0f, vh / 1080.0f);
    log_printf("video: %dx%d, display aspect %.3f, pixel aspect %.4f", (int)vw, (int)vh, display_aspect, s.pa);
}

/* 1.6.0: the theme pictures that come with the package (USRDIR/themes),
 * copied into the backgrounds folder once per set (a marker file says it's
 * done; a new set replaces the files of the same names), where the
 * Background carousel and the themes find them */
#define SF_THEMES_SRC    "/dev_hdd0/game/" SF_APPID "/USRDIR/themes"
#define SF_THEMES_MARK   SF_DATA_DIR "/.themes_3"   /* 1.6.1: the animated themes' still parts */
static void install_theme_pictures(void)
{
    static FsEntry ent[32];
    static unsigned char buf[64 * 1024];
    int n, i, copied = 0;
    FILE *m;
    if (ps3_fs_exists(SF_THEMES_MARK)) return;
    n = ps3_fs_list(NULL, SF_THEMES_SRC, ent, 32);
    for (i = 0; i < n; i++) {
        char src[512], dst[512];
        FILE *in, *out;
        size_t got;
        if (ent[i].is_dir || ent[i].name[0] == '.') continue;
        snprintf(src, sizeof(src), "%s/%s", SF_THEMES_SRC, ent[i].name);
        snprintf(dst, sizeof(dst), "%s/%s", SF_BG_DIR, ent[i].name);
        in = fopen(src, "rb");
        out = in ? fopen(dst, "wb") : NULL;
        {   /* the carousel's thumbnail of the old picture (bgthumb.c: .<name>.thumb) */
            char th[512];
            snprintf(th, sizeof(th), "%s/.%s.thumb", SF_BG_DIR, ent[i].name);
            sysLv2FsUnlink(th);
        }
        if (in && out) {
            while ((got = fread(buf, 1, sizeof(buf), in)) > 0) fwrite(buf, 1, got, out);
            copied++;
        }
        if (out) fclose(out);
        if (in) fclose(in);
    }
    m = fopen(SF_THEMES_MARK, "wb");
    if (m) fclose(m);
    log_printf("themes: %d of %d pictures put in %s", copied, n > 0 ? n : 0, SF_BG_DIR);
}

/* ---- the sound and the screen at start (1.6.1, 1.6.2) ----------------------
 * With the PS3's audio output on Dolby Digital (HDMI to a TV) the TV got
 * loud static for as long as Cover Flow Pro was open, though every sample
 * the app made was right (recorded on the console and checked: clean, on
 * time, never overwritten); games and the XMB were fine. Tried on the
 * console: setting Dolby again after the video set-up, and not setting the
 * video up at all (below): static all the time either way. Plain stereo PCM
 * plays right, so:
 *   - PARAM.SFO (sfo.xml) says SOUND_FORMAT 1, stereo PCM only (it said 279,
 *     the homebrew template's: PCM 2/5.1/7.1 and Dolby Digital). The system
 *     sets the TV's audio to stereo as it starts the app, as for any game
 *     that only has stereo, and puts the user's own setting back on the XMB.
 *     No burst of static at the start any more (1.6.1 switched it itself,
 *     first thing in main(): the TV heard a few seconds of static).
 *   - audio_out_stereo() still does it if the output isn't stereo PCM (a
 *     system that didn't read SOUND_FORMAT). Nothing is restored at exit:
 *     the XMB does that (restoring it here brought the static back for the
 *     app's last seconds).
 *   - Tiny3D's video set-up (tiny3d_Init: videoConfigure, wrapped by the
 *     linker: Makefile --wrap) restarts the HDMI output only to say what the
 *     screen already is (the XMB's 1080p, its lines 8192 bytes apart where
 *     Tiny3D wants 7680): when that's all, Tiny3D takes the screen's line
 *     length (it reads Video_pitch again after the call, for its buffers)
 *     and the call is left out. */
static cfpAudioOutConfiguration g_ao_was;
static s32 g_ao_rc_get = -1, g_ao_rc_set = -1;
static char g_vc_note[200];

s32 __real_videoConfigure(s32 videoOut, videoConfiguration *config, void *option, s32 blocking);
s32 __wrap_videoConfigure(s32 videoOut, videoConfiguration *config, void *option, s32 blocking)
{
    videoConfiguration cur;
    s32 rc;
    memset(&cur, 0, sizeof(cur));
    rc = videoGetConfiguration((u32)videoOut, &cur, NULL);
    if (rc == 0 && cur.resolution == config->resolution && cur.format == config->format && cur.aspect == config->aspect &&
        cur.pitch > config->pitch && (cur.pitch & 63u) == 0) {
        config->pitch = cur.pitch;       /* the screen's own line length */
        Video_pitch = (int)cur.pitch;
    }
    if (rc == 0 && cur.resolution == config->resolution && cur.format == config->format &&
        cur.pitch == config->pitch && cur.aspect == config->aspect) {
        snprintf(g_vc_note, sizeof(g_vc_note), "video: already resolution %u, format %u, aspect %u, lines %u bytes: not set again",
                 (unsigned)cur.resolution, (unsigned)cur.format, (unsigned)cur.aspect, (unsigned)cur.pitch);
        return 0;
    }
    snprintf(g_vc_note, sizeof(g_vc_note), "video: was resolution %u, format %u, aspect %u, lines %u (rc %08x); set %u, %u, %u, %u",
             (unsigned)cur.resolution, (unsigned)cur.format, (unsigned)cur.aspect, (unsigned)cur.pitch, (unsigned)rc,
             (unsigned)config->resolution, (unsigned)config->format, (unsigned)config->aspect, (unsigned)config->pitch);
    return __real_videoConfigure(videoOut, config, option, blocking);
}

/* 1.6.8: Tiny3D gives the RSX a 64 KB command buffer (rsxutil.c init_screen
 * -> rsxtiny_Init -> gcmInitBody). A frame's commands are several times that,
 * so the CPU could only ever be 64 KB ahead of the RSX: building frame N+1
 * while the RSX draws frame N needs room for a whole frame. The I/O memory
 * Tiny3D maps for it is twice the vertex buffer (16 MB); the command buffer
 * takes 1 MB of it, as in the PSL1GHT samples (rsxInit, CB_SIZE 0x100000).
 * The rest of that memory stays unused as before. */
#define CMD_BUFFER_BYTES (1024u * 1024u)
static u32 g_cmd_bytes;
s32 __real_gcmInitBody(gcmContextData **ctx, const u32 cmdSize, const u32 ioSize, const void *ioAddress);
s32 __wrap_gcmInitBody(gcmContextData **ctx, const u32 cmdSize, const u32 ioSize, const void *ioAddress)
{
    u32 n = cmdSize;
    if (cmdSize < CMD_BUFFER_BYTES && ioSize >= 2u * CMD_BUFFER_BYTES) n = CMD_BUFFER_BYTES;
    g_cmd_bytes = n;
    ps3_render_cmd_ring(ioAddress, n);
    return __real_gcmInitBody(ctx, n, ioSize, ioAddress);
}

/* 1.6.8: main memory left for the app (lv2 sys_memory_get_user_memory_size) */
static unsigned free_ram_kb(void)
{
    struct { u32 total, avail; } mi = { 0, 0 };
    lv2syscall1(352, (u64)(uintptr_t)&mi);
    return (unsigned)(mi.avail / 1024u);
}

static void audio_out_stereo(void)
{
    cfpAudioOutConfiguration c;
    memset(&g_ao_was, 0, sizeof(g_ao_was));
    g_ao_rc_get = cfpAudioOutGetConfiguration(CFP_AUDIO_OUT_PRIMARY, &g_ao_was, NULL);
    if (g_ao_rc_get == 0 && g_ao_was.encoder == CFP_AUDIO_OUT_CODING_LPCM && g_ao_was.channel == 2) { g_ao_rc_set = 0; return; }
    memset(&c, 0, sizeof(c));
    c.channel = 2;
    c.encoder = CFP_AUDIO_OUT_CODING_LPCM;
    g_ao_rc_set = cfpAudioOutConfigure(CFP_AUDIO_OUT_PRIMARY, &c, NULL, 1);
    g_ao_rc_set = g_ao_rc_set == 0 ? 1 : g_ao_rc_set;   /* 1: changed here */
}

static void audio_out_log(void)
{
    static const char *const enc[] = { "PCM", "Dolby Digital", "DTS" };
    log_printf("audio out: %u ch %s at start%s (rc %08x, %08x)",
               (unsigned)g_ao_was.channel, g_ao_was.encoder < 3 ? enc[g_ao_was.encoder] : "?",
               g_ao_rc_set == 1 ? "; set to 2 ch PCM here" : "", (unsigned)g_ao_rc_get, (unsigned)g_ao_rc_set);
    log_printf("%s", g_vc_note);
}

int main(int argc, const char *argv[])
{
    AppHost host;
    double prev;
    int rc;
    (void)argc; (void)argv;

    audio_out_stereo();                /* 1.6.1: first, before the video set-up */
    boot_open();
    boot_step("main");
    tiny3d_Init(VERTEX_BUFFER_BYTES);
    boot_step("tiny3d");
    ps3_pad_init();
    sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, sysutil_cb, NULL);
    boot_step("pads");

    ps3_fs_mkdirs();
    boot_step("folders");
    if (log_open(SF_LOG_PATH) == 0) log_printf("==== %s %s starting ====", APP_NAME, APP_VERSION);
    if (g_boot_prev[0]) log_printf("boot: the last start stopped after \"%s\" (kept in boot_fail.txt)", g_boot_prev);
    audio_out_log();
    {   /* 1.6.6: can games be mounted without webMAN? */
        unsigned cv = 0;
        if (ps3_cobra_version(&cv) == 0) log_printf("cobra: the Cobra API answers (version %x.%02x): games can be mounted without webMAN", cv >> 8, cv & 0xFFu);
        else log_printf("cobra: the Cobra API doesn't answer: games need webMAN MOD");
    }
    log_thread_start();
    atexit(on_exit_handler);   /* registered after tiny3d_Init: runs before tiny3d_Exit */
    boot_step("log");

    install_theme_pictures();          /* 1.6.0 */
    sound_init();
    ps3_load_sounds();
    ps3_audio_start();
    boot_step("audio");
    log_printf("render: RSX command buffer %u KB, %u KB of main memory free", (unsigned)(g_cmd_bytes / 1024u), free_ram_kb());
    ps3_render_vertex_setup(VERTEX_BUFFER_BYTES);     /* 1.6.8: before the first frame */
    if (ps3_render_init(TEXTURE_POOL_BYTES) != 0) log_printf("render: texture pool allocation failed");
    if (ps3_render_init_covers() != 0) log_printf("render: cover texture allocation failed");
    boot_step("texture memory");
    rc = ui_upload_textures(g_scratch, sizeof(g_scratch));
    if (rc != 0) log_printf("render: texture upload failed (%d)", rc);
    setup_screen();
    boot_step("textures");

    memset(&host, 0, sizeof(host));
    host.fs_list = ps3_fs_list;
    host.settings_path = SF_SETTINGS_PATH;
    host.prepare = ps3_load_tab_images;
    host.run_async = run_async;
    host.own_sfo_path = "/dev_hdd0/game/" SF_APPID "/PARAM.SFO";
    host.power_off = power_off_via_webman;
    host.launch = launch_via_webman;
    host.own_mount = own_mount;                  /* 1.6.6 */
    host.read_wm_config = read_wm_config;
    host.read_at = ps3_read_at;
    host.ntfs_refresh = ntfs_refresh;
    host.music_dir = SF_MUSIC_DIR;
    host.bg_dir = SF_BG_DIR;
    host.load_bg_image = ps3_load_bg_image;
    host.bg_prepare = ps3_bg_prepare;            /* 1.4.0: decoded on a thread ... */
    host.bg_commit = ps3_bg_commit;              /* ... shown on the main one */
    host.bg_thumb = ps3_bg_thumb;                /* 1.4.0: the Background carousel */
    host.is_file = ps3_fs_is_file;
    host.write_file = ps3_fs_write_file;
    host.remove_file = ps3_fs_remove_file;
    host.covers = ps3_covers_start();
    host.http_get = ps3_http_get;          /* 0.9.2: Download Missing Covers */
    host.osk_open = ps3_osk_open;          /* 1.5.0: Search */
    host.osk_poll = ps3_osk_poll;
    host.load_image_tex = ps3_load_image_tex;   /* 1.3.0: PKGi's icon */
    {   /* 1.3.0: the Web tab */
        memset(&g_webhost, 0, sizeof(g_webhost));
        g_webhost.get = ps3_web_get;
        g_webhost.decode = ps3_web_decode;
        g_webhost.write_file = ps3_fs_write_file;
        g_webhost.read_file = ps3_fs_read_file;
        g_webhost.start_thread = web_thread_start;
        g_webhost.sleep_ms = ms_sleep;
        g_webhost.osk_open = ps3_osk_open;
        g_webhost.osk_poll = ps3_osk_poll;
        g_webhost.dir = SF_DATA_DIR "/web";
        g_webhost.bg_dir = SF_BG_DIR;
        g_webhost.sites_path = SF_DATA_DIR "/sites.txt";     /* 1.4.1: Saved Sites */
        host.web = &g_webhost;
    }
    {   /* 1.1: the real clock, different on every start (the shuffle) */
        u64 sec = 0, nsec = 0;
        sysGetCurrentTime(&sec, &nsec);
        host.seed = (uint32_t)(sec * 2654435761u) ^ (uint32_t)nsec ^ (uint32_t)((u64)sec >> 32);
        if (!host.seed) host.seed = 1;
    }
#ifdef SF_HAVE_TLS
    log_printf("network: HTTPS available (mbedTLS)");
#else
    log_printf("network: plain HTTP only (this build has no mbedTLS)");
#endif
    boot_step("host");
    app_init(&g_app, &g_lib, &host);
    boot_step("app");

    prev = now_seconds();
    while (!g_app.quit) {
        double t = now_seconds(), tu1, tw0, tw1, td1;
        float dt = (float)(t - prev);
        uint32_t held;
        prev = t;
        if (dt < 0.0f) dt = 1.0f / 60.0f;
        if (dt > 0.1f) dt = 0.1f;          /* slow frame: keep time moving, avoid jumps */
        {   /* 0.8.7: whole TV refreshes. The loop's clock wobbles by a few ms
             * while every frame is shown for exactly one refresh, so moving
             * by the measured time made fast scrolling step unevenly (doubled
             * cases on the TV). */
            const float T = 1.0f / 59.94f;
            int n = (int)(dt / T + 0.5f);
            if (n < 1) n = 1;
            dt = (float)n * T;
        }

        held = ps3_pad_read();
        if (tiny3d_MenuActive()) held = 0;          /* XMB overlay open: ignore pads */
        if (g_sys_exit) app_request_exit(&g_app, "sysutil");
        app_update(&g_app, held, dt);
        tu1 = now_seconds();

        /* Tiny3D writes every frame's vertices from the start of one buffer
         * and its Flip does not wait for the GPU, so until 1.6.7 the loop
         * waited here for the last frame to be drawn (else we overwrite
         * vertices the RSX is still drawing: flashes, torn triangles). The
         * RSX then sat idle while the CPU built the next frame. 1.6.8: each
         * frame has its own half of the buffer (ps3_render_after_flip) and
         * the CPU builds frame N+1 while the RSX draws frame N; tiny3d_Flip
         * waits for frame N's flip before it sends N+1. */
        if (!ps3_render_overlapped()) ps3_render_wait_frame_done();
        tw1 = now_seconds();
        tiny3d_Clear(0xff000000, TINY3D_CLEAR_ALL);
        /* discard only fully transparent pixels; blending does the rest */
        tiny3d_AlphaTest(1, 0x00, TINY3D_ALPHA_FUNC_GREATER);
        tiny3d_BlendFunc(1, TINY3D_BLEND_FUNC_SRC_RGB_SRC_ALPHA | TINY3D_BLEND_FUNC_SRC_ALPHA_SRC_ALPHA,
                         TINY3D_BLEND_FUNC_DST_RGB_ONE_MINUS_SRC_ALPHA | TINY3D_BLEND_FUNC_DST_ALPHA_ZERO,
                         TINY3D_BLEND_RGB_FUNC_ADD | TINY3D_BLEND_ALPHA_FUNC_ADD);
        tiny3d_Project2D();
        ps3_render_frame_begin();
        ui_draw(&g_app);
        ps3_render_frame_end();
        td1 = now_seconds();
        tiny3d_Flip();
        ps3_render_after_flip();
        tw0 = now_seconds();
        dev_screenshot_poll();                      /* 1.5.1 */
        frame_stats(dt, tu1 - t, td1 - tw1, (tw0 - td1) + (tw1 - tu1));
        if (g_boot_fd >= 0) {               /* 1.4.0: the trace ends a few seconds in */
            static int frames;
            if (++frames == 1) boot_step("first frame");
            else if (frames == 600) { boot_step("running"); boot_close(); }
        }
    }

    if (g_app.poweroff) log_printf("main loop finished, webMAN is powering the system off");
    if (g_app.launched) log_printf("main loop finished, webMAN starts \"%s\" at the XMB", g_app.last_launch);
    log_printf("main loop finished, returning to XMB");
    return 0;   /* atexit handler saves, closes the log and releases pads */
}

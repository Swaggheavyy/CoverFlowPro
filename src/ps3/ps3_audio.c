/* ps3_audio.c - feeds the portable sound mixer (sound.c) to the PS3 audio
 * port on its own thread.
 *
 * Mirrors PSL1GHT's samples/audio/audiosync: audioInit, a 2-channel 8-block
 * port at AUDIO_PORT_INITLEVEL / level 1.0, a notify event queue, and a loop
 * that waits for the "block consumed" event and fills the block after the
 * one being read (readIndex is the ADDRESS of a u64 block counter).
 * Blocks are AUDIO_BLOCK_SAMPLES (256) stereo float frames at 48 kHz. */
#include <audio/audio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/systime.h>
#include <sys/thread.h>
#include "log.h"
#include "ps3_platform.h"
#include "sound.h"
#include "music.h"

static u32 g_port;
static audioPortConfig g_cfg;
static sys_event_queue_t g_queue;
static u64 g_key;
static sys_ppu_thread_t g_tid;
static volatile int g_run;
static int g_state;   /* 0 off, 1 audio open, 2 thread running */

/* 1.6.0: the blocks are written ahead of the one being played, each once
 * (1.6.1: six ahead, 32 ms: room for the thread to be late now and then).
 * The static some heard wasn't from here (main.c: audio_out_stereo). */
#define AUDIO_AHEAD 6   /* blocks of 256 frames (5.3 ms each) written ahead */

static void audio_thread(void *arg)
{
    u32 next = 0, n = g_cfg.numBlocks ? (u32)g_cfg.numBlocks : 8u;
    int first = 1;
    (void)arg;
    while (g_run) {
        sys_event_t ev;
        f32 *start = (f32 *)((u64)g_cfg.audioDataStart);
        u32 cur, d, guard;
        sysEventQueueReceive(g_queue, &ev, 20 * 1000);
        cur = (u32)(*(u64 *)((u64)g_cfg.readIndex) % n);
        d = (next + n - cur) % n;
        if (first || d == 0 || d > AUDIO_AHEAD) { next = (cur + 1) % n; first = 0; }   /* start (or fell behind): after the one playing */
        for (guard = 0; guard < n && ((next + n - cur) % n) <= AUDIO_AHEAD && next != cur; guard++) {
            f32 *blk = start + g_cfg.channelCount * AUDIO_BLOCK_SAMPLES * next;
            sound_mix(blk, AUDIO_BLOCK_SAMPLES);
            music_mix(blk, AUDIO_BLOCK_SAMPLES);
            next = (next + 1) % n;
        }
    }
    sysThreadExit(0);
}

/* Background music decoder (music.c): reads and decodes ahead into a 2 s
 * ring that the audio thread mixes. Priority 1100: below the main thread
 * (1000) so drawing wins, above the scan and cover workers (1500) so a
 * rescan never makes the music skip. minimp3 keeps ~16 KB of scratch on
 * the stack: 128 KB. */
static sys_ppu_thread_t g_music_tid;
static volatile int g_music_run;

static void music_thread(void *arg)
{
    (void)arg;
    while (g_music_run) {
        int ms = music_decode_step();
        if (ms > 0) sysUsleep((u32)ms * 1000);
    }
    sysThreadExit(0);
}

static uint64_t music_clock_us(void)    /* 1.6.0: for the stations' cost */
{
    u64 sec = 0, nsec = 0;
    sysGetCurrentTime(&sec, &nsec);
    return (uint64_t)sec * 1000000u + (uint64_t)nsec / 1000u;
}

static void music_thread_start(void)
{
    music_set_clock(music_clock_us);
    g_music_run = 1;
    if (sysThreadCreate(&g_music_tid, music_thread, NULL, 1100, 128 * 1024, THREAD_JOINABLE, (char *)"sf_music") != 0) {
        g_music_run = 0;
        log_printf("music: decoder thread failed, no music");
    }
}

static void music_thread_stop(void)
{
    u64 rv;
    if (!g_music_run) return;
    g_music_run = 0;
    sysThreadJoin(g_music_tid, &rv);
}

void ps3_audio_start(void)
{
    audioPortParam params;
    s32 rc;
    if (g_state) return;
    rc = audioInit();
    if (rc != 0) { log_printf("audio: audioInit failed (%08x)", (unsigned)rc); return; }
    memset(&params, 0, sizeof(params));
    params.numChannels = AUDIO_PORT_2CH;
    params.numBlocks = AUDIO_BLOCK_8;
    params.attrib = AUDIO_PORT_INITLEVEL;
    params.level = 1.0f;
    rc = audioPortOpen(&params, &g_port);
    if (rc != 0) { log_printf("audio: audioPortOpen failed (%08x)", (unsigned)rc); audioQuit(); return; }
    audioGetPortConfig(g_port, &g_cfg);
    /* start silent: clear every block */
    memset((void *)(u64)g_cfg.audioDataStart, 0,
           (size_t)g_cfg.numBlocks * (size_t)g_cfg.channelCount * AUDIO_BLOCK_SAMPLES * sizeof(f32));
    rc = audioCreateNotifyEventQueue(&g_queue, &g_key);
    if (rc != 0) { log_printf("audio: event queue failed (%08x)", (unsigned)rc); audioPortClose(g_port); audioQuit(); return; }
    audioSetNotifyEventQueue(g_key);
    sysEventQueueDrain(g_queue);
    rc = audioPortStart(g_port);
    if (rc != 0) {
        log_printf("audio: audioPortStart failed (%08x)", (unsigned)rc);
        audioRemoveNotifyEventQueue(g_key); audioPortClose(g_port); sysEventQueueDestroy(g_queue, 0); audioQuit();
        return;
    }
    g_state = 1;
    g_run = 1;
    /* priority 100: well above the main thread so sound never starves */
    if (sysThreadCreate(&g_tid, audio_thread, NULL, 100, 64 * 1024, THREAD_JOINABLE, (char *)"sf_audio") != 0) {
        log_printf("audio: thread create failed, sounds off");
        g_run = 0;
        ps3_audio_stop();
        return;
    }
    g_state = 2;
    music_thread_start();
    log_printf("audio: started (%u channels, %u blocks)", (unsigned)g_cfg.channelCount, (unsigned)g_cfg.numBlocks);
}

void ps3_audio_stop(void)
{
    u64 rv;
    if (!g_state) return;
    music_thread_stop();
    if (g_state == 2) { g_run = 0; sysThreadJoin(g_tid, &rv); }
    audioPortStop(g_port);
    audioRemoveNotifyEventQueue(g_key);
    audioPortClose(g_port);
    sysEventQueueDestroy(g_queue, 0);
    audioQuit();
    g_state = 0;
    log_printf("audio: stopped");
}

/* Optional user sounds: /dev_hdd0/tmp/coverflowpro/sounds/move.wav etc.
 * Loaded before the audio thread starts (nothing is playing yet). */
#define XMB_SOUNDS_RCO "/dev_flash/vsh/resource/system_plugin.rco"

/* 1.6.0: the XMB's own sounds (Sound Style: XMB), from the console's system
 * files: read here, never copied anywhere */
static void load_xmb_sounds(void)
{
    FILE *f = fopen(XMB_SOUNDS_RCO, "rb");
    long n;
    unsigned char *buf;
    if (!f) { log_printf("sounds: %s can't be read: the XMB style uses the built-in sounds", XMB_SOUNDS_RCO); return; }
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) <= 0 || n > 4L * 1024L * 1024L) { fclose(f); return; }
    rewind(f);
    buf = (unsigned char *)malloc((size_t)n);
    if (buf && fread(buf, 1, (size_t)n, f) == (size_t)n) {
        int got = sound_load_xmb(buf, (size_t)n);
        log_printf("sounds: %d of the XMB's sounds read from the console", got);
    }
    free(buf);
    fclose(f);
}

void ps3_load_sounds(void)
{
    int i;
    load_xmb_sounds();
    for (i = 0; i < SND_COUNT; i++) {
        char path[160];
        int rc;
        snprintf(path, sizeof(path), "%s/%s", SF_SOUNDS_DIR, sound_file_name((SoundId)i));
        if (!ps3_fs_exists(path)) continue;
        rc = sound_load_wav_file((SoundId)i, path);
        if (rc == 0) log_printf("sounds: using %s", path);
        else log_printf("sounds: %s not used (%s)", path,
                        rc == -2 ? "not a 8/16-bit PCM WAV" : rc == -3 ? "out of memory" : "can't open");
    }
}

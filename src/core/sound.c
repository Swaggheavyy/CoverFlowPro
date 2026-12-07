/* sound.c - see sound.h. The sounds are 48 kHz mono 16-bit: the built-in
 * XMB-style set (sounds_data.c), the synthesized styles
 * (sfx_styles_data.c), the console's XMB sounds and the user's WAVs. Every
 * style's sounds peak at the same levels (k_peak). */
#include "sound.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const short *pcm; int len; float gain; } Sound;
typedef struct { const short *pcm; int len, pos, id; float gain; int active; } Voice;

/* the styles' sounds; [SFX_STYLE_XMB] is the console's when they've been read */
static Sound g_style[SFX_STYLE_COUNT][SND_COUNT];
static Sound g_custom[SND_COUNT];           /* the user's WAVs (pcm NULL = none) */
static short *g_xmb_pcm[SND_COUNT];
static int g_xmb_n;
static Voice g_voice[SND_VOICES];
static volatile int g_style_cur = SFX_STYLE_XMB;

/* play requests: main thread writes g_req[head], audio thread reads g_req[tail] */
#define REQ_MAX 32
static volatile int g_req[REQ_MAX];
static volatile unsigned g_req_head, g_req_tail;
static volatile int g_enabled = 1;
static volatile float g_volume = 0.8f;
static uint32_t g_play_count[SND_COUNT];

static const char *const k_names[SND_COUNT] = {
    "move.wav", "tab.wav", "open.wav", "close.wav", "change.wav", "confirm.wav"
};
static const char *const k_style_names[SFX_STYLE_COUNT] = { "XMB", "Alien", "Imperial", "Code", "Aero", "Matrix", "Y2K", "Millennium" };

const char *sound_file_name(SoundId id) { return (id >= 0 && id < SND_COUNT) ? k_names[id] : ""; }
const char *sound_style_name(int s) { return (s >= 0 && s < SFX_STYLE_COUNT) ? k_style_names[s] : k_style_names[0]; }

/* ---- built-in sounds ------------------------------------------------------ */

extern const short *const g_sound_builtin[SND_COUNT];
extern const int g_sound_builtin_len[SND_COUNT];
extern const short *const g_sfx_style[SFX_STYLE_COUNT - 1][SND_COUNT];   /* 1.6.7: sized by the enum (was [4]) */
extern const int g_sfx_style_len[SFX_STYLE_COUNT - 1][SND_COUNT];
extern const short g_intro_sound[];
extern const int g_intro_sound_len;
#define SND_INTRO_REQ SND_COUNT          /* a play request for the start-up sound */

/* each sound's loudest point once mixed, the same in every style (the
 * synthesized ones are made to these: tools/gen_sfx_styles.py) */
static const float k_peak[SND_COUNT] = { 0.22f, 0.30f, 0.32f, 0.30f, 0.24f, 0.22f };   /* 1.6.7: confirm softer (was 0.34) */

/* the gain that brings a sound's loudest sample to k_peak (at most +24 dB:
 * a near-silent clip isn't blown up into noise) */
static float peak_gain(const short *pcm, int n, int id)
{
    int k, pk = 2048;
    for (k = 0; k < n; k++) { int a = pcm[k] < 0 ? -pcm[k] : pcm[k]; if (a > pk) pk = a; }
    return k_peak[id] / (float)pk;
}

int sound_init(void)
{
    int i, s;
    memset(g_voice, 0, sizeof(g_voice));
    g_req_head = g_req_tail = 0;
    for (i = 0; i < SND_COUNT; i++) {
        if (!g_xmb_pcm[i]) {
            g_style[SFX_STYLE_XMB][i].pcm = g_sound_builtin[i];
            g_style[SFX_STYLE_XMB][i].len = g_sound_builtin_len[i];
        }
        if (!g_xmb_pcm[i]) g_style[SFX_STYLE_XMB][i].gain = peak_gain(g_sound_builtin[i], g_sound_builtin_len[i], i);
        for (s = 1; s < SFX_STYLE_COUNT; s++) {
            g_style[s][i].pcm = g_sfx_style[s - 1][i];
            g_style[s][i].len = g_sfx_style_len[s - 1][i];
            g_style[s][i].gain = 1.0f / 32768.0f;
        }
    }
    return 0;
}

/* ---- the console's XMB sounds (system_plugin.rco) -------------------------- */

static uint32_t be32(const unsigned char *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

int sound_vag_decode(const unsigned char *d, size_t len, short *out, int cap)
{
    static const int co[5][2] = { { 0, 0 }, { 60, 0 }, { 115, -52 }, { 98, -55 }, { 122, -60 } };
    uint32_t size;
    size_t p = 48, end;
    int n = 0, s1 = 0, s2 = 0;
    if (!d || len < 64 || memcmp(d, "VAGp", 4) != 0 || !out || cap <= 0) return 0;
    size = be32(d + 12);
    end = 48 + (size_t)size;
    if (end > len) end = len;
    for (; p + 16 <= end && n < cap; p += 16) {
        int sh = d[p] & 15, pr = d[p] >> 4, fl = d[p + 1], k;
        if (pr > 4) pr = 0;
        for (k = 0; k < 28 && n < cap; k++) {
            int nib = (d[p + 2 + k / 2] >> ((k & 1) ? 4 : 0)) & 15, v;
            if (nib >= 8) nib -= 16;
            v = sh <= 12 ? (nib * 4096) >> sh : 0;
            v += (s1 * co[pr][0] + s2 * co[pr][1]) / 64;
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            out[n++] = (short)v;
            s2 = s1; s1 = v;
        }
        if (fl == 1 || fl == 7) break;           /* the end */
    }
    return n;
}

/* the XMB's name for each of our sounds */
static const char *const k_xmb_names[SND_COUNT] = {
    "SE02_Cursor", "SE05_Category_OK", "SE08_Option", "SE04_Back", "SE02_Cursor", "SE03_Normal_OK"
};

int sound_load_xmb(const unsigned char *d, size_t len)
{
    int id, found = 0;
    if (!d || len < 64) return 0;
    for (id = 0; id < SND_COUNT; id++) {
        size_t i = 0;
        int nch = 0, n = 0, k;
        short *mix = NULL, *tmp = NULL;
        while (i + 64 <= len && nch < 2) {              /* each sound is there twice: its two channels */
            const unsigned char *v = memchr(d + i, 'V', len - i);
            size_t at;
            if (!v) break;
            at = (size_t)(v - d);
            i = at + 1;
            if (at + 64 > len || memcmp(v, "VAGp", 4) != 0) continue;
            if (strncmp((const char *)v + 32, k_xmb_names[id], 16) != 0) continue;
            {
                int cap = (int)(be32(v + 12) / 16u * 28u) + 28, got;
                if (cap < 28 || cap > SND_RATE * 4) continue;
                tmp = (short *)malloc((size_t)cap * sizeof(short));
                if (!tmp) break;
                got = sound_vag_decode(v, len - at, tmp, cap);
                if (got <= 0) { free(tmp); tmp = NULL; continue; }
                if (!mix) { mix = tmp; n = got; }
                else {                                  /* the second channel: averaged in */
                    for (k = 0; k < n && k < got; k++) mix[k] = (short)(((int)mix[k] + (int)tmp[k]) / 2);
                    free(tmp);
                }
                tmp = NULL;
                nch++;
            }
        }
        if (!mix || n < 64) { free(mix); continue; }
        g_style[SFX_STYLE_XMB][id].gain = peak_gain(mix, n, id);   /* as loud as the other styles */
        free(g_xmb_pcm[id]);
        g_xmb_pcm[id] = mix;
        g_style[SFX_STYLE_XMB][id].pcm = mix;
        g_style[SFX_STYLE_XMB][id].len = n;
        found++;
    }
    g_xmb_n = found;
    return found;
}

int sound_xmb_loaded(void) { return g_xmb_n; }

/* ---- WAV ---------------------------------------------------------------- */

static uint32_t le32(const unsigned char *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint32_t le16(const unsigned char *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }

int sound_load_wav_mem(SoundId id, const unsigned char *d, size_t len)
{
    size_t pos = 12;
    uint32_t fmt = 0, ch = 0, rate = 0, bits = 0;
    const unsigned char *data = NULL;
    size_t data_len = 0, frames, out_len, i;
    short *out;
    if (id < 0 || id >= SND_COUNT) return -2;
    if (len < 12 || memcmp(d, "RIFF", 4) != 0 || memcmp(d + 8, "WAVE", 4) != 0) return -2;
    while (pos + 8 <= len) {
        uint32_t clen = le32(d + pos + 4);
        const unsigned char *c = d + pos + 8;
        size_t avail = len - pos - 8;
        if (memcmp(d + pos, "fmt ", 4) == 0 && clen >= 16 && avail >= 16) {
            fmt = le16(c); ch = le16(c + 2); rate = le32(c + 4); bits = le16(c + 14);
        } else if (memcmp(d + pos, "data", 4) == 0) {
            data = c;
            data_len = clen <= avail ? clen : avail;
        }
        pos += 8 + (size_t)clen + (clen & 1u);
    }
    if (!data || fmt != 1 || (ch != 1 && ch != 2) || (bits != 8 && bits != 16) || rate < 4000 || rate > 192000) return -2;
    frames = data_len / (ch * (bits / 8));
    if (frames == 0) return -2;
    out_len = (size_t)((double)frames * SND_RATE / rate);
    if (out_len > (size_t)SND_MAX_SECONDS * SND_RATE) out_len = (size_t)SND_MAX_SECONDS * SND_RATE;
    if (out_len == 0) return -2;
    out = (short *)malloc(out_len * sizeof(short));
    if (!out) return -3;
    for (i = 0; i < out_len; i++) {
        double src = (double)i * rate / SND_RATE;
        size_t f0 = (size_t)src, f1 = f0 + 1 < frames ? f0 + 1 : f0;
        float fr = (float)(src - (double)f0), s0 = 0.0f, s1 = 0.0f, v;
        uint32_t c;
        for (c = 0; c < ch; c++) {
            if (bits == 16) {
                s0 += (float)(int16_t)le16(data + (f0 * ch + c) * 2) / 32768.0f;
                s1 += (float)(int16_t)le16(data + (f1 * ch + c) * 2) / 32768.0f;
            } else {
                s0 += ((float)data[f0 * ch + c] - 128.0f) / 128.0f;
                s1 += ((float)data[f1 * ch + c] - 128.0f) / 128.0f;
            }
        }
        v = (s0 + (s1 - s0) * fr) / (float)ch * 32767.0f;
        out[i] = (short)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int)v);
    }
    /* loading happens before audio starts, so no voice can be playing the old one */
    free((void *)g_custom[id].pcm);
    g_custom[id].pcm = out;
    g_custom[id].len = (int)out_len;
    g_custom[id].gain = 1.0f / 32768.0f;
    return 0;
}

int sound_load_wav_file(SoundId id, const char *path)
{
    FILE *f = fopen(path, "rb");
    long n;
    unsigned char *buf;
    int rc;
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) <= 0 || n > 8L * 1024L * 1024L) { fclose(f); return -2; }
    rewind(f);
    buf = (unsigned char *)malloc((size_t)n);
    if (!buf) { fclose(f); return -3; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return -2; }
    fclose(f);
    rc = sound_load_wav_mem(id, buf, (size_t)n);
    free(buf);
    return rc;
}

static const Sound *current(int id)
{
    int st = g_style_cur;
    if (g_custom[id].pcm) return &g_custom[id];
    if (st < 0 || st >= SFX_STYLE_COUNT) st = 0;
    return &g_style[st][id];
}

int sound_is_custom(SoundId id) { return (id >= 0 && id < SND_COUNT) ? g_custom[id].pcm != NULL : 0; }
int sound_length(SoundId id) { return (id >= 0 && id < SND_COUNT) ? current(id)->len : 0; }
int sound_length_in(int style, SoundId id)
{
    return (id >= 0 && id < SND_COUNT && style >= 0 && style < SFX_STYLE_COUNT) ? g_style[style][id].len : 0;
}
uint32_t sound_play_count(SoundId id) { return (id >= 0 && id < SND_COUNT) ? g_play_count[id] : 0; }
int sound_intro_length(void) { return g_intro_sound_len; }

void sound_set_enabled(int on) { g_enabled = on ? 1 : 0; }
void sound_set_volume(float v) { g_volume = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
void sound_set_style(int s) { g_style_cur = (s >= 0 && s < SFX_STYLE_COUNT) ? s : SFX_STYLE_XMB; }
int  sound_style(void) { return g_style_cur; }

static void request(int id)
{
    unsigned h = g_req_head;
    if (h - g_req_tail >= REQ_MAX) return;          /* ring full: drop */
    g_req[h % REQ_MAX] = id;
    __sync_synchronize();
    g_req_head = h + 1;
}

void sound_play_intro(void)
{
    if (g_enabled) request(SND_INTRO_REQ);
}

void sound_play(SoundId id)
{
    unsigned h;
    if (id < 0 || id >= SND_COUNT) return;
    g_play_count[id]++;
    if (!g_enabled) return;
    h = g_req_head;
    if (h - g_req_tail >= REQ_MAX) return;          /* ring full: drop */
    g_req[h % REQ_MAX] = (int)id;
    __sync_synchronize();
    g_req_head = h + 1;
}

/* 1.6.0: a soft knee instead of a hard clip (sounds stacking up while
 * scrolling fast no longer crackle) */
static float soft(float x)
{
    float a = x < 0.0f ? -x : x;
    if (a <= 0.7f) return x;
    a = 0.7f + 0.3f * (1.0f - expf(-(a - 0.7f) / 0.3f));
    return x < 0.0f ? -a : a;
}

void sound_mix(float *out, int frames)
{
    int i, v;
    float vol = g_volume;
    /* take new requests: a repeat of a sound already near its start restarts
     * it instead of stacking (fast scrolling stays clean) */
    while (g_req_tail != g_req_head) {
        int id, slot = -1, oldest = -1, oldest_pos = -1;
        const Sound *sd;
        __sync_synchronize();
        id = g_req[g_req_tail % REQ_MAX];
        g_req_tail = g_req_tail + 1;
        if (id == SND_INTRO_REQ) {                  /* 1.6.2: the start-up sound, in a voice of its own */
            static const Sound intro_snd = { g_intro_sound, 0, 1.0f / 32768.0f };
            static Sound in;
            in = intro_snd;
            in.len = g_intro_sound_len;
            sd = &in;
        } else {
            sd = current(id);
        }
        if (!sd->pcm || sd->len <= 0) continue;
        for (v = 0; v < SND_VOICES; v++) {
            if (g_voice[v].active && g_voice[v].id == id && g_voice[v].pos < SND_RATE / 50) { slot = v; break; }
            if (!g_voice[v].active && slot < 0) slot = v;
            if (g_voice[v].active && g_voice[v].pos > oldest_pos) { oldest_pos = g_voice[v].pos; oldest = v; }
        }
        if (slot < 0) slot = oldest;
        if (slot < 0) continue;
        g_voice[slot].id = id; g_voice[slot].pcm = sd->pcm; g_voice[slot].len = sd->len; g_voice[slot].gain = sd->gain;
        g_voice[slot].pos = 0; g_voice[slot].active = 1;
    }
    for (i = 0; i < frames; i++) {
        float s = 0.0f;
        for (v = 0; v < SND_VOICES; v++) {
            Voice *vo = &g_voice[v];
            if (!vo->active) continue;
            if (vo->pos >= vo->len) { vo->active = 0; continue; }
            s += (float)vo->pcm[vo->pos++] * vo->gain;
        }
        s = soft(s * (g_enabled ? vol : 0.0f));
        out[i * 2] = s;
        out[i * 2 + 1] = s;
    }
}

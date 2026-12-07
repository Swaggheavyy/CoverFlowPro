/* ambient.c - 1.6.0: the built-in background music (see ambient.h).
 *
 * Voices (all mono, panned):
 *   PAD     two band-limited saws and a sine through a soft low-pass, slow
 *           attack and release, one per chord tone; the next chord fades in
 *           as the last one fades out
 *   BASS    a sine with a touch of its octave
 *   BELL    FM: glass (1 : 3.5), kalimba (1 : 4, short), electric piano
 *           (1 : 1 with a short "tine" at 1 : 14)
 *   PLUCK   a plucked string (Karplus-Strong), soft like a felt piano
 *   BLIP    a soft square through a low-pass (Y2K bubbly arpeggios)
 *   BUBBLE  a water drop: a sine gliding up
 *   SPARK   a tiny high ping
 *   KICK / SNARE / HAT  a soft beat (Y2K Lounge; Aero Sky: just the hats)
 * then a stereo reverb (Freeverb: 8 combs and 4 all-passes a side) and a
 * ping-pong echo. Every station is the same machine with other settings.
 * Notes come from the chord playing and the station's scale: chosen at
 * random from the seed, so a station never plays the same way twice.
 *
 * Made for the PS3's PPU, where the first version took 70-80% of a thread
 * (a PC core: 6%): each voice makes a whole chunk (64 samples) in one loop
 * with everything it needs in registers (the PPU stalls ~40 cycles whenever
 * it reads back a value it has just stored, and on jumps through a table);
 * nothing in the per-sample code moves a value between the float and the
 * integer registers (each such move goes through memory: the same stall):
 * sines are polynomials, noise comes from tables, fades and filter settings
 * are worked out once a chunk; delay lines are read a chunk ahead of being
 * written; at most MAX_SHORT short notes sound at once, and a voice stops
 * once it is 50 dB down. It runs at AMB_RATE (32 kHz: music.c brings it up
 * to 48 kHz). */
#include "ambient.h"
#include <math.h>
#include <string.h>

#define SR      ((float)AMB_RATE)
#define CHUNK   64                 /* frames between control updates (1.3 ms) */
#define NV      48                 /* voices */
#define NKS     12                 /* voices that can be plucked strings */
#define KS_MAX  (AMB_RATE / 34 + 4)  /* the longest string: 34 Hz */
#define MAX_SHORT 12               /* notes other than the pads and the bass sounding at once */
#define KILL    0.003f             /* a voice this quiet (-50 dB), past its attack, stops */
#define NZ1     4096               /* the noise tables (two, of lengths sharing no factor: */
#define NZ2     3989               /*  together they repeat after 5.7 minutes) */
#define ECHO_MAX (AMB_RATE * 3 / 2)
#define PI2     6.2831853f

enum { V_PAD = 1, V_BASS, V_BELL, V_PLUCK, V_BLIP, V_BUBBLE, V_SPARK, V_KICK, V_SNARE, V_HAT };
enum { BELL_GLASS = 0, BELL_KALIMBA = 1, BELL_EPIANO = 2 };
enum { ARP_NONE = 0, ARP_PLUCK, ARP_GLASS, ARP_BLIP };

typedef struct {
    const char *name;
    int key;                          /* MIDI root of the key (melodies) */
    float bpm;                        /* 0: free time */
    float chord_len;                  /* seconds (free time) or beats */
    const unsigned char (*chords)[5]; /* MIDI notes: [0] the bass, [1..4] the chord */
    int nchords;
    const signed char *scale; int nscale;
    float pad, pad_saw, pad_cut, pad_lfo, pad_att, pad_rel; int pad_oct;
    float bass;
    float bell; int bell_kind; float bell_rate; int bell_lo, bell_hi;
    float arp; int arp_kind; float arp_prob; int arp_div, arp_oct;
    float comp;                       /* electric piano chords on the beat (Y2K) */
    int drums;                        /* 0 none, 1 a soft beat, 2 hats only */
    float drum_level;
    float noise, noise_cut;
    float spark, spark_rate;
    float bubble, bubble_rate;
    float rev_wet, room, damp;
    float echo, echo_time;            /* beats (bpm) or seconds */
    float gain;
} Station;

/* ---- the stations ------------------------------------------------------ */

static const signed char k_pent_major[] = { 0, 2, 4, 7, 9 };
static const signed char k_pent_minor[] = { 0, 3, 5, 7, 10 };
static const signed char k_major[] = { 0, 2, 4, 5, 7, 9, 11 };

static const unsigned char k_zen[][5] = {           /* Dmaj9, Bm9, Gmaj9, Aadd9 */
    { 38, 57, 61, 64, 66 }, { 35, 54, 57, 61, 62 }, { 31, 50, 54, 57, 59 }, { 33, 52, 59, 61, 64 } };
static const unsigned char k_boot[][5] = {          /* Cmaj9, Am9, Fmaj7#11, Gsus2 */
    { 36, 52, 55, 59, 62 }, { 33, 55, 59, 60, 64 }, { 29, 52, 57, 59, 64 }, { 31, 50, 57, 62, 67 } };
static const unsigned char k_menu[][5] = {          /* Fmaj9, Em7, Dm9, Cmaj9 */
    { 41, 52, 55, 57, 60 }, { 40, 50, 55, 59, 62 }, { 38, 52, 53, 57, 60 }, { 36, 50, 52, 55, 59 } };
static const unsigned char k_y2k[][5] = {           /* Dm9, G9, Cmaj9, Am9 */
    { 38, 53, 57, 60, 64 }, { 31, 53, 57, 59, 62 }, { 36, 52, 55, 59, 62 }, { 33, 55, 59, 60, 64 } };
static const unsigned char k_aero[][5] = {          /* Emaj9, C#m9, Amaj9, B6/9 */
    { 40, 56, 59, 63, 66 }, { 37, 56, 59, 63, 64 }, { 33, 56, 59, 61, 64 }, { 35, 54, 56, 61, 63 } };
static const unsigned char k_space[][5] = {         /* Am(add9), Fmaj7, Dm9, Esus4 */
    { 33, 52, 57, 59, 60 }, { 29, 52, 57, 60, 64 }, { 38, 53, 57, 60, 64 }, { 28, 52, 57, 59, 64 } };

#define N_OF(a) ((int)(sizeof(a) / sizeof((a)[0])))
static const Station k_st[] = {
    /* Zen Garden: slow pads, kalimba, water drops, wind */
    { "Zen Garden", 62, 0.0f, 12.0f, k_zen, N_OF(k_zen), k_pent_major, N_OF(k_pent_major),
      0.22f, 0.22f, 1100.0f, 0.30f, 4.0f, 6.0f, 0,  0.06f,
      0.30f, BELL_KALIMBA, 0.45f, 12, 31,  0.0f, ARP_NONE, 0.0f, 2, 0,  0.0f, 0, 0.0f,
      0.030f, 900.0f,  0.0f, 0.0f,  0.10f, 0.10f,  0.42f, 0.90f, 0.35f,  0.16f, 0.75f, 0.65f },
    /* System Start: a slow bright swell, crystal sparkles high up, a deep sub */
    { "System Start", 60, 0.0f, 14.0f, k_boot, N_OF(k_boot), k_pent_major, N_OF(k_pent_major),
      0.24f, 0.45f, 2200.0f, 0.30f, 5.0f, 7.0f, 0,  0.16f,
      0.16f, BELL_GLASS, 0.12f, 24, 36,  0.0f, ARP_NONE, 0.0f, 2, 0,  0.0f, 0, 0.0f,
      0.018f, 3000.0f,  0.10f, 2.6f,  0.0f, 0.0f,  0.55f, 0.93f, 0.25f,  0.24f, 0.62f, 0.68f },
    /* Home Menu: a warm pad, a slow felt-piano arpeggio, a soft bass */
    { "Home Menu", 65, 66.0f, 8.0f, k_menu, N_OF(k_menu), k_major, N_OF(k_major),
      0.17f, 0.55f, 950.0f, 0.25f, 2.5f, 4.0f, 0,  0.14f,
      0.10f, BELL_GLASS, 0.06f, 19, 31,  0.26f, ARP_PLUCK, 0.55f, 2, 12,  0.0f, 0, 0.0f,
      0.012f, 1500.0f,  0.0f, 0.0f,  0.0f, 0.0f,  0.38f, 0.88f, 0.40f,  0.16f, 0.75f, 1.05f },
    /* Y2K Lounge: electric piano, a soft swung beat, bass, bubbly arpeggios */
    { "Y2K Lounge", 62, 88.0f, 8.0f, k_y2k, N_OF(k_y2k), k_pent_minor, N_OF(k_pent_minor),
      0.09f, 0.50f, 1400.0f, 0.25f, 1.5f, 2.5f, 0,  0.30f,
      0.0f, BELL_EPIANO, 0.0f, 12, 24,  0.10f, ARP_BLIP, 0.35f, 4, 24,  0.26f, 1, 0.42f,
      0.0f, 1000.0f,  0.0f, 0.0f,  0.0f, 0.0f,  0.25f, 0.82f, 0.45f,  0.20f, 0.75f, 0.94f },
    /* Aero Sky: bright airy chords, glassy sixteenths with echo, bubbles */
    { "Aero Sky", 64, 100.0f, 8.0f, k_aero, N_OF(k_aero), k_pent_major, N_OF(k_pent_major),
      0.16f, 0.35f, 2600.0f, 0.25f, 1.5f, 3.0f, 0,  0.16f,
      0.0f, BELL_GLASS, 0.0f, 12, 24,  0.16f, ARP_GLASS, 0.70f, 4, 12,  0.0f, 2, 0.15f,
      0.0f, 1000.0f,  0.05f, 0.5f,  0.12f, 0.35f,  0.40f, 0.86f, 0.30f,  0.30f, 0.75f, 0.78f },
    /* Deep Space: dark drones, an engine's hum, distant pings */
    { "Deep Space", 57, 0.0f, 18.0f, k_space, N_OF(k_space), k_pent_minor, N_OF(k_pent_minor),
      0.26f, 0.85f, 650.0f, 0.60f, 6.0f, 8.0f, 0,  0.20f,
      0.14f, BELL_GLASS, 0.10f, 12, 36,  0.0f, ARP_NONE, 0.0f, 2, 0,  0.0f, 0, 0.0f,
      0.060f, 500.0f,  0.05f, 0.3f,  0.0f, 0.0f,  0.60f, 0.95f, 0.50f,  0.40f, 0.90f, 0.63f },
};
#define NST N_OF(k_st)

int ambient_station_count(void) { return NST; }
const char *ambient_station_name(int i) { return (i >= 0 && i < NST) ? k_st[i].name : ""; }

/* ---- the machine --------------------------------------------------------- */

typedef struct {
    int type, active, rel;
    float f, ph[3], dph[3];
    float env, att, dec, relm, sus;
    float amp, pl, pr, send, esend;
    float lp, bp, cut, q, cut_base, lfo_ph, lfo_rate, lfo_depth;
    float idx, idxd, ratio, idx2, idx2d, ratio2;
    float glide;
    int hold, ks_len, ks_pos, ks_slot;
    float ks_damp, ks_last, hp, saw;
    float ks_c, ks_apx, ks_apy;        /* the string's all-pass: the fraction of a sample in its length */
} Voice;

static float g_nz1[NZ1], g_nz2[NZ2];
static int g_nzi, g_nzj, g_tbl;
static const Station *S;
static Voice g_v[NV];
static float g_ks[NKS][KS_MAX];
static int g_ks_used[NKS];
static uint32_t g_rng, g_frames, g_notes, g_len, g_fade_in, g_fade_out;
static double g_t;                     /* seconds */
static int g_chord, g_step;
static double g_next_chord, g_next_step, g_step_len;
static float g_noise_lp, g_noise_lp2, g_noise_lfo;
/* reverb */
static const int k_comb[8] = { 1215, 1293, 1390, 1476, 1548, 1623, 1695, 1760 };
static const int k_ap[4] = { 605, 480, 371, 245 };
static float g_cb[2][8][1800], g_cfs[2][8];
static int g_ci[2][8], g_clen[2][8];     /* the lengths above are at 48 kHz: scaled to AMB_RATE */
static float g_ab[2][4][650];
static int g_ai[2][4], g_alen[2][4];
static float g_fast_rel;                 /* a chord two chords back: faded in half a second */
/* echo */
static float g_eb[2][ECHO_MAX], g_efb_lp[2];
static int g_epos, g_elen;

static uint32_t rnd(void) { g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5; return g_rng; }
static float frnd(void) { return (float)(rnd() >> 8) * (1.0f / 16777216.0f); }
static float noise1(void) { return frnd() * 2.0f - 1.0f; }

static float mtof(float m) { return 440.0f * powf(2.0f, (m - 69.0f) / 12.0f); }

/* sin(2 pi ph) for ph in [0, 1): folded to a quarter turn, then a 9th-order
 * polynomial (error < 4e-6) */
static float tsin(float ph)
{
    float x = ph - 0.5f, x2;                       /* sin(2 pi ph) = -sin(2 pi x) */
    if (x > 0.25f) x = 0.5f - x;
    else if (x < -0.25f) x = -0.5f - x;
    x2 = x * x;
    return -x * (6.2831853f + x2 * (-41.341702f + x2 * (81.605249f + x2 * (-76.705859f + x2 * 42.058694f))));
}

/* a phase back into [0, 1) after a step of less than a turn */
static float wrap(float p) { return p >= 1.0f ? p - 1.0f : p; }


static float blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

static Voice *voice_new(int type)
{
    int i, best = -1, quiet = -1, nshort = 0;
    float low = 1e9f;
    for (i = 0; i < NV; i++) {
        if (!g_v[i].active) { if (best < 0) best = i; continue; }
        if (g_v[i].type != V_PAD && g_v[i].type != V_BASS) {
            nshort++;
            if (g_v[i].env < low) { low = g_v[i].env; quiet = i; }
        }
    }
    if ((type != V_PAD && type != V_BASS && nshort >= MAX_SHORT) || best < 0) best = quiet;   /* the quietest short note gives way */
    if (best < 0) return NULL;
    if (g_v[best].active && g_v[best].ks_slot >= 0) g_ks_used[g_v[best].ks_slot] = 0;
    memset(&g_v[best], 0, sizeof(Voice));
    g_v[best].type = type;
    g_v[best].active = 1;
    g_v[best].ks_slot = -1;
    g_notes++;
    return &g_v[best];
}

static void pan(Voice *v, float p)       /* 0 left .. 1 right */
{
    p = p < 0.0f ? 0.0f : p > 1.0f ? 1.0f : p;
    v->pl = tsin(0.25f + p * 0.25f);     /* cos(p * pi/2) */
    v->pr = tsin(p * 0.25f);             /* sin(p * pi/2) */
}

/* an envelope: attack (s), then decay towards sus with time constant dec (s) */
static void env(Voice *v, float att, float dec, float sus, float rel)
{
    v->att = att > 0.0005f ? 1.0f / (att * SR) : 1.0f;
    v->dec = dec > 0.0f ? expf(-1.0f / (dec * SR)) : 0.0f;
    v->sus = sus;
    v->relm = rel > 0.0f ? expf(-1.0f / (rel * SR)) : 0.0f;
}

/* ---- starting notes ---- */

static void pad_note(float m, float amp)
{
    Voice *v = voice_new(V_PAD);
    float f;
    if (!v) return;
    f = mtof(m);
    v->f = f;
    v->dph[0] = f * powf(2.0f, 7.0f / 1200.0f) / SR;
    v->dph[1] = f * powf(2.0f, -7.0f / 1200.0f) / SR;
    v->dph[2] = f / SR;
    v->ph[0] = frnd(); v->ph[1] = frnd(); v->ph[2] = frnd();
    v->amp = amp; v->saw = S->pad_saw;
    env(v, S->pad_att * (0.8f + 0.4f * frnd()), 0.0f, 1.0f, S->pad_rel);
    v->hold = -1;
    v->cut_base = S->pad_cut * (0.85f + 0.3f * frnd());
    v->q = 0.9f;
    v->lfo_ph = frnd(); v->lfo_rate = (0.03f + 0.04f * frnd()) / SR * (float)CHUNK; v->lfo_depth = S->pad_lfo;
    v->send = 0.65f; v->esend = 0.0f;
    pan(v, 0.2f + 0.6f * frnd());
}

static void bass_note(float m, float amp, float hold_s, float att, float rel)
{
    Voice *v = voice_new(V_BASS);
    if (!v) return;
    v->f = mtof(m); v->dph[0] = v->f / SR; v->dph[1] = 2.0f * v->f / SR;
    v->amp = amp;
    env(v, att, 0.0f, 1.0f, rel);
    v->hold = hold_s < 0.0f ? -1 : (int)(hold_s * SR);
    v->send = 0.12f;
    pan(v, 0.5f);
}

static void bell_note(int kind, float m, float vel, float p, float tau_mul)
{
    Voice *v = voice_new(V_BELL);
    float f;
    if (!v) return;
    f = mtof(m);
    v->f = f; v->dph[0] = f / SR;
    if (kind == BELL_KALIMBA) {
        v->ratio = 4.0f; v->idx = 1.4f; v->idxd = expf(-1.0f / (0.06f * SR));
        env(v, 0.002f, 0.9f * tau_mul, 0.0f, 0.0f);
    } else if (kind == BELL_EPIANO) {
        v->ratio = 1.0f; v->idx = 1.6f; v->idxd = expf(-1.0f / (0.55f * SR));
        v->ratio2 = 14.0f; v->idx2 = 0.6f; v->idx2d = expf(-1.0f / (0.04f * SR));
        env(v, 0.003f, 1.2f * tau_mul, 0.0f, 0.12f);
    } else {
        v->ratio = 3.5f; v->idx = 1.1f; v->idxd = expf(-1.0f / (0.35f * SR));
        env(v, 0.003f, 2.2f * tau_mul, 0.0f, 0.0f);
    }
    {   /* the sidebands stay under the top of the rate */
        float ny = 0.45f * SR, room = (ny - f) / (f * v->ratio) - 1.0f;
        if (v->idx > room) v->idx = room < 0.15f ? 0.15f : room;
        if (f * v->ratio2 > ny) v->idx2 = 0.0f;
    }
    v->dph[1] = f * v->ratio / SR;
    v->dph[2] = f * v->ratio2 / SR;
    v->amp = vel;
    v->hold = -1;
    v->send = 0.55f; v->esend = 0.5f;
    pan(v, p);
}

static void pluck_note(float m, float vel, float p)
{
    int slot, i, n;
    Voice *v;
    float f = mtof(m), a = 0.0f, b = 0.0f;
    for (slot = 0; slot < NKS && g_ks_used[slot]; slot++) { }
    if (slot >= NKS) return;
    v = voice_new(V_PLUCK);
    if (!v) return;
    {   /* the loop: n samples, half a sample in the averaging, the rest in the all-pass */
        float len = SR / f - 0.5f, d;
        n = (int)(len - 0.1f);
        if (n < 4) n = 4;
        if (n > KS_MAX) n = KS_MAX;
        d = len - (float)n;
        if (d < 0.1f) d = 0.1f;
        if (d > 1.1f) d = 1.1f;
        v->ks_c = (1.0f - d) / (1.0f + d);
    }
    g_ks_used[slot] = 1;
    v->ks_slot = slot; v->ks_len = n; v->ks_pos = 0;
    for (i = 0; i < n; i++) {             /* a soft pluck: the noise smoothed twice */
        float x = noise1();
        a += 0.35f * (x - a); b += 0.35f * (a - b);
        g_ks[slot][i] = b * 2.2f;
    }
    v->ks_damp = 0.4985f; v->ks_last = 0.0f;
    v->amp = vel;
    env(v, 0.004f, 2.5f, 0.0f, 0.0f);
    v->hold = -1; v->send = 0.45f; v->esend = 0.25f;
    pan(v, p);
}

static void blip_note(float m, float vel, float p)
{
    Voice *v = voice_new(V_BLIP);
    if (!v) return;
    v->f = mtof(m); v->dph[0] = v->f / SR;
    v->amp = vel; v->cut = 2.0f * sinf(3.14159f * 2600.0f / SR); v->q = 0.6f;
    env(v, 0.003f, 0.12f, 0.0f, 0.0f);
    v->hold = -1; v->send = 0.35f; v->esend = 0.7f;
    pan(v, p);
}

static void bubble_note(float vel)
{
    Voice *v = voice_new(V_BUBBLE);
    float f0 = 500.0f + 650.0f * frnd(), dur = 0.03f + 0.04f * frnd();
    if (!v) return;
    v->f = f0; v->dph[0] = f0 / SR;
    v->glide = powf(2.2f, 1.0f / (dur * SR));
    v->amp = vel;
    env(v, 0.002f, dur * 1.2f, 0.0f, 0.0f);
    v->hold = -1; v->send = 0.5f; v->esend = 0.3f;
    pan(v, frnd());
}

static void spark_note(float m, float vel)
{
    Voice *v = voice_new(V_SPARK);
    if (!v) return;
    v->f = mtof(m); v->dph[0] = v->f / SR;
    v->amp = vel;
    env(v, 0.001f, 0.06f + 0.18f * frnd(), 0.0f, 0.0f);
    v->hold = -1; v->send = 0.9f; v->esend = 0.4f;
    pan(v, frnd());
}

static void drum(int type, float vel)
{
    Voice *v = voice_new(type);
    if (!v) return;
    v->amp = vel * S->drum_level;
    v->hold = -1;
    if (type == V_KICK) { v->f = 115.0f; v->dph[0] = v->f / SR; v->glide = expf(-1.0f / (0.045f * SR)); env(v, 0.001f, 0.30f, 0.0f, 0.0f); v->send = 0.05f; pan(v, 0.5f); }
    else if (type == V_SNARE) { v->f = 190.0f; v->dph[0] = v->f / SR; env(v, 0.001f, 0.11f, 0.0f, 0.0f); v->send = 0.25f; pan(v, 0.47f);
                                v->cut = 2.0f * sinf(3.14159f * 2200.0f / SR); v->q = 0.8f; }
    else { env(v, 0.0005f, 0.028f + 0.02f * frnd(), 0.0f, 0.0f); v->send = 0.12f; pan(v, 0.62f); }
}

/* ---- the score ---- */

static float chord_tone(int c, int k) { return (float)S->chords[c][1 + (k & 3)]; }

static void chord_change(void)
{
    int i, prev = g_chord;
    for (i = 0; i < NV; i++) {                          /* the last chord fades out; the one before it goes */
        Voice *v = &g_v[i];
        if (!v->active || !(v->type == V_PAD || (v->type == V_BASS && v->hold < 0))) continue;
        if (v->rel) { if (v->relm > g_fast_rel) v->relm = g_fast_rel; }
        else v->rel = 1;
    }
    if (g_t > 0.0) {
        if (frnd() < 0.18f && S->nchords > 2) {         /* now and then somewhere else in the progression */
            int n = (int)(rnd() % (uint32_t)(S->nchords - 1));
            g_chord = (prev + 1 + n) % S->nchords;
        } else {
            g_chord = (prev + 1) % S->nchords;
        }
    }
    for (i = 1; i <= 4; i++)
        pad_note((float)S->chords[g_chord][i] + (float)S->pad_oct, S->pad * (i == 1 ? 0.9f : 1.0f));
    if (frnd() < 0.35f) pad_note((float)S->chords[g_chord][1 + (rnd() & 3)] + 12.0f + (float)S->pad_oct, S->pad * 0.45f);
    if (S->bass > 0.0f && S->bpm <= 0.0f)               /* free time: a long low root */
        bass_note((float)S->chords[g_chord][0], S->bass, -1.0f, 2.5f, S->pad_rel);
}

/* a note of the scale between lo and hi semitones above the key; chord tones more often */
static float melody_note(int lo, int hi)
{
    int tries;
    for (tries = 0; tries < 12; tries++) {
        int m = S->key + lo + (int)(rnd() % (uint32_t)(hi - lo + 1)), d = ((m - S->key) % 12 + 12) % 12, k, ok = 0, chord = 0;
        for (k = 0; k < S->nscale; k++) if (S->scale[k] == d) ok = 1;
        for (k = 1; k <= 4; k++) if ((S->chords[g_chord][k] - m) % 12 == 0) chord = 1;
        if (ok && (chord || frnd() < 0.45f)) return (float)m;
    }
    return (float)(S->key + lo);
}

/* one sixteenth of the beat (bpm stations) */
static void beat_step(int step)
{
    int s16 = step & 15, beat8 = (s16 & 1) == 0;
    float r = frnd();
    if (S->drums == 1) {
        if (s16 == 0 || s16 == 10 || (s16 == 7 && r < 0.25f)) drum(V_KICK, s16 == 0 ? 1.0f : 0.8f);
        if (s16 == 4 || s16 == 12) drum(V_SNARE, 0.75f + 0.2f * frnd());
        if (s16 == 15 && r < 0.18f) drum(V_SNARE, 0.25f);
        if (beat8) drum(V_HAT, (s16 % 4 == 0 ? 0.55f : 0.38f) + 0.12f * frnd());
        else if (r < 0.12f) drum(V_HAT, 0.18f);
    } else if (S->drums == 2) {
        if (beat8 && r < 0.85f) drum(V_HAT, (s16 % 4 == 2 ? 0.45f : 0.25f) + 0.1f * frnd());
    }
    if (S->comp > 0.0f && (s16 == 0 || (s16 == 6 && r < 0.6f) || (s16 == 10 && frnd() < 0.3f))) {
        int k;                                          /* electric piano chords, strummed a little */
        float vel = S->comp * (s16 == 0 ? 1.0f : 0.7f) * (0.8f + 0.3f * frnd());
        for (k = 1; k <= 4; k++) bell_note(BELL_EPIANO, (float)S->chords[g_chord][k], vel * (k == 1 ? 0.8f : 1.0f), 0.3f + 0.1f * (float)k, 1.0f);
    }
    if (S->bass > 0.0f) {                               /* a bass line on the roots and fifths */
        float root = (float)S->chords[g_chord][0], st = (float)g_step_len;
        if (root < 36.0f) root += 12.0f;
        if (s16 == 0) bass_note(root, S->bass, st * 5.5f, 0.008f, 0.08f);
        else if (s16 == 7 && r < 0.6f) bass_note(root, S->bass * 0.7f, st * 1.5f, 0.008f, 0.06f);
        else if (s16 == 10) bass_note(root + (frnd() < 0.5f ? 7.0f : 12.0f), S->bass * 0.8f, st * 3.5f, 0.008f, 0.08f);
        else if (s16 == 14 && r < 0.35f) bass_note(root + 12.0f, S->bass * 0.6f, st * 1.5f, 0.008f, 0.05f);
    }
    if (S->arp > 0.0f && (step % (4 / S->arp_div)) == 0 && frnd() < S->arp_prob) {
        int k = (step / (4 / S->arp_div)) % 8;          /* up through the chord over two octaves, then down */
        int idx = k < 4 ? k : 7 - k;
        float m = chord_tone(g_chord, idx) + (float)S->arp_oct + (k >= 4 ? 12.0f : 0.0f);
        float vel = S->arp * (0.7f + 0.3f * frnd()) * (s16 % 4 == 0 ? 1.0f : 0.8f), p = 0.25f + 0.5f * frnd();
        if (S->arp_kind == ARP_PLUCK) pluck_note(m, vel, p);
        else if (S->arp_kind == ARP_GLASS) bell_note(BELL_GLASS, m, vel, p, 0.35f);
        else blip_note(m, vel, p);
    }
}

/* the control-rate part: chords, beat, random events */
static void schedule(float dt)
{
    if (g_t >= g_next_chord) {
        chord_change();
        g_next_chord += S->bpm > 0.0f ? (double)S->chord_len * 60.0 / (double)S->bpm : (double)S->chord_len;
    }
    if (S->bpm > 0.0f) {
        for (;;) {
            /* swing (the beat): the off-beat eighths a third of a sixteenth late */
            double late = (S->drums == 1 && (g_step & 3) == 2) ? g_step_len * 0.33 : 0.0;
            if (g_t < g_next_step + late) break;
            beat_step(g_step);
            g_step++;
            g_next_step += g_step_len;
        }
    }
    if (S->bell > 0.0f && frnd() < S->bell_rate * dt) {     /* bells now and then, sometimes a little phrase */
        float m = melody_note(S->bell_lo, S->bell_hi), p = 0.15f + 0.7f * frnd();
        bell_note(S->bell_kind, m, S->bell * (0.55f + 0.45f * frnd()), p, 1.0f);
        if (frnd() < 0.18f) bell_note(S->bell_kind, melody_note(S->bell_lo, S->bell_hi), S->bell * 0.5f, 1.0f - p, 1.0f);
    }
    if (S->spark > 0.0f && frnd() < S->spark_rate * dt)
        spark_note(melody_note(36, 52), S->spark * (0.4f + 0.6f * frnd()));
    if (S->bubble > 0.0f && frnd() < S->bubble_rate * dt) {
        bubble_note(S->bubble * (0.5f + 0.5f * frnd()));
        if (frnd() < 0.3f) bubble_note(S->bubble * 0.4f);
    }
}

void ambient_start(int station, uint32_t seed, float seconds)
{
    int i;
    if (!g_tbl) {                                        /* the noise tables, the same every time */
        g_rng = 0x9E3779B9u;
        for (i = 0; i < NZ1; i++) g_nz1[i] = noise1();
        for (i = 0; i < NZ2; i++) g_nz2[i] = noise1();
        g_tbl = 1;
    }
    if (station < 0 || station >= NST) station = 0;
    S = &k_st[station];
    memset(g_v, 0, sizeof(g_v));
    memset(g_ks_used, 0, sizeof(g_ks_used));
    memset(g_cb, 0, sizeof(g_cb)); memset(g_cfs, 0, sizeof(g_cfs)); memset(g_ci, 0, sizeof(g_ci));
    memset(g_ab, 0, sizeof(g_ab)); memset(g_ai, 0, sizeof(g_ai));
    memset(g_eb, 0, sizeof(g_eb)); g_efb_lp[0] = g_efb_lp[1] = 0.0f; g_epos = 0;
    g_rng = seed ? seed : 0x1234567u;
    for (i = 0; i < 8; i++) rnd();
    g_nzi = (int)(rnd() & (NZ1 - 1)); g_nzj = (int)(rnd() % NZ2);
    g_frames = 0; g_notes = 0;
    if (seconds < 20.0f) seconds = 20.0f;
    g_len = (uint32_t)(seconds * SR);
    g_fade_in = (uint32_t)(3.0f * SR);
    g_fade_out = (uint32_t)(8.0f * SR);
    g_t = 0.0;
    g_chord = (int)(rnd() % (uint32_t)S->nchords);
    g_next_chord = 0.0;
    g_step = 0;
    g_step_len = S->bpm > 0.0f ? 60.0 / (double)S->bpm / 4.0 : 1.0;
    g_next_step = 0.0;
    g_noise_lp = g_noise_lp2 = 0.0f; g_noise_lfo = frnd();
    for (i = 0; i < 16; i++) g_clen[i / 8][i % 8] = (int)((float)(k_comb[i % 8] + (i >= 8 ? 23 : 0)) * SR / 48000.0f);
    for (i = 0; i < 8; i++) g_alen[i / 4][i % 4] = (int)((float)(k_ap[i % 4] + (i >= 4 ? 23 : 0)) * SR / 48000.0f);
    g_fast_rel = expf(-1.0f / (0.5f * SR));
    {
        float et = S->bpm > 0.0f ? S->echo_time * 60.0f / S->bpm : S->echo_time;
        g_elen = (int)(et * SR);
        if (g_elen < 64) g_elen = 64;
        if (g_elen > ECHO_MAX) g_elen = ECHO_MAX;
    }
}

uint32_t ambient_frames(void) { return g_frames; }
uint32_t ambient_notes(void) { return g_notes; }

/* ---- making the sound, a chunk at a time ---------------------------------- */

static float g_vs[NV][CHUNK];              /* each voice's chunk, before it is mixed */
static float g_vg[NV][4];                  /* and its gains: left, right, reverb, echo */

#define ENV_STEP() do {                                                              \
        if (rel) env *= relm;                                                        \
        else if (att > 0.0f) { env += att; if (env >= 1.0f) { env = 1.0f; att = 0.0f; } } \
        else env = sus + (env - sus) * dec;                                          \
        if (hold > 0 && --hold == 0) rel = 1;                                        \
    } while (0)
#define NZ_NEXT(o) do { (o) = (g_nz1[zi] + g_nz2[zj]) * 0.7071f; zi = (zi + 1) & (NZ1 - 1); if (++zj >= NZ2) zj = 0; } while (0)

/* one voice's chunk (mono, its envelope in it) into out; 0 once it has ended */
static int voice_block(Voice *v, int n, float *out)
{
    float env = v->env, att = v->att, dec = v->dec, sus = v->sus, relm = v->relm;
    float p0 = v->ph[0], p1 = v->ph[1], p2 = v->ph[2], d0 = v->dph[0], d1 = v->dph[1], d2 = v->dph[2];
    float lp = v->lp, bp = v->bp, cut = v->cut, q = v->q;
    int rel = v->rel, hold = v->hold, i;
    switch (v->type) {
    case V_PAD: {
        float sa = v->saw * 0.5f, sn = 1.0f - v->saw * 0.6f;
        for (i = 0; i < n; i++) {
            float a = 2.0f * p0 - 1.0f - blep(p0, d0), b = 2.0f * p1 - 1.0f - blep(p1, d1), in, hp;
            ENV_STEP();
            in = (a + b) * sa + tsin(p2) * sn;
            p0 = wrap(p0 + d0); p1 = wrap(p1 + d1); p2 = wrap(p2 + d2);
            lp += cut * bp; hp = in - lp - q * bp; bp += cut * hp;
            out[i] = lp * env;
        }
        break;
    }
    case V_BASS:
        for (i = 0; i < n; i++) {
            ENV_STEP();
            out[i] = (tsin(p0) + 0.22f * tsin(p1)) * env;
            p0 = wrap(p0 + d0); p1 = wrap(p1 + d1);
        }
        break;
    case V_BELL: {
        float idx = v->idx, idxd = v->idxd, idx2 = v->idx2, idx2d = v->idx2d;
        for (i = 0; i < n; i++) {
            float mod = tsin(p1) * idx, p;
            ENV_STEP();
            if (idx2 > 0.0f) mod += tsin(p2) * idx2;
            p = p0 + mod * 0.159f;                         /* |mod| <= 2.2: within half a turn */
            if (p < 0.0f) p += 1.0f;
            else if (p >= 1.0f) p -= 1.0f;
            out[i] = tsin(p) * env;
            p0 = wrap(p0 + d0); p1 = wrap(p1 + d1); p2 = wrap(p2 + d2);
            idx *= idxd; idx2 *= idx2d;
        }
        v->idx = idx; v->idx2 = idx2;
        break;
    }
    case V_PLUCK: {
        /* read a stretch of the string before writing it (a stretch shorter
         * than the string: what's read is never what was just written) */
        float *b = g_ks[v->ks_slot], damp = v->ks_damp, last = v->ks_last, c = v->ks_c, ax = v->ks_apx, ay = v->ks_apy;
        float t[CHUNK + 1];
        int pos = v->ks_pos, len = v->ks_len, left = n, j;
        i = 0;
        while (left > 0) {
            int m = left < len - 1 ? left : len - 1;
            for (j = 0; j <= m; j++) { int k = pos + j; if (k >= len) k -= len; t[j] = b[k]; }
            for (j = 0; j < m; j++) {
                float x = t[j], y = (x + t[j + 1]) * damp;
                int k = pos + j;
                if (k >= len) k -= len;
                ENV_STEP();
                ay = c * y + ax - c * ay;                  /* the all-pass */
                ax = y;
                b[k] = ay;
                last += 0.5f * (x - last);                 /* felt: softer still */
                out[i++] = last * env;
            }
            pos += m;
            if (pos >= len) pos -= len;
            left -= m;
        }
        v->ks_pos = pos; v->ks_last = last; v->ks_apx = ax; v->ks_apy = ay;
        break;
    }
    case V_BLIP:                                           /* a band-limited square, filtered */
        for (i = 0; i < n; i++) {
            float h = p0 + 0.5f, in, hp;
            ENV_STEP();
            if (h >= 1.0f) h -= 1.0f;
            in = 0.6f * ((p0 < 0.5f ? 1.0f : -1.0f) + blep(p0, d0) - blep(h, d0));
            p0 = wrap(p0 + d0);
            lp += cut * bp; hp = in - lp - q * bp; bp += cut * hp;
            out[i] = lp * env;
        }
        break;
    case V_BUBBLE: {
        float glide = v->glide, top = 3840.0f / SR;
        for (i = 0; i < n; i++) {
            ENV_STEP();
            out[i] = tsin(p0) * env;
            p0 = wrap(p0 + d0);
            if (d0 < top) d0 *= glide;
        }
        v->dph[0] = d0;
        break;
    }
    case V_SPARK:
        for (i = 0; i < n; i++) {
            ENV_STEP();
            out[i] = tsin(p0) * env;
            p0 = wrap(p0 + d0);
        }
        break;
    case V_KICK: {
        float glide = v->glide, lo = 45.0f / SR;
        for (i = 0; i < n; i++) {
            ENV_STEP();
            out[i] = tsin(p0) * env;
            p0 = wrap(p0 + d0);
            d0 = lo + (d0 - lo) * glide;
        }
        v->dph[0] = d0;
        break;
    }
    case V_SNARE: {
        int zi = g_nzi, zj = g_nzj;
        for (i = 0; i < n; i++) {
            float w, hp;
            NZ_NEXT(w);
            ENV_STEP();
            lp += cut * bp; hp = w - lp - q * bp; bp += cut * hp;
            out[i] = (bp * 0.8f + 0.35f * tsin(p0)) * env;
            p0 = wrap(p0 + d0);
        }
        g_nzi = zi; g_nzj = zj;
        break;
    }
    case V_HAT: {
        int zi = g_nzi, zj = g_nzj;
        float h = v->hp;
        for (i = 0; i < n; i++) {
            float w;
            NZ_NEXT(w);
            ENV_STEP();
            out[i] = (w - h) * 0.5f * env;                 /* a one-pole high-pass: just the hiss */
            h += 0.25f * (w - h);
        }
        v->hp = h;
        g_nzi = zi; g_nzj = zj;
        break;
    }
    default:
        for (i = 0; i < n; i++) out[i] = 0.0f;
        break;
    }
    v->env = env; v->att = att; v->rel = rel; v->hold = hold;
    v->ph[0] = p0; v->ph[1] = p1; v->ph[2] = p2;
    v->lp = lp; v->bp = bp;
    if ((att == 0.0f || rel) && env < KILL) {
        v->active = 0;
        if (v->ks_slot >= 0) g_ks_used[v->ks_slot] = 0;
        return 0;
    }
    return 1;
}

static float softclip(float x)
{
    if (x > 2.5f) x = 2.5f;
    if (x < -2.5f) x = -2.5f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

static float fade_at(uint32_t at)
{
    float f = 1.0f;
    if (at < g_fade_in) f = (float)at / (float)g_fade_in;
    if (g_len - at < g_fade_out) f *= (float)(g_len - at) / (float)g_fade_out;
    return f;
}

/* the reverb on one side, a chunk at a time: in -> w (both CHUNK long).
 * Each delay line is read for the whole chunk before it is written (all
 * are longer than a chunk), and the sums alternate between two arrays: no
 * value is read back right after it was stored. */
static void reverb_side(int c, const float *in, float *w, int n, float room, float damp)
{
    float t[CHUNK], a[CHUNK], b2[CHUNK], *src = a, *dst = b2;
    int k, i;
    for (i = 0; i < n; i++) a[i] = 0.0f;
    for (k = 0; k < 8; k++) {                       /* eight combs, added up */
        float *b = g_cb[c][k], fs = g_cfs[c][k];
        int len = g_clen[c][k], j = g_ci[c][k], j0 = j;
        for (i = 0; i < n; i++) { t[i] = b[j]; j = j + 1 < len ? j + 1 : 0; }
        j = j0;
        for (i = 0; i < n; i++) {
            float o = t[i];
            fs = o * (1.0f - damp) + fs * damp;
            b[j] = in[i] + fs * room;
            j = j + 1 < len ? j + 1 : 0;
            dst[i] = src[i] + o;
        }
        g_cfs[c][k] = fs; g_ci[c][k] = j;
        { float *x = src; src = dst; dst = x; }
    }
    for (k = 0; k < 4; k++) {                       /* four all-passes, in a row */
        float *b = g_ab[c][k];
        int len = g_alen[c][k], j = g_ai[c][k], j0 = j;
        for (i = 0; i < n; i++) { t[i] = b[j]; j = j + 1 < len ? j + 1 : 0; }
        j = j0;
        for (i = 0; i < n; i++) {
            float x = src[i], bo = t[i];
            b[j] = x + bo * 0.5f;
            dst[i] = bo - x;
            j = j + 1 < len ? j + 1 : 0;
        }
        g_ai[c][k] = j;
        { float *x = src; src = dst; dst = x; }
    }
    for (i = 0; i < n; i++) w[i] = src[i];
}

int ambient_render(float *out, int frames)
{
    static float dl[CHUNK], dr[CHUNK], rin[CHUNK], el[CHUNK], er[CHUNK], wl[CHUNK], wr[CHUNK];
    int done = 0;
    if (!S) return 0;
    while (done < frames && g_frames < g_len) {
        int n = frames - done, i, k, na = 0;
        float fade, fstep, ncut = S->noise_cut / SR * 6.2831853f, nsw, ec = S->echo;
        float wet = S->rev_wet * 3.0f, gain = S->gain;
        if (n > CHUNK) n = CHUNK;
        if (g_frames + (uint32_t)n > g_len) n = (int)(g_len - g_frames);
        schedule((float)n / SR);
        fade = fade_at(g_frames);                       /* a straight line across the chunk */
        fstep = (fade_at(g_frames + (uint32_t)n) - fade) / (float)n;
        for (k = 0; k < NV; k++) {                      /* the pads' filters breathe */
            Voice *v = &g_v[k];
            if (!v->active || v->type != V_PAD) continue;
            v->lfo_ph = wrap(v->lfo_ph + v->lfo_rate);
            {
                float fc = v->cut_base * (1.0f + v->lfo_depth * tsin(v->lfo_ph));
                if (fc > SR / 6.0f) fc = SR / 6.0f;
                v->cut = 2.0f * tsin(fc / SR * 0.5f);   /* 2 sin(pi fc / sr) */
            }
        }
        g_noise_lfo = wrap(g_noise_lfo + 0.07f / SR * (float)n);
        nsw = (0.6f + 0.4f * tsin(g_noise_lfo)) * S->noise * 3.0f;
        for (k = 0; k < NV; k++) {                      /* the voices, each its whole chunk */
            Voice *v = &g_v[k];
            if (!v->active) continue;
            if (voice_block(v, n, g_vs[na])) {
                g_vg[na][0] = v->amp * v->pl; g_vg[na][1] = v->amp * v->pr;
                g_vg[na][2] = v->amp * v->send; g_vg[na][3] = v->amp * v->esend;
                na++;
            }
        }
        {   /* mixed, with the bed of noise and the ping-pong echo */
            float nl = g_noise_lp, nl2 = g_noise_lp2, f0 = g_efb_lp[0], f1 = g_efb_lp[1];
            float *e0 = g_eb[0], *e1 = g_eb[1];
            int zi = g_nzi, zj = g_nzj, p = g_epos, len = g_elen, j;
            for (i = 0, j = p; i < n; i++) { el[i] = e0[j]; er[i] = e1[j]; j = j + 1 < len ? j + 1 : 0; }   /* read ahead */
            for (i = 0; i < n; i++) {
                float l = 0.0f, r = 0.0f, rv = 1e-18f, ev = 0.0f;
                for (k = 0; k < na; k++) {
                    float x = g_vs[k][i];
                    l += x * g_vg[k][0]; r += x * g_vg[k][1]; rv += x * g_vg[k][2]; ev += x * g_vg[k][3];
                }
                if (nsw > 0.0f) {                       /* wind, water, an engine */
                    float w, nb;
                    NZ_NEXT(w);
                    nl += ncut * (w - nl); nl2 += ncut * (nl - nl2);
                    nb = nl2 * nsw;
                    l += nb; r += nb * 0.92f; rv += nb * 0.4f;
                }
                f0 += 0.35f * (er[i] - f0);
                f1 += 0.35f * (el[i] - f1);
                e0[p] = ev * ec + f0 * 0.42f;
                e1[p] = f1 * 0.42f;
                p = p + 1 < len ? p + 1 : 0;
                dl[i] = l; dr[i] = r;
                rin[i] = (rv + (el[i] + er[i]) * 0.3f) * 0.015f;
            }
            g_noise_lp = nl; g_noise_lp2 = nl2; g_efb_lp[0] = f0; g_efb_lp[1] = f1;
            g_nzi = zi; g_nzj = zj; g_epos = p;
        }
        reverb_side(0, rin, wl, n, S->room, S->damp);
        reverb_side(1, rin, wr, n, S->room, S->damp);
        for (i = 0; i < n; i++) {
            out[(done + i) * 2]     = softclip((dl[i] + el[i] + wl[i] * wet) * gain * fade);
            out[(done + i) * 2 + 1] = softclip((dr[i] + er[i] + wr[i] * wet) * gain * fade);
            fade += fstep;
        }
        done += n;
        g_frames += (uint32_t)n;
        g_t = (double)g_frames / (double)SR;
    }
    return done;
}

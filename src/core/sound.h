/* sound.h - UI sound effects: sound styles (1.6.0), optional user WAV
 * overrides, and a small mixer the platform audio thread pulls from.
 *
 * Styles (Flow Settings > Sound Style):
 *   XMB       the console's own XMB sounds, read from its system files at
 *             start-up (sound_load_xmb); until then (or if they can't be
 *             read) the built-in set of the same kind (sounds_data.c)
 *   Alien, Imperial, Code, Aero   synthesized (sfx_styles_data.c,
 *             tools/gen_sfx_styles.py)
 * A file in the sounds folder (move.wav ...) replaces that sound in every
 * style.
 *
 * Threading: sound_play() is called from the main thread and only pushes a
 * request into a single-producer/single-consumer ring; sound_mix() runs on
 * the audio thread and is the only code touching the voices. A voice keeps
 * the sound it started with: changing the style never cuts one short. */
#ifndef SF_SOUND_H
#define SF_SOUND_H

#include <stddef.h>
#include <stdint.h>

#define SND_RATE        48000      /* PS3 audio port rate */
#define SND_MAX_SECONDS 3          /* user WAVs are cut to this length */
#define SND_VOICES      8

typedef enum {
    SND_MOVE = 0,   /* next/previous game, menu row */
    SND_TAB,        /* tab switch, letter jump */
    SND_OPEN,       /* a Settings panel opens */
    SND_CLOSE,      /* a panel closes / exit starts */
    SND_CHANGE,     /* a setting value changes */
    SND_CONFIRM,    /* launch, menu actions */
    SND_COUNT
} SoundId;

/* 1.6.0: the styles (settings.sfx_style) */
enum { SFX_STYLE_XMB = 0, SFX_STYLE_ALIEN, SFX_STYLE_IMPERIAL, SFX_STYLE_CODE, SFX_STYLE_AERO,
       SFX_STYLE_MATRIX, SFX_STYLE_Y2K, SFX_STYLE_MILLENNIUM,   /* 1.6.7 */
       SFX_STYLE_COUNT };
const char *sound_style_name(int style);

/* File names users can drop in the sounds folder (e.g. "move.wav"). */
const char *sound_file_name(SoundId id);

/* Load the built-in sounds. Call once before anything else. Returns 0. */
int  sound_init(void);
/* Replace one sound with a WAV file's contents (PCM 8/16-bit, mono/stereo,
 * any rate; converted to 48 kHz mono). 0 = loaded, -1 = can't open,
 * -2 = not a supported WAV, -3 = out of memory. */
int  sound_load_wav_file(SoundId id, const char *path);
int  sound_load_wav_mem(SoundId id, const unsigned char *data, size_t len);
/* 1 if the sound currently comes from a user file. */
int  sound_is_custom(SoundId id);
/* 1.6.0: the XMB's sounds from the console's system_plugin.rco (its VAG
 * sounds, PS-ADPCM): call before the audio starts. Returns how many of the
 * six were found (6 = all; fewer: the rest stay the built-in ones). */
int  sound_load_xmb(const unsigned char *rco, size_t len);
int  sound_xmb_loaded(void);
/* decode one VAG (its "VAGp" header first) into out (up to cap samples);
 * returns the samples written, 0 if it isn't one */
int  sound_vag_decode(const unsigned char *vag, size_t len, short *out, int cap);

void sound_set_enabled(int on);       /* the "Sound effects" setting */
void sound_set_volume(float v);       /* master, 0..1 */
void sound_set_style(int style);      /* main thread */
int  sound_style(void);
void sound_play(SoundId id);          /* main thread */
/* 1.6.2: the start-up sound (tools/gen_intro_sound.py: intro_sound_data.c),
 * with the intro; at the Sound Effects volume, whatever the style */
void sound_play_intro(void);
int  sound_intro_length(void);        /* samples */
/* Audio thread: mix `frames` stereo frames (interleaved L,R floats, -1..1). */
void sound_mix(float *out, int frames);

/* Test hooks */
uint32_t sound_play_count(SoundId id); /* how many times sound_play was called */
int      sound_length(SoundId id);     /* samples, in the style playing */
int      sound_length_in(int style, SoundId id);

#endif

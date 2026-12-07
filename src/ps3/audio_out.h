/* audio_out.h - 1.6.1: the system's audio output settings (audio_out_stub.S:
 * cellSysutil's cellAudioOut functions, which PSL1GHT doesn't wrap). Layouts
 * as in Sony's cell/sysutil/sysutil_audio.h. */
#ifndef CFP_AUDIO_OUT_H
#define CFP_AUDIO_OUT_H

#include <ppu-types.h>

#define CFP_AUDIO_OUT_PRIMARY      0
#define CFP_AUDIO_OUT_CODING_LPCM  0
#define CFP_AUDIO_OUT_CODING_AC3   1
#define CFP_AUDIO_OUT_CODING_DTS   2

typedef struct { u8 type, channel, fs, reserved; u32 layout; } cfpAudioOutSoundMode;
typedef struct { u8 state, encoder, reserved[6]; u32 downMixer; cfpAudioOutSoundMode soundMode; } cfpAudioOutState;
typedef struct { u8 channel, encoder, reserved[10]; u32 downMixer; } cfpAudioOutConfiguration;

s32 cfpAudioOutGetState(u32 audioOut, u32 deviceIndex, cfpAudioOutState *state);
s32 cfpAudioOutGetConfiguration(u32 audioOut, cfpAudioOutConfiguration *config, void *option);
s32 cfpAudioOutConfigure(u32 audioOut, cfpAudioOutConfiguration *config, void *option, u32 waitForEvent);

#endif

/* ambient.h - 1.6.0: the built-in background music.
 *
 * A small synthesizer that plays endless, slowly changing ambient pieces
 * ("stations"): soft pads following a chord progression, bells, plucked
 * arpeggios, a bass, a few with a soft beat, a wash of noise, sparkles, all
 * through a stereo reverb and echo. Nothing is recorded: every note is made
 * as it plays, chosen afresh each time (from a seed), so it never repeats
 * and takes no room in the package.
 *
 * One station plays at a time, on the music decoder thread (music.c plays
 * it like a file: playlist entries "gen:<station>"). */
#ifndef SF_AMBIENT_H
#define SF_AMBIENT_H

#include <stdint.h>

/* 32 kHz: everything this music has is under 16 kHz, and it costs the
 * PS3 two thirds of 48 kHz (music.c brings it up to 48 kHz) */
#define AMB_RATE 32000

int         ambient_station_count(void);
const char *ambient_station_name(int i);
/* start station i (its own random choices from seed); it plays for
 * seconds, then fades out and ends */
void ambient_start(int station, uint32_t seed, float seconds);
/* render up to frames stereo frames (interleaved L,R, -1..1) into out;
 * returns how many (0 = the piece has ended) */
int  ambient_render(float *out, int frames);
/* tests: frames played so far, notes started so far */
uint32_t ambient_frames(void);
uint32_t ambient_notes(void);

#endif

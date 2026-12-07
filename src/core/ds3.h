/* ds3.h - 1.5.1: the DualShock 3 drawn on Flow Settings > Controls
 * (tools/gen_ds3.py: Anna Debenham's drawing from Game Console Browsers,
 * CC BY-SA 3.0, the SONY lettering painted out). */
#ifndef SF_DS3_H
#define SF_DS3_H

#include "ctl.h"

typedef struct {
    int w, h;
    const unsigned char *rle;     /* planar R,G,B,A (sf_rle_decode) */
    unsigned rle_len;
    float spot[CTL_COUNT][3];     /* each button (CTL_* order): x, y as fractions of the picture, highlight radius / h */
} Ds3Art;

extern const Ds3Art g_ds3;

/* the picture as interleaved RGBA (w*h*4 bytes) into out; scratch the same size. 0 = done */
int ds3_decode_rgba(unsigned char *out, unsigned char *scratch, unsigned size);

#endif

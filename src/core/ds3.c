/* ds3.c - 1.5.1: decode the Controls page's DualShock 3 (see ds3.h). */
#include "ds3.h"
#include "font.h"   /* sf_rle_decode */

int ds3_decode_rgba(unsigned char *out, unsigned char *scratch, unsigned size)
{
    unsigned n = (unsigned)g_ds3.w * (unsigned)g_ds3.h, i;
    if (size < n * 4u) return -1;
    if (sf_rle_decode(g_ds3.rle, g_ds3.rle_len, scratch, n * 4u) != 0) return -1;
    for (i = 0; i < n; i++) {
        out[i * 4 + 0] = scratch[i];
        out[i * 4 + 1] = scratch[n + i];
        out[i * 4 + 2] = scratch[2 * n + i];
        out[i * 4 + 3] = scratch[3 * n + i];
    }
    return 0;
}

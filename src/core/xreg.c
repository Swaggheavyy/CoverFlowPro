/* xreg.c - reading a text value from the PS3's xRegistry.sys (see xreg.h). */
#include "xreg.h"
#include <string.h>

#define XREG_NAMES  0x10u
#define XREG_VALUES 0x10000u
#define XREG_MAX_MATCH 16

static unsigned be16(const uint8_t *p) { return ((unsigned)p[0] << 8) | p[1]; }

int xreg_get_str(const uint8_t *buf, size_t len, const char *suffix, char *out, size_t cap)
{
    unsigned match[XREG_MAX_MATCH];
    int nmatch = 0, i;
    size_t o = XREG_NAMES, sl = suffix ? strlen(suffix) : 0;
    if (out && cap) out[0] = '\0';
    if (!buf || !out || cap == 0 || sl == 0 || len < XREG_VALUES + 9u) return -1;
    /* the names whose end is `suffix` (their offsets) */
    while (o + 5u < XREG_VALUES && o + 5u < len) {
        unsigned nl = be16(buf + o + 2);
        const char *name = (const char *)buf + o + 5;
        if (nl == 0 || nl > 255u || o + 5u + nl >= len || name[0] != '/') break;
        if (nl >= sl && memcmp(name + nl - sl, suffix, sl) == 0 && nmatch < XREG_MAX_MATCH)
            match[nmatch++] = (unsigned)(o - XREG_NAMES);
        o += 5u + nl + 1u;
    }
    if (nmatch == 0) return -1;
    /* the values, in order, until the end mark */
    o = XREG_VALUES;
    while (o + 9u <= len) {
        unsigned ko, vl, ty;
        if (o + 5u <= len && memcmp(buf + o, "\xAA\xBB\xCC\xDD\xEE", 5) == 0) break;
        ko = be16(buf + o + 2);
        vl = be16(buf + o + 6);
        ty = buf[o + 8];
        if (o + 9u + vl > len) break;
        if (ty == 2 && vl > 1)
            for (i = 0; i < nmatch; i++) {
                size_t n = vl, k;
                if (match[i] != ko) continue;
                while (n > 0 && buf[o + 9u + n - 1] == 0) n--;       /* the value's own terminating zero */
                for (k = 0; k < n; k++) if (buf[o + 9u + k] < 0x20) break;   /* text only */
                if (n == 0 || k < n || n >= cap) break;
                memcpy(out, buf + o + 9u, n);
                out[n] = '\0';
                return 0;
            }
        o += 9u + vl + 1u;
    }
    return -1;
}

/* ctl.c - 1.4.0: button mapping (see ctl.h). */
#include "ctl.h"
#include "input.h"
#include <string.h>

static const uint32_t k_bits[CTL_COUNT] = {
    SFB_CROSS, SFB_CIRCLE, SFB_TRIANGLE, SFB_SQUARE,
    SFB_L1, SFB_R1, SFB_L2, SFB_R2, SFB_SELECT, SFB_START
};

uint32_t ctl_bit(int i) { return (i >= 0 && i < CTL_COUNT) ? k_bits[i] : 0u; }

uint32_t ctl_mask(void)
{
    uint32_t m = 0;
    int i;
    for (i = 0; i < CTL_COUNT; i++) m |= k_bits[i];
    return m;
}

const char *ctl_button_name(int i)
{
    static const char *const n[CTL_COUNT] = {
        "Cross", "Circle", "Triangle", "Square", "L1", "R1", "L2", "R2", "Select", "Start"
    };
    return (i >= 0 && i < CTL_COUNT) ? n[i] : "";
}

/* what each logical button does in the cover flow (1.5.1: menus always have ✖ select, ◯ back) */
const char *ctl_function_name(int f)
{
    static const char *const n[CTL_COUNT] = {
        "Launch", "Exit (hold)", "Flow Settings", "Game Settings",
        "Previous Tab", "Next Tab", "Previous Letter", "Next Letter", "Next Song", "Search"
    };
    return (f >= 0 && f < CTL_COUNT) ? n[f] : "";
}

void ctl_defaults(unsigned char map[CTL_COUNT])
{
    int i;
    for (i = 0; i < CTL_COUNT; i++) map[i] = (unsigned char)i;
}

int ctl_parse(const char *s, unsigned char map[CTL_COUNT])
{
    int i, seen = 0;
    if (!s || strlen(s) != CTL_COUNT) { ctl_defaults(map); return -1; }
    for (i = 0; i < CTL_COUNT; i++) {
        int f = s[i] - '0';
        if (f < 0 || f >= CTL_COUNT || (seen & (1 << f))) { ctl_defaults(map); return -1; }
        seen |= 1 << f;
        map[i] = (unsigned char)f;
    }
    return 0;
}

void ctl_format(const unsigned char map[CTL_COUNT], char out[CTL_COUNT + 1])
{
    int i;
    for (i = 0; i < CTL_COUNT; i++) out[i] = (char)('0' + (map[i] < CTL_COUNT ? map[i] : i));
    out[CTL_COUNT] = '\0';
}

int ctl_is_default(const unsigned char map[CTL_COUNT])
{
    int i;
    for (i = 0; i < CTL_COUNT; i++) if (map[i] != i) return 0;
    return 1;
}

int ctl_button_of(const unsigned char map[CTL_COUNT], int f)
{
    int i;
    for (i = 0; i < CTL_COUNT; i++) if (map[i] == f) return i;
    return f;
}

void ctl_assign(unsigned char map[CTL_COUNT], int b, int f)
{
    int other;
    if (b < 0 || b >= CTL_COUNT || f < 0 || f >= CTL_COUNT || map[b] == f) return;
    other = ctl_button_of(map, f);
    map[other] = map[b];
    map[b] = (unsigned char)f;
}

uint32_t ctl_apply(const unsigned char map[CTL_COUNT], uint32_t held)
{
    uint32_t all = 0, out;
    int i;
    for (i = 0; i < CTL_COUNT; i++) all |= k_bits[i];
    out = held & ~all;                       /* D-pad and sticks as they are */
    for (i = 0; i < CTL_COUNT; i++)
        if (held & k_bits[i]) out |= k_bits[map[i] < CTL_COUNT ? map[i] : i];
    return out;
}

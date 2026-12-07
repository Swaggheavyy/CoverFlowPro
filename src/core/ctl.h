/* ctl.h - 1.4.0: button mapping (Flow Settings > Controls).
 *
 * The app reads "logical" buttons (SFB_*): ✖ launches, ◯ held exits, and so
 * on. 1.5.1: the mapping is the cover flow's only: in menus, cards and the
 * keyboard ✖ always selects and ◯ always goes back, so a mapping can never
 * lock anyone out of Settings (app.c). The mapping says which physical DualShock 3 button gives
 * which logical one. It is always a one-to-one swap list (every function on
 * exactly one button), so nothing can become unreachable: choosing a new
 * function for a button gives that button's old function to the button that
 * had the new one. The D-pad and the sticks are never mapped.
 *
 * Stored in settings.ini as buttons=<10 digits>: digit i is the function of
 * physical button i (CTL_* order); "0123456789" is the default. */
#ifndef SF_CTL_H
#define SF_CTL_H

#include <stdint.h>

enum {
    CTL_CROSS = 0, CTL_CIRCLE, CTL_TRIANGLE, CTL_SQUARE,
    CTL_L1, CTL_R1, CTL_L2, CTL_R2, CTL_SELECT, CTL_START,
    CTL_COUNT
};
#define CTL_MAP_DEFAULT "0123456789"

/* the SFB_* bit of button / function i */
uint32_t ctl_bit(int i);
/* the button's name ("Cross", "L1"...) and the function's name ("Launch / Select") */
const char *ctl_button_name(int i);
const char *ctl_function_name(int f);
/* map[] from a settings string; 0 = it was valid, -1 = defaults were used */
int  ctl_parse(const char *s, unsigned char map[CTL_COUNT]);
void ctl_format(const unsigned char map[CTL_COUNT], char out[CTL_COUNT + 1]);
void ctl_defaults(unsigned char map[CTL_COUNT]);
int  ctl_is_default(const unsigned char map[CTL_COUNT]);
/* give button b function f; the button that had f gets b's old one */
void ctl_assign(unsigned char map[CTL_COUNT], int b, int f);
/* 1.5.1: the SFB_* bits of every mappable button */
uint32_t ctl_mask(void);
/* the button that gives function f */
int  ctl_button_of(const unsigned char map[CTL_COUNT], int f);
/* physical buttons held -> logical buttons (D-pad / sticks pass through) */
uint32_t ctl_apply(const unsigned char map[CTL_COUNT], uint32_t held);

#endif

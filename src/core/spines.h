/* spines.h - 1.5.1: the sides of the 3D cases.
 * In Tilted and Carousel a turned case shows its side: the spine (left) or
 * the opening edge (right). spines_make() paints the SPINE_COUNT sides side
 * by side into one texture when the app starts; only their writing is stored
 * (tools/gen_spines.py: an alpha mask, RLE). */
#ifndef SF_SPINES_H
#define SF_SPINES_H

enum {
    SPINE_PS1 = 0,     /* a jewel case's hinge, "PlayStation" */
    SPINE_PS2 = 1,     /* a DVD case's spine, "PlayStation 2" */
    SPINE_PS3 = 2,     /* the black "PS3" band at the top; see-through below */
    SPINE_EDGE = 3,    /* the opening edge: dark plastic */
    SPINE_SHADE = 4,   /* see-through, darker at the sides (over a cover's own colour) */
    SPINE_EDGE_PS3 = 5,   /* 1.5.2: a Blu-ray case's edge: clear blue plastic */
    SPINE_EDGE_PS1 = 6,   /* 1.5.2: a jewel case's edge: clear plastic, the black tray inside */
    SPINE_PS3_CASE = 7,   /* 1.5.4: a Blu-ray case's spine over a game's own printed spine: the clear plastic only */
    SPINE_COUNT = 8
};
/* 1.5.3: the PS3 side: clear plastic at the top and the bottom (MARGIN),
 * then the paper: its black band (BAND), then the game's colour; the PS2
 * side's logo header (HEAD) */
/* 1.5.5: from photos of a real PS3 case: the insert starts 8.5% below the
 * top (the clear cap above it, level with the front's clear strip) and ends
 * 2.9% above the bottom; its black "PS3" band is 12.1% of the height, a thin
 * red line under it */
#define SPINE_PS3_TOP    0.085f
#define SPINE_PS3_BOT    0.029f
#define SPINE_PS3_BAND   0.121f
#define SPINE_PS2_HEAD   0.215f

typedef struct {
    int w, h;                    /* one side's size; the texture is w*count x h */
    int count;
    const unsigned char *rle;    /* the writing: one alpha plane (sf_rle_decode) */
    unsigned rle_len;
} SpineAtlas;

extern const SpineAtlas g_spines;

/* the texture as interleaved RGBA, (w*count) x h; scratch holds the writing
 * ((w*count*h) bytes). size = out_rgba's size. 0 = done */
int spines_make(unsigned char *out_rgba, unsigned char *scratch, unsigned size);
/* the u range of side i in the texture (half a texel in from its edges) */
void spines_u(int i, float *u0, float *u1);
/* 1.5.4: the real cases' width / height (PLAT_PS1..PS3), and their corners
 * rounded on a built-in case picture (w x h RGBA, its alpha) */
float spines_case_aspect(int plat);
void  spines_round_case(unsigned char *rgba, int w, int h, int plat);

#endif

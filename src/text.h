/* text.h - the 2D text of Strawberry.exe (ROADMAP Phase 5, docs/TEXT.md): the common bank's strings, images and font
 * (StrawData\common.<lang>, docs/FORMAT_RCK.md), the font's metrics and glyph quads (0x428a70, 0x446bb0), the 2D quads
 * with the original's clipping (0x421ed0 in 640 x 480 units, 0x422630 in pixels), the text box App+0x8c (0x471f40,
 * 0x471fc0, 0x4724f0) and the voice lines' cloud box (0x49b430).
 * The quads are queued in a list in draw order, as the original queues them for its 2D flush 0x423d00; the caller
 * draws them with the SPRITE pipeline (blend SRCALPHA / INVSRCALPHA: the flag 0x107 every quad here passes).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef TEXT_H
#define TEXT_H
#include <stddef.h>
#include <stdint.h>

/* ---- the common bank (bank 0): sounds, images, strings and the font ---- */
typedef struct {
    const int16_t *pcm;   /* mono 16-bit (FORMAT_RCK.md section 3: u32 nbytes, rate, bits, channels, then the PCM) */
    uint32_t frames, rate;
} TextSound;

typedef struct {
    int w, h;
    const uint32_t *px;   /* w x h D3DCOLOR, the file's row order (bottom row first) */
    int alpha;            /* 0: the engine forces A = 255 (0x4323b0) */
} TextImage;

typedef struct {
    uint8_t *data;        /* the whole file */
    size_t size;
    uint32_t nimg, nstr, nsnd;
    TextImage *img;
    TextSound *snd;       /* type 0: the sounds (0x42cf50 -> 0x42d060) */
    const uint16_t **str; /* 0-terminated glyph codes */
    /* the font (type 3): docs/FORMAT_RCK.md §3 */
    int have_font;
    uint32_t nglyph, npages, page;   /* page = the pages' width and height */
    float H, B, M;                   /* line height, base, margin */
    const uint8_t *glyph;            /* 20 bytes a glyph: f32 w, f32 adv, u16 x, y, w, h, page, junk */
    const uint32_t *pages;           /* npages x page x page D3DCOLOR, top row first */
    int tex_base;                    /* added to a quad's image index: 0 the common bank, TEXT_TEX_LEVEL a level's */
} TextBank;

int text_bank_load(const wchar_t *path, TextBank *b, char *err, size_t errlen);   /* 0 = done */
/* a level's bank (bank 1, StrawData\<level>\<level>.rck): its images and strings, no font needed */
int text_bank_load_level(const wchar_t *path, TextBank *b, char *err, size_t errlen);
/* a bank of one image, the white 32 x 32 texture [0x50c570] (image 0, quads' texture TEXT_TEX_WHITE) */
const TextBank *text_white_bank(void);
uint32_t *text_image_pixels(const TextImage *im);   /* its texture's pixels (0x4323b0: A forced without alpha); free them */
void text_bank_free(TextBank *b);
const uint16_t *text_string(const TextBank *b, uint32_t ref);   /* 0x446ec0 for 0x0002xxxx; NULL when absent */

/* ---- the 2D quads ---- */
typedef struct { float x, y, z, rhw; uint32_t c; float u, v; } TextVtx;   /* FVF 0x144, 28 bytes */
#define TEXT_TEX_FONT 0x10000   /* a quad's texture: an image index, or TEXT_TEX_FONT + a font page */
#define TEXT_TEX_WHITE 0x30000  /* or the engine's white 32 x 32 texture [0x50c570] (0x4329e0 fills it with 0xffffffff) */
#define TEXT_TEX_LEVEL 0x20000  /* or TEXT_TEX_LEVEL + an image of the level's bank (bank 1, [0x50ba24]) */
typedef struct {
    int tex;
    int add;        /* the flag's blend (flag >> 8): 0 for 1, SRCALPHA / INVSRCALPHA (SPRITE); 1 for 2, ONE / ONE */
    TextVtx v[6];   /* a triangle list: top left, bottom left, bottom right, top left, bottom right, top right
                     * (0x422330's free quads: v0, v1, v3, v1, v2, v3) */
} TextQuad;
typedef struct {
    TextQuad *q;
    int n, cap;
    float sw, sh;   /* the render size in pixels ([0x4ec378]+4/+8) */
    /* ours (docs/HUD.md 11): how the 640 x 480 units lie on a screen that is not 4:3. mapped 0: stretched over it, the
     * original's own arithmetic; else x mx + ox, y my + oy */
    int layout;     /* TEXT_WIDE .. TEXT_STRETCH */
    float hud;      /* the HUD's size, 1 the original's (0 too) */
    int mapped;
    float mx, my, ox, oy;
} TextList;
enum { TEXT_WIDE, TEXT_43, TEXT_STRETCH };   /* the HUD at the screen's edges; in its 4:3 middle; all stretched */

/* the maps, for the quads and the text queued after them. On a 4:3 screen, or with TEXT_STRETCH, all of them are the
 * original's at size 1 */
void text_begin(TextList *l);                          /* the list emptied, the map text_anchor(l, 0, 0) */
void text_anchor(TextList *l, float ax, float ay);     /* in shape, on the screen's left (-1), middle (0), right (1) and
                                                        * top (-1) .. bottom (1) */
void text_anchor_hud(TextList *l, float ax, float ay); /* the same for the HUD: its layout and its size */
void text_anchor_fill(TextList *l);                    /* stretched over the whole screen */
/* in shape, (x, y) at the pixel (px, py), at k times the size; text_anchor_point: where a point of the picture,
 * projected to 640 x 480, is on the screen */
void text_anchor_to(TextList *l, float x, float y, float px, float py, float k);
void text_anchor_point(TextList *l, float x, float y);
void text_pixel(const TextList *l, float x, float y, float out[2]);   /* a point through the map */
float text_side(const TextList *l);   /* the units a wide screen shows left of 0 (and right of 640) */

/* 0x421ed0: a quad in 640 x 480 units from image img of the bank, its source rectangle in texels, uv = s / W and
 * 1 - t / H, clipped to the screen; flag 0x107 or 0x207 */
void text_quad_virtual(TextList *l, const TextBank *b, int img, float x, float y, float w, float h, float u, float v,
                       float du, float dv, const uint32_t c[4], int flag);
/* 0x421a20: a quad in integer 640 x 480 units from image img of the bank, its source rectangle in texels (u, v, du,
 * dv; du or dv < 0 mirrors), uv = (s + 0.5) / W and 1 - (t + 0.5) / H, clipped to the screen; flag 0x107 or 0x207 */
void text_quad_int(TextList *l, const TextBank *b, int img, int x, int y, int w, int h, int u, int v, int du, int dv,
                   const uint32_t c[4], int flag);
/* the same for a picture of the whole screen: in shape, cut at the sides or at the top and bottom (fy: 0 keeps the top,
 * 0.5 the middle) */
void text_quad_cover(TextList *l, const TextBank *b, int img, float fy, int u, int v, int du, int dv,
                     const uint32_t c[4], int flag);
/* 0x422330: four corners v0..v3 in 640 x 480 units with their texel uvs, not clipped */
void text_quad_free(TextList *l, const TextBank *b, int img, const float xy[4][2], const float st[4][2],
                    const uint32_t c[4], int flag);
/* six vertices as they are (pixels of the render size, their own uvs) from image img of the bank: a list entry
 * filled by its maker (0x495e00's splashes); flag 0x107 or 0x207 */
void text_quad_raw(TextList *l, const TextBank *b, int img, const TextVtx v[6], int flag);

/* ---- the font object (vtable 0x4bc3c8): mode 3, a 640 x 480 screen ---- */
typedef struct {
    const TextBank *b;
    float vw, vh, ow, oh;   /* +0x2c/+0x30 the virtual screen, +0x34/+0x38 the output size */
    float size;             /* +0x4c */
    float sx, sy, k;        /* +0x50/+0x54 = out / virtual, +0x58 = size / (H - B) */
    float extra;            /* +0x28: 0 */
    uint32_t colour;        /* +0x70 */
} TextFont;

void text_font_init(TextFont *f, const TextBank *b, float out_w, float out_h);
void text_font_size(TextFont *f, float size);   /* 0x428b40 */
void text_font_measure(const TextFont *f, const uint16_t *s, float *w, float *h);   /* 0x428c10 */
void text_font_draw(TextFont *f, TextList *l, float *x, float *y, const uint16_t *s);   /* 0x446bb0 */
float text_font_cell(const TextFont *f);   /* 0x428a50: the cell height */

/* ---- the text box App+0x8c ---- */
typedef struct {
    uint16_t mark[13][2];   /* +0x00: the first two codes of strings 2..14 (@X @O @C @T ... @@ @I @1 @2) */
    int32_t state;          /* +0x38: 0 off, 1 fades in, 2 shown, 3 fades out */
    struct { uint32_t id; float x, y; } line[3];   /* +0x3c */
    int nlines;             /* +0x60 */
    int32_t var;            /* +0x64: the VM variable that hides it when not 0, -1 = none */
    float t;                /* +0x68 */
    float size;             /* +0x6c */
    int32_t rect[4];        /* +0x70: left, top, right, bottom (not drawn) */
    uint32_t c80, c84, c88, c8c;   /* the first letter's, the text's and the two highlights' colours */
    uint8_t dropcap;        /* +0x90 */
    float px, py;           /* +0x94/+0x98 */
    uint8_t shadow;         /* +0x9c */
    uint8_t tog[3];         /* +0x9d..+0x9f, reset every frame */
    uint32_t colour;        /* the font colour the state gave this frame (0x4724f0 before its draw) */
} TextBox;

void textbox_init(TextBox *t);                          /* a new box, then 0x471f40 */
void textbox_reset(TextBox *t);                         /* 0x471f40: hidden, no variable, its place and colours */
void textbox_hide(TextBox *t);                          /* 0x4723d0 */
void textbox_pos(TextBox *t, float x, float y);         /* 0x472ab0 */
void textbox_alpha(TextBox *t, float a);                /* 0x472ad0: the alpha byte of +0x80 / +0x84 = ftol(a) */
/* 0x471fc0(h_align, v_align, id1, id2, id3, dropcap, c80, c84, var): the box's lines, size and place */
void textbox_set(TextBox *t, TextFont *f, int h_align, int v_align, uint32_t id1, uint32_t id2, uint32_t id3,
                 int dropcap, uint32_t c80, uint32_t c84, int32_t var);
/* 0x4724f0, its first half: the clock and the fade; get_var reads a VM variable. Then textbox_draw, its second half */
void textbox_tick(TextBox *t, TextFont *f, float dt, int32_t (*get_var)(void *user, uint32_t var), void *user);
void textbox_draw(TextBox *t, TextFont *f, TextList *l);

/* 0x49b430: the voice lines' box, three quads of common image 83 at height y (640 x 480 units) */
void text_cloud_box(TextList *l, const TextBank *b, float y);

#endif

/*
 * psyq_mock/libgpu.h
 *
 * Graphics primitives, ordering-table macros and drawing-environment types
 * for the PlayStation GPU library.
 *
 * Independent implementation written from how the game uses the API, with a
 * few ambiguous macros checked against observed behavior. Contains no Sony
 * code.
 *
 * Packet conventions (read this before touching the renderer)
 *
 *  1. The first word of every primitive is its "tag". On the PlayStation it
 *     held a 24-bit address plus an 8-bit length. Here it holds the full
 *     32-bit pointer to the next primitive, so Wii addresses (0x8xxxxxxx,
 *     0x9xxxxxxx) fit. The length is not stored: setlen() does nothing, and
 *     the renderer works out a packet's shape from its command byte.
 *     The end of a chain is PSYQ_OT_END.
 *
 *  2. Command byte. getcode()/setcode() address byte 7 of the primitive.
 *     That is the "code" field of an ordinary polygon, line, sprite or tile.
 *
 *  3. Packets that carry a GPU command word (draw-area, draw-mode and the
 *     tpage word inside the game's TPOLY/TSPRT/TLINE/TTILE primitives) keep
 *     the PlayStation byte image: the word is stored as its four
 *     little-endian bytes whatever the host byte order, so the command byte
 *     lands at the same offset as for a polygon. psyq_gp0() builds such a
 *     word and psyq_gp0_read() decodes one. A primitive whose byte 7 is 0xE1
 *     starts with a draw-mode word; the real primitive follows at +4, as if
 *     that word were its tag.
 *
 *  4. Everything else (coordinates, UVs, colors, clut, tpage fields) is
 *     ordinary struct fields in host byte order, accessed by name. The
 *     renderer must read them by name, not through byte offsets.
 *
 * The functions declared at the bottom are implemented in source/wii_pal/.
 */
#ifndef PSYQ_MOCK_LIBGPU_H
#define PSYQ_MOCK_LIBGPU_H

#include <string.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------- */
/* Basic types                                                            */
/* ---------------------------------------------------------------------- */

typedef struct RECT {
    short x, y;
    short w, h;
} RECT;

/* End-of-chain marker stored in a tag. Cannot collide with a real pointer. */
#define PSYQ_OT_END     ((u_long)0xffffffffUL)

typedef struct P_TAG {
    u_long  next;
    u_char  r0, g0, b0, code;
} P_TAG;

typedef struct P_CODE {
    u_char  r0, g0, b0, code;
} P_CODE;

/* ---------------------------------------------------------------------- */
/* GPU command words                                                      */
/* ---------------------------------------------------------------------- */

/* Build a word whose in-memory bytes are those of the PlayStation's
 * little-endian value v. */
static inline u_long psyq_gp0(unsigned int v)
{
    unsigned char b[4];
    unsigned int  w;
    b[0] = (unsigned char)(v);
    b[1] = (unsigned char)(v >> 8);
    b[2] = (unsigned char)(v >> 16);
    b[3] = (unsigned char)(v >> 24);
    memcpy(&w, b, sizeof(w));
    return (u_long)w;
}

/* Inverse of psyq_gp0(): recover the PlayStation value from a stored word. */
static inline unsigned int psyq_gp0_read(u_long stored)
{
    unsigned int  w = (unsigned int)stored;
    unsigned char b[4];
    memcpy(b, &w, sizeof(w));
    return  (unsigned int)b[0]        | ((unsigned int)b[1] << 8) |
           ((unsigned int)b[2] << 16) | ((unsigned int)b[3] << 24);
}

/* Draw-mode command (0xE1): tpage bits, dither, draw-to-display-area. */
#define _get_mode(dfe, dtd, tpage)                          \
    psyq_gp0(0xe1000000u |                                  \
             ((dtd) ? 0x0200u : 0u) |                       \
             ((dfe) ? 0x0400u : 0u) |                       \
             ((unsigned int)(tpage) & 0x09ffu))

/* ---------------------------------------------------------------------- */
/* Primitives                                                             */
/* ---------------------------------------------------------------------- */

typedef struct POLY_F3 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
    short  x1, y1;
    short  x2, y2;
} POLY_F3;

typedef struct POLY_F4 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
    short  x1, y1;
    short  x2, y2;
    short  x3, y3;
} POLY_F4;

typedef struct POLY_FT3 {
    u_long  tag;
    u_char  r0, g0, b0, code;
    short   x0, y0;
    u_char  u0, v0;
    u_short clut;
    short   x1, y1;
    u_char  u1, v1;
    u_short tpage;
    short   x2, y2;
    u_char  u2, v2;
    u_short pad1;
} POLY_FT3;

typedef struct POLY_FT4 {
    u_long  tag;
    u_char  r0, g0, b0, code;
    short   x0, y0;
    u_char  u0, v0;
    u_short clut;
    short   x1, y1;
    u_char  u1, v1;
    u_short tpage;
    short   x2, y2;
    u_char  u2, v2;
    u_short pad1;
    short   x3, y3;
    u_char  u3, v3;
    u_short pad2;
} POLY_FT4;

typedef struct POLY_G3 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
    u_char r1, g1, b1, pad1;
    short  x1, y1;
    u_char r2, g2, b2, pad2;
    short  x2, y2;
} POLY_G3;

typedef struct POLY_G4 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
    u_char r1, g1, b1, pad1;
    short  x1, y1;
    u_char r2, g2, b2, pad2;
    short  x2, y2;
    u_char r3, g3, b3, pad3;
    short  x3, y3;
} POLY_G4;

typedef struct POLY_GT3 {
    u_long  tag;
    u_char  r0, g0, b0, code;
    short   x0, y0;
    u_char  u0, v0;
    u_short clut;
    u_char  r1, g1, b1, p1;
    short   x1, y1;
    u_char  u1, v1;
    u_short tpage;
    u_char  r2, g2, b2, p2;
    short   x2, y2;
    u_char  u2, v2;
    u_short pad2;
} POLY_GT3;

typedef struct POLY_GT4 {
    u_long  tag;
    u_char  r0, g0, b0, code;
    short   x0, y0;
    u_char  u0, v0;
    u_short clut;
    u_char  r1, g1, b1, p1;
    short   x1, y1;
    u_char  u1, v1;
    u_short tpage;
    u_char  r2, g2, b2, p2;
    short   x2, y2;
    u_char  u2, v2;
    u_short pad2;
    u_char  r3, g3, b3, p3;
    short   x3, y3;
    u_char  u3, v3;
    u_short pad3;
} POLY_GT4;

typedef struct LINE_F2 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
    short  x1, y1;
} LINE_F2;

typedef struct LINE_G2 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
    u_char r1, g1, b1, p1;
    short  x1, y1;
} LINE_G2;

typedef struct LINE_F3 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
    short  x1, y1;
    short  x2, y2;
    u_long pad;
} LINE_F3;

typedef struct LINE_G3 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
    u_char r1, g1, b1, p1;
    short  x1, y1;
    u_char r2, g2, b2, p2;
    short  x2, y2;
    u_long pad;
} LINE_G3;

typedef struct LINE_F4 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
    short  x1, y1;
    short  x2, y2;
    short  x3, y3;
    u_long pad;
} LINE_F4;

typedef struct LINE_G4 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
    u_char r1, g1, b1, p1;
    short  x1, y1;
    u_char r2, g2, b2, p2;
    short  x2, y2;
    u_char r3, g3, b3, p3;
    short  x3, y3;
    u_long pad;
} LINE_G4;

typedef struct SPRT {
    u_long  tag;
    u_char  r0, g0, b0, code;
    short   x0, y0;
    u_char  u0, v0;
    u_short clut;
    short   w, h;
} SPRT;

typedef struct SPRT_8 {
    u_long  tag;
    u_char  r0, g0, b0, code;
    short   x0, y0;
    u_char  u0, v0;
    u_short clut;
} SPRT_8;

typedef struct SPRT_16 {
    u_long  tag;
    u_char  r0, g0, b0, code;
    short   x0, y0;
    u_char  u0, v0;
    u_short clut;
} SPRT_16;

typedef struct TILE {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
    short  w, h;
} TILE;

typedef struct TILE_1 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
} TILE_1;

typedef struct TILE_8 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
} TILE_8;

typedef struct TILE_16 {
    u_long tag;
    u_char r0, g0, b0, code;
    short  x0, y0;
} TILE_16;

/* State-change packets. The words are PlayStation byte images (psyq_gp0). */
typedef struct DR_AREA { u_long tag; u_long code[2];  } DR_AREA;     /* draw area      */
typedef struct DR_MODE { u_long tag; u_long code[2];  } DR_MODE;     /* mode + window  */
typedef struct DR_TPAGE { u_long tag; u_long code[1];  } DR_TPAGE;    /* mode only      */
typedef struct DR_OFFSET { u_long tag; u_long code[1];  } DR_OFFSET;   /* draw offset    */
typedef struct DR_ENV { u_long tag; u_long code[15]; } DR_ENV;      /* full env       */

/* ---------------------------------------------------------------------- */
/* Display and drawing environments                                       */
/* ---------------------------------------------------------------------- */

typedef struct DRAWENV {
    RECT    clip;       /* drawing area in VRAM                    */
    short   ofs[2];     /* drawing offset                          */
    RECT    tw;         /* texture window                          */
    u_short tpage;      /* initial texture page                    */
    u_char  dtd;        /* dither                                  */
    u_char  dfe;        /* drawing to the display area allowed     */
    u_char  isbg;       /* clear the area when the env is applied  */
    u_char  r0, g0, b0; /* clear color                             */
    DR_ENV  dr_env;     /* packet form, filled by SetDrawEnv()     */
} DRAWENV;

typedef struct DISPENV {
    RECT   disp;        /* area of VRAM shown                      */
    RECT   screen;      /* position and size on the TV             */
    u_char isinter;     /* interlace                               */
    u_char isrgb24;     /* 24-bit color                            */
    u_char pad0, pad1;
} DISPENV;

/* ---------------------------------------------------------------------- */
/* Ordering table and chain macros                                        */
/* ---------------------------------------------------------------------- */

#define setaddr(p, a)       (*(u_long *)(p) = (u_long)(a))
#define getaddr(p)          (*(u_long *)(p))
#define termPrim(p)         setaddr((p), PSYQ_OT_END)
#define isendprim(p)        (getaddr(p) == PSYQ_OT_END)
#define nextPrim(p)         ((void *)getaddr(p))

/* The renderer derives packet length from the command byte. */
#define setlen(p, l)        ((void)(p), (void)(l))

#define setcode(p, c)       (((u_char *)(p))[7] = (u_char)(c))
#define getcode(p)          (((u_char *)(p))[7])

/* Insert p at the head of the list that starts at ot. */
#define addPrim(ot, p)      (setaddr((p), getaddr(ot)), setaddr((ot), (p)))
#define addPrims(ot, p0, p1) \
                            (setaddr((p1), getaddr(ot)), setaddr((ot), (p0)))
#define catPrim(p0, p1)     setaddr((p0), (p1))

/* ---------------------------------------------------------------------- */
/* Primitive initializers                                                 */
/* ---------------------------------------------------------------------- */

#define setPolyF3(p)        setlen(p, 4),  setcode(p, 0x20)
#define setPolyFT3(p)       setlen(p, 7),  setcode(p, 0x24)
#define setPolyG3(p)        setlen(p, 6),  setcode(p, 0x30)
#define setPolyGT3(p)       setlen(p, 9),  setcode(p, 0x34)
#define setPolyF4(p)        setlen(p, 5),  setcode(p, 0x28)
#define setPolyFT4(p)       setlen(p, 9),  setcode(p, 0x2c)
#define setPolyG4(p)        setlen(p, 8),  setcode(p, 0x38)
#define setPolyGT4(p)       setlen(p, 12), setcode(p, 0x3c)

#define setSprt8(p)         setlen(p, 3),  setcode(p, 0x74)
#define setSprt16(p)        setlen(p, 3),  setcode(p, 0x7c)
#define setSprt(p)          setlen(p, 4),  setcode(p, 0x64)

#define setTile1(p)         setlen(p, 2),  setcode(p, 0x68)
#define setTile8(p)         setlen(p, 2),  setcode(p, 0x70)
#define setTile16(p)        setlen(p, 2),  setcode(p, 0x78)
#define setTile(p)          setlen(p, 3),  setcode(p, 0x60)

#define setLineF2(p)        setlen(p, 3),  setcode(p, 0x40)
#define setLineG2(p)        setlen(p, 4),  setcode(p, 0x50)
#define setLineF3(p)        setlen(p, 5),  setcode(p, 0x48), (p)->pad = 0x55555555
#define setLineG3(p)        setlen(p, 7),  setcode(p, 0x58), (p)->pad = 0x55555555, (p)->p2 = 0
#define setLineF4(p)        setlen(p, 6),  setcode(p, 0x4c), (p)->pad = 0x55555555
#define setLineG4(p)        setlen(p, 9),  setcode(p, 0x5c), (p)->pad = 0x55555555, (p)->p2 = 0, (p)->p3 = 0

/* Bit 1 of the command byte: semi-transparent. */
#define setSemiTrans(p, abe) \
    ((abe) ? setcode(p, getcode(p) | 0x02) : setcode(p, getcode(p) & ~0x02))

/* Bit 0 of the command byte: when set, texture shading is skipped. */
#define setShadeTex(p, tge) \
    ((tge) ? setcode(p, getcode(p) | 0x01) : setcode(p, getcode(p) & ~0x01))

/* ---------------------------------------------------------------------- */
/* Field setters                                                          */
/* ---------------------------------------------------------------------- */

#define setRGB0(p, _r0, _g0, _b0) \
    (p)->r0 = (_r0), (p)->g0 = (_g0), (p)->b0 = (_b0)
#define setRGB1(p, _r1, _g1, _b1) \
    (p)->r1 = (_r1), (p)->g1 = (_g1), (p)->b1 = (_b1)
#define setRGB2(p, _r2, _g2, _b2) \
    (p)->r2 = (_r2), (p)->g2 = (_g2), (p)->b2 = (_b2)
#define setRGB3(p, _r3, _g3, _b3) \
    (p)->r3 = (_r3), (p)->g3 = (_g3), (p)->b3 = (_b3)

#define setXY0(p, _x0, _y0) \
    (p)->x0 = (_x0), (p)->y0 = (_y0)
#define setXY2(p, _x0, _y0, _x1, _y1) \
    (p)->x0 = (_x0), (p)->y0 = (_y0), (p)->x1 = (_x1), (p)->y1 = (_y1)
#define setXY3(p, _x0, _y0, _x1, _y1, _x2, _y2) \
    (p)->x0 = (_x0), (p)->y0 = (_y0), (p)->x1 = (_x1), (p)->y1 = (_y1), \
    (p)->x2 = (_x2), (p)->y2 = (_y2)
#define setXY4(p, _x0, _y0, _x1, _y1, _x2, _y2, _x3, _y3) \
    (p)->x0 = (_x0), (p)->y0 = (_y0), (p)->x1 = (_x1), (p)->y1 = (_y1), \
    (p)->x2 = (_x2), (p)->y2 = (_y2), (p)->x3 = (_x3), (p)->y3 = (_y3)

/* Axis-aligned quad from a corner and a size. */
#define setXYWH(p, _x0, _y0, _w, _h) \
    (p)->x0 = (_x0),        (p)->y0 = (_y0),        \
    (p)->x1 = (_x0) + (_w), (p)->y1 = (_y0),        \
    (p)->x2 = (_x0),        (p)->y2 = (_y0) + (_h), \
    (p)->x3 = (_x0) + (_w), (p)->y3 = (_y0) + (_h)

#define setUV0(p, _u0, _v0) \
    (p)->u0 = (_u0), (p)->v0 = (_v0)
#define setUV3(p, _u0, _v0, _u1, _v1, _u2, _v2) \
    (p)->u0 = (_u0), (p)->v0 = (_v0), (p)->u1 = (_u1), (p)->v1 = (_v1), \
    (p)->u2 = (_u2), (p)->v2 = (_v2)
#define setUV4(p, _u0, _v0, _u1, _v1, _u2, _v2, _u3, _v3) \
    (p)->u0 = (_u0), (p)->v0 = (_v0), (p)->u1 = (_u1), (p)->v1 = (_v1), \
    (p)->u2 = (_u2), (p)->v2 = (_v2), (p)->u3 = (_u3), (p)->v3 = (_v3)

/* Axis-aligned UV rectangle from a corner and a size. */
#define setUVWH(p, _u0, _v0, _w, _h) \
    (p)->u0 = (_u0),        (p)->v0 = (_v0),        \
    (p)->u1 = (_u0) + (_w), (p)->v1 = (_v0),        \
    (p)->u2 = (_u0),        (p)->v2 = (_v0) + (_h), \
    (p)->u3 = (_u0) + (_w), (p)->v3 = (_v0) + (_h)

#define setRECT(r, _x, _y, _w, _h) \
    (r)->x = (_x), (r)->y = (_y), (r)->w = (_w), (r)->h = (_h)

/*
 * Texture page and CLUT words, laid out as the GPU expects them.
 *   tpage: bits 0-3 page X (in 64-pixel steps), bit 4 page Y (256 steps),
 *          bits 5-6 blend mode, bits 7-8 depth (0 = 4-bit, 1 = 8-bit,
 *          2 = 15-bit), bit 11 page Y high bit.
 *   clut:  bits 0-5 X (in 16-pixel steps), bits 6-14 Y.
 */
#define getTPage(tp, abr, x, y)                                         \
    ((u_short)((((tp)  & 0x3)   << 7) | (((abr) & 0x3) << 5) |          \
               (((y)   & 0x100) >> 4) | (((x)   & 0x3ff) >> 6) |        \
               (((y)   & 0x200) << 2)))
#define getClut(x, y)       ((u_short)(((y) << 6) | (((x) >> 4) & 0x3f)))

#define setTPage(p, tp, abr, x, y)  ((p)->tpage = getTPage(tp, abr, x, y))
#define setClut(p, x, y)            ((p)->clut  = getClut(x, y))

static inline u_short GetTPage(int tp, int abr, int x, int y)
{
    return getTPage(tp, abr, x, y);
}

static inline u_short GetClut(int x, int y)
{
    return getClut(x, y);
}

/* ---------------------------------------------------------------------- */
/* Function-style initializers (the older spelling of the setPoly* macros) */
/* ---------------------------------------------------------------------- */

static inline void SetPolyF3(POLY_F3 *p)    { setPolyF3(p); }
static inline void SetPolyF4(POLY_F4 *p)    { setPolyF4(p); }
static inline void SetPolyFT3(POLY_FT3 *p)  { setPolyFT3(p); }
static inline void SetPolyFT4(POLY_FT4 *p)  { setPolyFT4(p); }
static inline void SetPolyG3(POLY_G3 *p)    { setPolyG3(p); }
static inline void SetPolyG4(POLY_G4 *p)    { setPolyG4(p); }
static inline void SetPolyGT3(POLY_GT3 *p)  { setPolyGT3(p); }
static inline void SetPolyGT4(POLY_GT4 *p)  { setPolyGT4(p); }
static inline void SetSprt(SPRT *p)         { setSprt(p); }
static inline void SetSprt8(SPRT_8 *p)      { setSprt8(p); }
static inline void SetSprt16(SPRT_16 *p)    { setSprt16(p); }
static inline void SetTile(TILE *p)         { setTile(p); }
static inline void SetLineF2(LINE_F2 *p)    { setLineF2(p); }
static inline void SetLineG2(LINE_G2 *p)    { setLineG2(p); }


/* ---------------------------------------------------------------------- */
/* State-change packet builders                                           */
/* ---------------------------------------------------------------------- */

/* Clip rectangle: top-left (0xE3) and bottom-right (0xE4), inclusive. */
static inline void SetDrawArea(DR_AREA *p, const RECT *r)
{
    p->code[0] = psyq_gp0(0xe3000000u |
                          (((unsigned int)r->y & 0x1ffu) << 10) |
                           ((unsigned int)r->x & 0x3ffu));
    p->code[1] = psyq_gp0(0xe4000000u |
                          (((unsigned int)(r->y + r->h - 1) & 0x1ffu) << 10) |
                           ((unsigned int)(r->x + r->w - 1) & 0x3ffu));
}

/* Texture page and dither/display-area flags (0xE1). */
static inline void SetDrawTPage(DR_TPAGE *p, int dfe, int dtd, int tpage)
{
    p->code[0] = _get_mode(dfe, dtd, tpage);
}

/* Draw offset (0xE5). */
static inline void SetDrawOffset(DR_OFFSET *p, const short *ofs)
{
    p->code[0] = psyq_gp0(0xe5000000u |
                          (((unsigned int)ofs[1] & 0x7ffu) << 11) |
                           ((unsigned int)ofs[0] & 0x7ffu));
}


/* ---------------------------------------------------------------------- */
/* Layout checks (32-bit targets only; the host test build is 64-bit)     */
/* ---------------------------------------------------------------------- */

#if defined(__powerpc__) && defined(__cplusplus) && __cplusplus >= 201103L
static_assert(sizeof(u_long) == 4,   "tag must be 32 bits");
static_assert(sizeof(POLY_F3)  == 20, "POLY_F3 layout");
static_assert(sizeof(POLY_F4)  == 24, "POLY_F4 layout");
static_assert(sizeof(POLY_FT3) == 32, "POLY_FT3 layout");
static_assert(sizeof(POLY_FT4) == 40, "POLY_FT4 layout");
static_assert(sizeof(POLY_G3)  == 28, "POLY_G3 layout");
static_assert(sizeof(POLY_G4)  == 36, "POLY_G4 layout");
static_assert(sizeof(POLY_GT3) == 40, "POLY_GT3 layout");
static_assert(sizeof(POLY_GT4) == 52, "POLY_GT4 layout");
static_assert(sizeof(LINE_F2)  == 16, "LINE_F2 layout");
static_assert(sizeof(LINE_G2)  == 20, "LINE_G2 layout");
static_assert(sizeof(SPRT)     == 20, "SPRT layout");
static_assert(sizeof(TILE)     == 16, "TILE layout");
static_assert(sizeof(RECT)     == 8,  "RECT layout");
#endif

/* ---------------------------------------------------------------------- */
/* Library functions (implemented in source/wii_pal/)                     */
/* ---------------------------------------------------------------------- */

int      ResetGraph(int mode);
int      SetGraphDebug(int level);
int      DrawSync(int mode);
void     SetDispMask(int mask);

DISPENV *PutDispEnv(DISPENV *env);
DRAWENV *PutDrawEnv(DRAWENV *env);
DISPENV *SetDefDispEnv(DISPENV *env, int x, int y, int w, int h);
DRAWENV *SetDefDrawEnv(DRAWENV *env, int x, int y, int w, int h);
void     SetDrawEnv(DR_ENV *dr_env, DRAWENV *env);

int      LoadImage(RECT *rect, u_long *p);
int      StoreImage(RECT *rect, u_long *p);
int      MoveImage(RECT *rect, int x, int y);
int      ClearImage(RECT *rect, u_char r, u_char g, u_char b);

void     DrawPrim(void *p);
void     DrawOTag(u_long *p);
u_long  *ClearOTag(u_long *ot, int n);
u_long  *ClearOTagR(u_long *ot, int n);

#ifdef __cplusplus
}
#endif

#endif /* PSYQ_MOCK_LIBGPU_H */

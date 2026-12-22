#pragma GCC optimize ("O3")
/*
 * gpu_soft.cpp
 *
 * Software implementation of the PlayStation GPU for the Wii build. It also
 * keeps the drawing state for the GX back end (gpu_gx.cpp), which is the
 * default. Build with -DWII_SOFT_GPU to use the software rasterizer.
 *
 * The game builds ordering tables of primitives and hands them to DrawOTag().
 * This file keeps a 1024x512 16-bit VRAM image, walks the tables, rasterizes
 * every primitive into that image, and copies the display rectangle to the Wii
 * video framebuffer at each VSync().
 *
 * Packet layout is described at the top of include/psyq_mock/libgpu.h.
 *
 * Independent implementation written from the public GPU documentation of the
 * PlayStation (command byte layout, 15-bit color, texture page and CLUT
 * encoding). Contains no Sony code.
 */

#include <string.h>
#include <stdio.h>
#include <gccore.h>

#include <sys/types.h>
#include <libgpu.h>

#include "gpu_gx.h"

extern "C" {
void *wii_get_xfb(int *width, int *height);   /* wii_boot.cpp */
void  gpu_present(void);
}

/* ---------------------------------------------------------------------- */
/* State                                                                  */
/* ---------------------------------------------------------------------- */

enum { VRAM_W = 1024, VRAM_H = 512 };

static unsigned short s_vram[VRAM_W * VRAM_H] __attribute__((aligned(32)));

static int  s_clipX0 = 0, s_clipY0 = 0, s_clipX1 = 319, s_clipY1 = 239;
static int  s_offX = 0, s_offY = 0;
static unsigned int s_tpage = 0;            /* current draw mode word */
static RECT s_disp = { 0, 0, 320, 240 };
static bool s_dispOn = true;

/* Hardware (GX) drawing. The software rasterizer below is kept as a fallback
 * and is used when this file is built with WII_SOFT_GPU or GX fails to start. */
static bool s_gx = false, s_gxTried = false;
static int  s_areaX = 0, s_areaY = 0;       /* VRAM corner of the current draw area */

static bool gxEnsure(void)
{
    if (!s_gxTried)
    {
        s_gxTried = true;
#ifndef WII_SOFT_GPU
        s_gx = gx_init(s_vram) != 0;
#endif
    }
    return s_gx;
}

extern "C" int wii_gpu_ready(void)
{
    return gxEnsure() ? 1 : 0;
}

static inline void gxSync(void)
{
    gx_set_screen(s_disp.w, s_disp.h);
    gx_set_clip(s_clipX0 - s_areaX, s_clipY0 - s_areaY, s_clipX1 - s_areaX, s_clipY1 - s_areaY);
}

/* Ordering tables registered by ClearOTag()/ClearOTagR(). Their entries are
 * bare 4-byte tags, which must be skipped rather than read as primitives. */
struct OtRange { unsigned int lo, hi; };
enum { MAX_OT_RANGES = 32 };
static OtRange s_ots[MAX_OT_RANGES];
static int     s_otCount;

void gpu_register_ot(u_long *ot, int n)
{
    unsigned int lo = (unsigned int)ot;
    unsigned int hi = lo + (unsigned int)n * 4;
    for (int i = 0; i < s_otCount; i++)
    {
        if (s_ots[i].lo == lo)
        {
            s_ots[i].hi = hi;
            return;
        }
    }
    if (s_otCount < MAX_OT_RANGES)
    {
        s_ots[s_otCount].lo = lo;
        s_ots[s_otCount].hi = hi;
        s_otCount++;
    }
}

static inline bool inOt(unsigned int a)
{
    for (int i = 0; i < s_otCount; i++)
        if (a >= s_ots[i].lo && a < s_ots[i].hi)
            return true;
    return false;
}

/* ---------------------------------------------------------------------- */
/* Pixel helpers                                                          */
/* ---------------------------------------------------------------------- */

static inline int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* Blend a 5-bit-per-channel source over the pixel already in VRAM. */
static inline unsigned short blend555(unsigned short back, int fr, int fg, int fb, int abr)
{
    int br = back & 31, bg = (back >> 5) & 31, bb = (back >> 10) & 31;
    int r, g, b;
    switch (abr)
    {
        case 0:  r = (br + fr) >> 1;  g = (bg + fg) >> 1;  b = (bb + fb) >> 1;  break;
        case 1:  r = br + fr;         g = bg + fg;         b = bb + fb;         break;
        case 2:  r = br - fr;         g = bg - fg;         b = bb - fb;         break;
        default: r = br + (fr >> 2);  g = bg + (fg >> 2);  b = bb + (fb >> 2);  break;
    }
    r = clampi(r, 0, 31);
    g = clampi(g, 0, 31);
    b = clampi(b, 0, 31);
    return (unsigned short)(r | (g << 5) | (b << 10));
}

/* Fetch a texel (raw 15-bit value, 0 means transparent). */
static inline unsigned short texel(unsigned int tpage, int clutX, int clutY, int u, int v)
{
    int baseX = (int)(tpage & 0x0f) * 64;
    int baseY = (int)((tpage >> 4) & 1) * 256;
    int depth = (int)((tpage >> 7) & 3);
    u &= 255;
    v &= 255;
    int y = (baseY + v) & (VRAM_H - 1);
    if (depth == 0)
    {
        unsigned short w = s_vram[y * VRAM_W + ((baseX + (u >> 2)) & (VRAM_W - 1))];
        int idx = (w >> ((u & 3) * 4)) & 15;
        return s_vram[(clutY & (VRAM_H - 1)) * VRAM_W + ((clutX + idx) & (VRAM_W - 1))];
    }
    if (depth == 1)
    {
        unsigned short w = s_vram[y * VRAM_W + ((baseX + (u >> 1)) & (VRAM_W - 1))];
        int idx = (w >> ((u & 1) * 8)) & 255;
        return s_vram[(clutY & (VRAM_H - 1)) * VRAM_W + ((clutX + idx) & (VRAM_W - 1))];
    }
    return s_vram[y * VRAM_W + ((baseX + u) & (VRAM_W - 1))];
}

struct SwVtx
{
    int x, y;
    int u, v;
    int r, g, b;
};

struct DrawFlags
{
    bool textured;
    bool semi;
    bool raw;        /* no shading of texels */
    int  clutX, clutY;
};

/* Write one pixel, applying texture shading and transparency. */
static inline void putPixel(int x, int y, int r, int g, int b, int u, int v, const DrawFlags &f)
{
    unsigned short *dst = &s_vram[y * VRAM_W + x];
    int abr = (int)((s_tpage >> 5) & 3);

    if (f.textured)
    {
        unsigned short t = texel(s_tpage, f.clutX, f.clutY, u, v);
        if (t == 0) return;
        int tr = t & 31, tg = (t >> 5) & 31, tb = (t >> 10) & 31;
        if (!f.raw)
        {
            tr = clampi((tr * r) >> 7, 0, 31);
            tg = clampi((tg * g) >> 7, 0, 31);
            tb = clampi((tb * b) >> 7, 0, 31);
        }
        if (f.semi && (t & 0x8000))
        {
            *dst = (unsigned short)(blend555(*dst, tr, tg, tb, abr) | 0x8000);
        }
        else
        {
            *dst = (unsigned short)(tr | (tg << 5) | (tb << 10) | (t & 0x8000));
        }
    }
    else
    {
        int pr = clampi(r, 0, 255) >> 3, pg = clampi(g, 0, 255) >> 3, pb = clampi(b, 0, 255) >> 3;
        if (f.semi)
            *dst = blend555(*dst, pr, pg, pb, abr);
        else
            *dst = (unsigned short)(pr | (pg << 5) | (pb << 10));
    }
}

/* ---------------------------------------------------------------------- */
/* Triangles                                                              */
/* ---------------------------------------------------------------------- */

static inline int edge(const SwVtx &a, const SwVtx &b, int px, int py)
{
    return (b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x);
}

/* ---------------------------------------------------------------------- */
/* Texture sampling and span drawing                                      */
/* ---------------------------------------------------------------------- */

/* Palette of the current CLUT, kept so that textures sharing one do not
 * re-read it from VRAM for each primitive. */
static unsigned short s_pal[256];
static int            s_palKey = -1;

static inline void invalidatePalette(void) { s_palKey = -1; }

struct Tex
{
    const unsigned short *pal;
    int baseX, baseY;
    int depth;
};

static inline void setupTex(Tex &t, const DrawFlags &f)
{
    t.baseX = (int)(s_tpage & 0x0f) * 64;
    t.baseY = (int)((s_tpage >> 4) & 1) * 256;
    t.depth = (int)((s_tpage >> 7) & 3);
    t.pal   = s_pal;
    if (t.depth < 2)
    {
        int key = f.clutX | (f.clutY << 10) | (t.depth << 20);
        if (key != s_palKey)
        {
            int n = t.depth == 0 ? 16 : 256;
            const unsigned short *src = &s_vram[(f.clutY & (VRAM_H - 1)) * VRAM_W];
            for (int i = 0; i < n; i++)
                s_pal[i] = src[(f.clutX + i) & (VRAM_W - 1)];
            s_palKey = key;
        }
    }
}

static inline unsigned short fetchTexel(const Tex &t, int u, int v)
{
    const unsigned short *row = &s_vram[(t.baseY + (v & 255)) * VRAM_W];
    u &= 255;
    if (t.depth == 0)
        return t.pal[(row[(t.baseX + (u >> 2)) & (VRAM_W - 1)] >> ((u & 3) << 2)) & 15];
    if (t.depth == 1)
        return t.pal[(row[(t.baseX + (u >> 1)) & (VRAM_W - 1)] >> ((u & 1) << 3)) & 255];
    return row[(t.baseX + u) & (VRAM_W - 1)];
}

/* Textured span, specialized on the texture depth, shading and transparency
 * so the compiler can remove the per-pixel decisions. */
template <int DEPTH, bool SHADE, bool SEMI>
static void spanTex(unsigned short *dst, int n, int u, int v, int du, int dv,
                    int r, int g, int b, int dr, int dg, int db, const Tex &t, int abr)
{
    const unsigned short *pal = t.pal;
    const unsigned short *vram = s_vram;

    if (dv == 0 && du == (1 << 16))
    {
        /* Unscaled, unrotated row: the source row stays fixed. */
        const unsigned short *src = vram + (t.baseY + ((v >> 16) & 255)) * VRAM_W;
        const int bx = t.baseX;
        int ui = (u >> 16) & 255;
        for (int i = 0; i < n; i++, dst++, ui = (ui + 1) & 255, r += dr, g += dg, b += db)
        {
            unsigned int tx;
            if (DEPTH == 0)
                tx = pal[(src[(bx + (ui >> 2)) & (VRAM_W - 1)] >> ((ui & 3) << 2)) & 15];
            else if (DEPTH == 1)
                tx = pal[(src[(bx + (ui >> 1)) & (VRAM_W - 1)] >> ((ui & 1) << 3)) & 255];
            else
                tx = src[(bx + ui) & (VRAM_W - 1)];
            if (tx == 0) continue;

            unsigned int out = tx;
            if (SHADE)
            {
                int tr = ((tx & 31) * (r >> 16)) >> 7;
                int tg = (((tx >> 5) & 31) * (g >> 16)) >> 7;
                int tb = (((tx >> 10) & 31) * (b >> 16)) >> 7;
                if (tr > 31) tr = 31;
                if (tg > 31) tg = 31;
                if (tb > 31) tb = 31;
                out = (unsigned int)(tr | (tg << 5) | (tb << 10) | (tx & 0x8000));
            }
            if (SEMI && (tx & 0x8000))
                *dst = (unsigned short)(blend555(*dst, out & 31, (out >> 5) & 31, (out >> 10) & 31, abr) | 0x8000);
            else
                *dst = (unsigned short)out;
        }
        return;
    }
    int vi = -1;
    const unsigned short *row = vram;

    for (int i = 0; i < n; i++, dst++, u += du, v += dv, r += dr, g += dg, b += db)
    {
        const int vn = (v >> 16) & 255;
        if (vn != vi)
        {
            vi = vn;
            row = vram + (t.baseY + vn) * VRAM_W;
        }
        const int ui = (u >> 16) & 255;

        unsigned int tx;
        if (DEPTH == 0)
            tx = pal[(row[(t.baseX + (ui >> 2)) & (VRAM_W - 1)] >> ((ui & 3) << 2)) & 15];
        else if (DEPTH == 1)
            tx = pal[(row[(t.baseX + (ui >> 1)) & (VRAM_W - 1)] >> ((ui & 1) << 3)) & 255];
        else
            tx = row[(t.baseX + ui) & (VRAM_W - 1)];
        if (tx == 0) continue;

        unsigned int out = tx;
        if (SHADE)
        {
            int tr = ((tx & 31) * (r >> 16)) >> 7;
            int tg = (((tx >> 5) & 31) * (g >> 16)) >> 7;
            int tb = (((tx >> 10) & 31) * (b >> 16)) >> 7;
            if (tr > 31) tr = 31;
            if (tg > 31) tg = 31;
            if (tb > 31) tb = 31;
            out = (unsigned int)(tr | (tg << 5) | (tb << 10) | (tx & 0x8000));
        }
        if (SEMI && (tx & 0x8000))
            *dst = (unsigned short)(blend555(*dst, out & 31, (out >> 5) & 31, (out >> 10) & 31, abr) | 0x8000);
        else
            *dst = (unsigned short)out;
    }
}

typedef void (*SpanFn)(unsigned short *, int, int, int, int, int, int, int, int, int, int, int, const Tex &, int);

static SpanFn pickSpan(int depth, bool shade, bool semi)
{
    static const SpanFn table[3][2][2] = {
        { { spanTex<0, false, false>, spanTex<0, false, true> }, { spanTex<0, true, false>, spanTex<0, true, true> } },
        { { spanTex<1, false, false>, spanTex<1, false, true> }, { spanTex<1, true, false>, spanTex<1, true, true> } },
        { { spanTex<2, false, false>, spanTex<2, false, true> }, { spanTex<2, true, false>, spanTex<2, true, true> } },
    };
    return table[depth > 2 ? 2 : depth][shade ? 1 : 0][semi ? 1 : 0];
}

/* Draw n pixels of one row. u, v and the colors are 16.16 fixed point. */
static void drawSpan(unsigned short *dst, int n, int u, int v, int du, int dv,
                     int r, int g, int b, int dr, int dg, int db,
                     const DrawFlags &f, const Tex &t)
{
    const int abr = (int)((s_tpage >> 5) & 3);

    if (f.textured)
    {
        const bool flat  = (dr | dg | db) == 0;
        const bool shade = !f.raw && !(flat && r == (128 << 16) && g == (128 << 16) && b == (128 << 16));
        pickSpan(t.depth, shade, f.semi)(dst, n, u, v, du, dv, r, g, b, dr, dg, db, t, abr);
    }
    else
    {
        if (!f.semi && (dr | dg | db) == 0)
        {
            /* Constant color across the row: fill two pixels per store. */
            const unsigned int px = (unsigned int)(clampi(r >> 16, 0, 255) >> 3) |
                                    ((unsigned int)(clampi(g >> 16, 0, 255) >> 3) << 5) |
                                    ((unsigned int)(clampi(b >> 16, 0, 255) >> 3) << 10);
            int left = n;
            if (((unsigned int)(size_t)dst & 2) && left > 0) { *dst++ = (unsigned short)px; left--; }
            const unsigned int pair = px | (px << 16);
            unsigned int *d32 = (unsigned int *)dst;
            int pairs = left >> 1;
            while (pairs--) *d32++ = pair;
            if (left & 1) *(unsigned short *)d32 = (unsigned short)px;
            return;
        }
        for (int i = 0; i < n; i++, dst++, r += dr, g += dg, b += db)
        {
            int pr = clampi(r >> 16, 0, 255) >> 3;
            int pg = clampi(g >> 16, 0, 255) >> 3;
            int pb = clampi(b >> 16, 0, 255) >> 3;
            if (f.semi)
                *dst = blend555(*dst, pr, pg, pb, abr);
            else
                *dst = (unsigned short)(pr | (pg << 5) | (pb << 10));
        }
    }
}

static inline int fixed(float x) { return (int)(x * 65536.0f); }

static void drawTri(SwVtx a, SwVtx b, SwVtx c, const DrawFlags &f)
{
    a.x += s_offX;  a.y += s_offY;
    b.x += s_offX;  b.y += s_offY;
    c.x += s_offX;  c.y += s_offY;

    int area = edge(a, b, c.x, c.y);
    if (area == 0) return;
    if (area < 0)
    {
        SwVtx t = b; b = c; c = t;
        area = -area;
    }

    int minX = a.x < b.x ? (a.x < c.x ? a.x : c.x) : (b.x < c.x ? b.x : c.x);
    int maxX = a.x > b.x ? (a.x > c.x ? a.x : c.x) : (b.x > c.x ? b.x : c.x);
    int minY = a.y < b.y ? (a.y < c.y ? a.y : c.y) : (b.y < c.y ? b.y : c.y);
    int maxY = a.y > b.y ? (a.y > c.y ? a.y : c.y) : (b.y > c.y ? b.y : c.y);
    if (maxX - minX >= 1024 || maxY - minY >= 512) return;   /* the GPU rejects these */

    if (minX < s_clipX0) minX = s_clipX0;
    if (minY < s_clipY0) minY = s_clipY0;
    if (maxX > s_clipX1) maxX = s_clipX1;
    if (maxY > s_clipY1) maxY = s_clipY1;
    if (minX > maxX || minY > maxY) return;

    const float inv = 1.0f / (float)area;

    /* Edge (p,q) is a top or left edge when its pixels are included. */
    #define TOPLEFT(p, q) ((((q).y - (p).y) == 0 && ((q).x - (p).x) > 0) || ((q).y - (p).y) < 0)
    const int bias0 = TOPLEFT(b, c) ? 0 : 1;
    const int bias1 = TOPLEFT(c, a) ? 0 : 1;
    const int bias2 = TOPLEFT(a, b) ? 0 : 1;
    #undef TOPLEFT

    /* Edge functions are linear in x and y. */
    const int dw0x = -(c.y - b.y), dw0y = (c.x - b.x);
    const int dw1x = -(a.y - c.y), dw1y = (a.x - c.x);
    const int dw2x = -(b.y - a.y), dw2y = (b.x - a.x);

    #define PLANE(attr) ((a.attr * dw0x + b.attr * dw1x + c.attr * dw2x) * inv)
    const bool flatColor = a.r == b.r && b.r == c.r && a.g == b.g && b.g == c.g &&
                           a.b == b.b && b.b == c.b;
    const int dux = f.textured ? fixed(PLANE(u)) : 0;
    const int dvx = f.textured ? fixed(PLANE(v)) : 0;
    const int drx = flatColor ? 0 : fixed(PLANE(r));
    const int dgx = flatColor ? 0 : fixed(PLANE(g));
    const int dbx = flatColor ? 0 : fixed(PLANE(b));
    #undef PLANE

    Tex tex;
    if (f.textured) setupTex(tex, f);

    int rw0 = edge(b, c, minX, minY);
    int rw1 = edge(c, a, minX, minY);
    int rw2 = edge(a, b, minX, minY);

    for (int y = minY; y <= maxY; y++, rw0 += dw0y, rw1 += dw1y, rw2 += dw2y)
    {
        /* Solve the three edge tests for the covered range of this row. */
        int xs = 0, xe = maxX - minX;
        bool empty = false;
        const int   rw[3] = { rw0, rw1, rw2 };
        const int   dx[3] = { dw0x, dw1x, dw2x };
        const int   bs[3] = { bias0, bias1, bias2 };
        for (int k = 0; k < 3 && !empty; k++)
        {
            int need = bs[k] - rw[k];                 /* rw + dx * i >= bs */
            if (dx[k] > 0)
            {
                int lo = need <= 0 ? 0 : (need + dx[k] - 1) / dx[k];
                if (lo > xs) xs = lo;
            }
            else if (dx[k] < 0)
            {
                int step = -dx[k];
                int have = rw[k] - bs[k];             /* >= 0 needed */
                int hi = have < 0 ? -1 : have / step;
                if (hi < xe) xe = hi;
            }
            else if (rw[k] < bs[k])
            {
                empty = true;
            }
        }
        if (empty || xs > xe) continue;

        const int x0 = minX + xs;
        const int n  = xe - xs + 1;

        const float l0 = (float)(rw0 + dw0x * xs) * inv;
        const float l1 = (float)(rw1 + dw1x * xs) * inv;
        const float l2 = (float)(rw2 + dw2x * xs) * inv;

        int u = 0, v = 0;
        if (f.textured)
        {
            u = fixed(l0 * a.u + l1 * b.u + l2 * c.u) + 64;
            v = fixed(l0 * a.v + l1 * b.v + l2 * c.v) + 64;
        }
        int r, g, bl;
        if (flatColor)
        {
            r = a.r << 16;  g = a.g << 16;  bl = a.b << 16;
        }
        else
        {
            r  = fixed(l0 * a.r + l1 * b.r + l2 * c.r);
            g  = fixed(l0 * a.g + l1 * b.g + l2 * c.g);
            bl = fixed(l0 * a.b + l1 * b.b + l2 * c.b);
        }

        drawSpan(&s_vram[y * VRAM_W + x0], n, u, v, dux, dvx, r, g, bl, drx, dgx, dbx, f, tex);
    }
}

/* ---------------------------------------------------------------------- */
/* Rectangles and lines                                                   */
/* ---------------------------------------------------------------------- */

static void drawRect(int x, int y, int w, int h, int r, int g, int b,
                     int u0, int v0, const DrawFlags &f)
{
    x += s_offX;
    y += s_offY;

    int skipX = 0, skipY = 0;
    if (x < s_clipX0) { skipX = s_clipX0 - x; }
    if (y < s_clipY0) { skipY = s_clipY0 - y; }
    int xe = x + w - 1, ye = y + h - 1;
    if (xe > s_clipX1) xe = s_clipX1;
    if (ye > s_clipY1) ye = s_clipY1;
    int xs = x + skipX, ys = y + skipY;
    if (xs > xe || ys > ye) return;

    Tex tex;
    if (f.textured) setupTex(tex, f);

    const int n = xe - xs + 1;
    for (int py = ys; py <= ye; py++)
        drawSpan(&s_vram[py * VRAM_W + xs], n,
                 (u0 + skipX) << 16, (v0 + (py - y)) << 16, 1 << 16, 0,
                 r << 16, g << 16, b << 16, 0, 0, 0, f, tex);
}



/* Axis-aligned textured quad with an arbitrary scale and flip. u0/v0 and
 * du/dv are 16.16 fixed point; v advances per row. */
static void drawQuadScaled(int x, int y, int w, int h, int r, int g, int b,
                               int u0, int v0, int du, int dv, const DrawFlags &f)
{
    x += s_offX;
    y += s_offY;

    int skipX = 0, skipY = 0;
    if (x < s_clipX0) skipX = s_clipX0 - x;
    if (y < s_clipY0) skipY = s_clipY0 - y;
    int xe = x + w - 1, ye = y + h - 1;
    if (xe > s_clipX1) xe = s_clipX1;
    if (ye > s_clipY1) ye = s_clipY1;
    const int xs = x + skipX, ys = y + skipY;
    if (xs > xe || ys > ye) return;

    Tex tex;
    setupTex(tex, f);

    const int n = xe - xs + 1;
    for (int py = ys; py <= ye; py++)
        drawSpan(&s_vram[py * VRAM_W + xs], n,
                 u0 + skipX * du, v0 + (py - y) * dv, du, 0,
                 r << 16, g << 16, b << 16, 0, 0, 0, f, tex);
}

static void drawLine(int x0, int y0, int r0, int g0, int b0,
                     int x1, int y1, int r1, int g1, int b1, const DrawFlags &f)
{
    x0 += s_offX; y0 += s_offY;
    x1 += s_offX; y1 += s_offY;

    int dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    if (steps > 2048) return;
    if (steps == 0) steps = 1;

    for (int i = 0; i <= steps; i++)
    {
        int x = x0 + dx * i / steps;
        int y = y0 + dy * i / steps;
        if (x < s_clipX0 || x > s_clipX1 || y < s_clipY0 || y > s_clipY1) continue;
        int r = r0 + (r1 - r0) * i / steps;
        int g = g0 + (g1 - g0) * i / steps;
        int b = b0 + (b1 - b0) * i / steps;
        putPixel(x, y, r, g, b, 0, 0, f);
    }
}

/* ---------------------------------------------------------------------- */
/* Primitive dispatch                                                     */
/* ---------------------------------------------------------------------- */

static inline SwVtx mk(int x, int y, int u, int v, int r, int g, int b)
{
    SwVtx t;
    t.x = x; t.y = y; t.u = u; t.v = v; t.r = r; t.g = g; t.b = b;
    return t;
}

static void applyMode(unsigned int word)
{
    s_tpage = word & 0x19ffu;
}

/* The PlayStation samples a texture at the top left corner of each pixel, GX at
 * the center. Where a texture coordinate runs backwards across the screen
 * (mirrored sprites, glyphs stored rotated in the sheet) GX would read one texel
 * early, cutting a row or column and showing a sliver of the neighboring frame.
 * Moving that coordinate up by one texel selects the same texels as the original. */
static void alignReversedUVs(GxVtx *v, int n)
{
    int addU = 0, addV = 0;
    for (int a = 0; a < n; a++)
        for (int b = 0; b < n; b++)
        {
            const bool acrossX = v[a].y == v[b].y && v[b].x > v[a].x;
            const bool downY   = v[a].x == v[b].x && v[b].y > v[a].y;
            if (!acrossX && !downY) continue;
            if (v[b].u < v[a].u) addU = 1;
            if (v[b].v < v[a].v) addV = 1;
        }
    for (int i = 0; i < n; i++)
    {
        v[i].u += addU;
        v[i].v += addV;
    }
}

static void drawPolygon(unsigned char *q, unsigned int code)
{
    DrawFlags f;
    f.textured = (code & 0x04) != 0;
    f.semi     = (code & 0x02) != 0;
    f.raw      = (code & 0x01) != 0;
    f.clutX = f.clutY = 0;

    bool quad = (code & 0x08) != 0;
    bool gour = (code & 0x10) != 0;
    int  n    = quad ? 4 : 3;

    SwVtx v[4];

    if (!f.textured && !gour)
    {
        POLY_F4 *p = (POLY_F4 *)q;                  /* F3 is a prefix of F4 */
        int r = p->r0, g = p->g0, b = p->b0;
        v[0] = mk(p->x0, p->y0, 0, 0, r, g, b);
        v[1] = mk(p->x1, p->y1, 0, 0, r, g, b);
        v[2] = mk(p->x2, p->y2, 0, 0, r, g, b);
        if (quad) v[3] = mk(p->x3, p->y3, 0, 0, r, g, b);
    }
    else if (!f.textured && gour)
    {
        POLY_G4 *p = (POLY_G4 *)q;
        v[0] = mk(p->x0, p->y0, 0, 0, p->r0, p->g0, p->b0);
        v[1] = mk(p->x1, p->y1, 0, 0, p->r1, p->g1, p->b1);
        v[2] = mk(p->x2, p->y2, 0, 0, p->r2, p->g2, p->b2);
        if (quad) v[3] = mk(p->x3, p->y3, 0, 0, p->r3, p->g3, p->b3);
    }
    else if (f.textured && !gour)
    {
        int r = ((POLY_FT4 *)q)->r0, g = ((POLY_FT4 *)q)->g0, b = ((POLY_FT4 *)q)->b0;
        if (quad)
        {
            POLY_FT4 *p = (POLY_FT4 *)q;
            v[0] = mk(p->x0, p->y0, p->u0, p->v0, r, g, b);
            v[1] = mk(p->x1, p->y1, p->u1, p->v1, r, g, b);
            v[2] = mk(p->x2, p->y2, p->u2, p->v2, r, g, b);
            v[3] = mk(p->x3, p->y3, p->u3, p->v3, r, g, b);
            f.clutX = (p->clut & 0x3f) * 16;  f.clutY = (p->clut >> 6) & 0x1ff;
            applyMode(p->tpage);
        }
        else
        {
            POLY_FT3 *p = (POLY_FT3 *)q;
            v[0] = mk(p->x0, p->y0, p->u0, p->v0, r, g, b);
            v[1] = mk(p->x1, p->y1, p->u1, p->v1, r, g, b);
            v[2] = mk(p->x2, p->y2, p->u2, p->v2, r, g, b);
            f.clutX = (p->clut & 0x3f) * 16;  f.clutY = (p->clut >> 6) & 0x1ff;
            applyMode(p->tpage);
        }
    }
    else
    {
        if (quad)
        {
            POLY_GT4 *p = (POLY_GT4 *)q;
            v[0] = mk(p->x0, p->y0, p->u0, p->v0, p->r0, p->g0, p->b0);
            v[1] = mk(p->x1, p->y1, p->u1, p->v1, p->r1, p->g1, p->b1);
            v[2] = mk(p->x2, p->y2, p->u2, p->v2, p->r2, p->g2, p->b2);
            v[3] = mk(p->x3, p->y3, p->u3, p->v3, p->r3, p->g3, p->b3);
            f.clutX = (p->clut & 0x3f) * 16;  f.clutY = (p->clut >> 6) & 0x1ff;
            applyMode(p->tpage);
        }
        else
        {
            POLY_GT3 *p = (POLY_GT3 *)q;
            v[0] = mk(p->x0, p->y0, p->u0, p->v0, p->r0, p->g0, p->b0);
            v[1] = mk(p->x1, p->y1, p->u1, p->v1, p->r1, p->g1, p->b1);
            v[2] = mk(p->x2, p->y2, p->u2, p->v2, p->r2, p->g2, p->b2);
            f.clutX = (p->clut & 0x3f) * 16;  f.clutY = (p->clut >> 6) & 0x1ff;
            applyMode(p->tpage);
        }
    }

    /* The PS1 GPU silently drops any polygon whose vertices are more than
     * 1023 apart horizontally or 511 apart vertically. Level geometry that
     * crosses the camera plane relies on this; without it the projected
     * vertices stretch into long spikes across the screen. */
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++)
        {
            int dx = v[a].x - v[b].x, dy = v[a].y - v[b].y;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            if (dx > 1023 || dy > 511) return;
        }

    if (s_gx)
    {
        GxVtx gv[4];
        for (int k = 0; k < n; k++)
        {
            gv[k].x = v[k].x + s_offX - s_areaX;
            gv[k].y = v[k].y + s_offY - s_areaY;
            gv[k].u = v[k].u;  gv[k].v = v[k].v;
            gv[k].r = v[k].r;  gv[k].g = v[k].g;  gv[k].b = v[k].b;
        }
        if (f.textured) alignReversedUVs(gv, n);
        gx_poly(gv, n, f.textured, f.semi, f.raw, (int)((s_tpage >> 5) & 3), s_tpage, f.clutX, f.clutY);
        return;
    }

    /* Axis-aligned textured quads (tiles and sprites in any vertex order,
     * scaled or flipped) are drawn as rectangles; two triangles are much
     * slower. */
    if (n == 4 && f.textured &&
        v[0].r == v[1].r && v[0].r == v[2].r && v[0].r == v[3].r &&
        v[0].g == v[1].g && v[0].g == v[2].g && v[0].g == v[3].g &&
        v[0].b == v[1].b && v[0].b == v[2].b && v[0].b == v[3].b)
    {
        int minX = v[0].x, maxX = v[0].x, minY = v[0].y, maxY = v[0].y;
        for (int k = 1; k < 4; k++)
        {
            if (v[k].x < minX) minX = v[k].x;
            if (v[k].x > maxX) maxX = v[k].x;
            if (v[k].y < minY) minY = v[k].y;
            if (v[k].y > maxY) maxY = v[k].y;
        }
        int cu[4] = { 0, 0, 0, 0 }, cv[4] = { 0, 0, 0, 0 };
        int seen = 0;
        bool ok = maxX > minX && maxY > minY;
        for (int k = 0; k < 4 && ok; k++)
        {
            const bool right = v[k].x == maxX, left = v[k].x == minX;
            const bool bot = v[k].y == maxY, top = v[k].y == minY;
            if (!(left || right) || !(top || bot)) { ok = false; break; }
            const int idx = (right ? 1 : 0) | (bot ? 2 : 0);   /* 0=TL 1=TR 2=BL 3=BR */
            seen |= 1 << idx;
            cu[idx] = v[k].u;
            cv[idx] = v[k].v;
        }
        if (ok && seen == 15 && cu[0] == cu[2] && cu[1] == cu[3] && cv[0] == cv[1] && cv[2] == cv[3])
        {
            const int w = maxX - minX, h = maxY - minY;
            const int du = ((cu[1] - cu[0]) << 16) / w;
            const int dv = ((cv[2] - cv[0]) << 16) / h;
            drawQuadScaled(minX, minY, w, h, v[0].r, v[0].g, v[0].b,
                           (cu[0] << 16) + 64, (cv[0] << 16) + 64, du, dv, f);
            return;
        }
    }

    drawTri(v[0], v[1], v[2], f);
    if (n == 4)
        drawTri(v[1], v[2], v[3], f);
}

static void gxRect(int x, int y, int w, int h, int r, int g, int b, int u, int v, const DrawFlags &f)
{
    const int X = x + s_offX - s_areaX, Y = y + s_offY - s_areaY;
    GxVtx q[4] = {
        { X,     Y,     u,     v,     r, g, b },
        { X + w, Y,     u + w, v,     r, g, b },
        { X,     Y + h, u,     v + h, r, g, b },
        { X + w, Y + h, u + w, v + h, r, g, b },
    };
    gx_poly(q, 4, f.textured, f.semi, f.raw, (int)((s_tpage >> 5) & 3), s_tpage, f.clutX, f.clutY);
}

static void drawRectPrim(unsigned char *q, unsigned int code)
{
    DrawFlags f;
    f.textured = (code & 0x04) != 0;
    f.semi     = (code & 0x02) != 0;
    f.raw      = (code & 0x01) != 0;
    f.clutX = f.clutY = 0;

    int size = (int)((code >> 3) & 3);              /* 0 free, 1 1x1, 2 8x8, 3 16x16 */
    int w = 0, h = 0;
    switch (size)
    {
        case 1: w = h = 1;  break;
        case 2: w = h = 8;  break;
        case 3: w = h = 16; break;
        default: break;
    }

    if (f.textured)
    {
        SPRT *p = (SPRT *)q;
        if (size == 0) { w = p->w; h = p->h; }
        f.clutX = (p->clut & 0x3f) * 16;
        f.clutY = (p->clut >> 6) & 0x1ff;
        if (s_gx) gxRect(p->x0, p->y0, w, h, p->r0, p->g0, p->b0, p->u0, p->v0, f);
        else      drawRect(p->x0, p->y0, w, h, p->r0, p->g0, p->b0, p->u0, p->v0, f);
    }
    else
    {
        TILE *p = (TILE *)q;
        if (size == 0) { w = p->w; h = p->h; }
        if (s_gx) gxRect(p->x0, p->y0, w, h, p->r0, p->g0, p->b0, 0, 0, f);
        else      drawRect(p->x0, p->y0, w, h, p->r0, p->g0, p->b0, 0, 0, f);
    }
}

static void drawLinePrim(unsigned char *q, unsigned int code)
{
    DrawFlags f;
    f.textured = false;
    f.semi     = (code & 0x02) != 0;
    f.raw      = false;
    f.clutX = f.clutY = 0;

    bool gour = (code & 0x10) != 0;
    bool poly = (code & 0x08) != 0;                 /* connected line strip */
    int  count = 2;
    if (poly)
        count = (code & 0x04) ? 4 : 3;              /* 0x48 F3, 0x4c F4 ... */
    if (poly && (code & 0x04) == 0 && (code & 0x08)) count = 3;

    short x[4], y[4];
    int   r[4], g[4], b[4];

    if (!gour)
    {
        short *pt = (short *)(q + 8);
        for (int i = 0; i < count; i++) { x[i] = pt[i * 2]; y[i] = pt[i * 2 + 1]; }
        for (int i = 0; i < count; i++) { r[i] = q[4]; g[i] = q[5]; b[i] = q[6]; }
    }
    else
    {
        /* Gouraud lines: color word then vertex word, alternating. */
        for (int i = 0; i < count; i++)
        {
            unsigned char *e = q + 4 + i * 8;
            if (i == 0) { r[0] = e[0]; g[0] = e[1]; b[0] = e[2]; }
            else        { r[i] = e[0]; g[i] = e[1]; b[i] = e[2]; }
            short *pt = (short *)(e + 4);
            x[i] = pt[0]; y[i] = pt[1];
        }
    }

    for (int i = 0; i + 1 < count; i++)
    {
        if (s_gx)
            gx_line(x[i] + s_offX - s_areaX, y[i] + s_offY - s_areaY, r[i], g[i], b[i],
                    x[i + 1] + s_offX - s_areaX, y[i + 1] + s_offY - s_areaY, r[i + 1], g[i + 1], b[i + 1],
                    f.semi, (int)((s_tpage >> 5) & 3));
        else
            drawLine(x[i], y[i], r[i], g[i], b[i], x[i + 1], y[i + 1], r[i + 1], g[i + 1], b[i + 1], f);
    }
}

static void drawAny(unsigned char *q)
{
    if (gxEnsure())
        gxSync();
    unsigned int code = q[7];

    if (code >= 0x20 && code < 0x40)
    {
        drawPolygon(q, code);
    }
    else if (code >= 0x40 && code < 0x60)
    {
        drawLinePrim(q, code);
    }
    else if (code >= 0x60 && code < 0x80)
    {
        drawRectPrim(q, code);
    }
    else if (code == 0xe1)
    {
        /* Draw-mode word in the tag slot of a primitive: apply it, then draw
         * the primitive that follows. */
        u_long *w = (u_long *)q;
        applyMode(psyq_gp0_read(w[1]));
        unsigned char *inner = q + 4;
        unsigned int c2 = inner[7];
        if (c2 >= 0x20 && c2 < 0x80)
            drawAny(inner);
    }
    else if (code == 0xe3)
    {
        u_long *w = (u_long *)q;
        unsigned int a = psyq_gp0_read(w[1]);
        unsigned int b = psyq_gp0_read(w[2]);
        s_clipX0 = (int)(a & 0x3ff);   s_clipY0 = (int)((a >> 10) & 0x1ff);
        s_clipX1 = (int)(b & 0x3ff);   s_clipY1 = (int)((b >> 10) & 0x1ff);
    }
    else if (code == 0xe5)
    {
        u_long *w = (u_long *)q;
        unsigned int a = psyq_gp0_read(w[1]);
        int ox = (int)(a & 0x7ff), oy = (int)((a >> 11) & 0x7ff);
        if (ox & 0x400) ox -= 0x800;
        if (oy & 0x400) oy -= 0x800;
        s_offX = ox;
        s_offY = oy;
    }
}

/* ---------------------------------------------------------------------- */
/* libgpu entry points                                                    */
/* ---------------------------------------------------------------------- */

void DrawPrim(void *p)
{
    if (p) drawAny((unsigned char *)p);
}

void DrawOTag(u_long *p)
{
    int guard = 0;
    while (p && (unsigned int)p != 0xffffffffu && (unsigned int)p >= 0x80000000u)
    {
        unsigned int next = (unsigned int)*p;
        if (!inOt((unsigned int)p))
            drawAny((unsigned char *)p);
        p = (u_long *)next;
        if (++guard > 1000000) break;               /* corrupt chain */
    }
}

static void fillRect(const RECT *r, unsigned short value)
{
    invalidatePalette();
    if (s_gx) gx_vram_dirty(r->x, r->y, r->w, r->h);
    int x0 = r->x, y0 = r->y, x1 = r->x + r->w, y1 = r->y + r->h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > VRAM_W) x1 = VRAM_W;
    if (y1 > VRAM_H) y1 = VRAM_H;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            s_vram[y * VRAM_W + x] = value;
}

int ClearImage(RECT *rect, u_char r, u_char g, u_char b)
{
    fillRect(rect, (unsigned short)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)));
    if (gxEnsure())
    {
        int x0 = rect->x > s_clipX0 ? rect->x : s_clipX0;
        int y0 = rect->y > s_clipY0 ? rect->y : s_clipY0;
        int x1 = rect->x + rect->w - 1 < s_clipX1 ? rect->x + rect->w - 1 : s_clipX1;
        int y1 = rect->y + rect->h - 1 < s_clipY1 ? rect->y + rect->h - 1 : s_clipY1;
        if (x1 >= x0 && y1 >= y0)
        {
            gxSync();
            gx_flat_rect(x0 - s_areaX, y0 - s_areaY, x1 - x0 + 1, y1 - y0 + 1, r, g, b);
        }
    }
    return 0;
}

/* Image data is a stream of little-endian 16-bit words, as stored in the game's
 * data files. */
int LoadImage(RECT *rect, u_long *p)
{
    invalidatePalette();
    const unsigned char *src = (const unsigned char *)p;
    for (int y = 0; y < rect->h; y++)
    {
        int vy = rect->y + y;
        for (int x = 0; x < rect->w; x++)
        {
            unsigned short w = (unsigned short)(src[0] | (src[1] << 8));
            src += 2;
            int vx = rect->x + x;
            if (vx >= 0 && vx < VRAM_W && vy >= 0 && vy < VRAM_H)
                s_vram[vy * VRAM_W + vx] = w;
        }
    }
    if (gxEnsure())
    {
        gx_vram_dirty(rect->x, rect->y, rect->w, rect->h);

        /* A backdrop (full-screen image) is reloaded every frame into whichever of the two
         * screen buffers is next, at y = 0 or y = screen height. Both buffers map to the
         * same native frame here, so draw it whatever buffer it targets. */
        if (rect->x == 0 && rect->w == 512 && rect->h == 256 && (rect->y == 0 || rect->y == 256))
        {
            gxSync();
            gx_set_clip(0, 0, 511, 255);
            gx_blit(rect->x, rect->y, rect->w, rect->h, 0, 0);
            return 0;
        }

        /* An image written into the screen area is drawn into the frame. */
        int x0 = rect->x, y0 = rect->y, x1 = rect->x + rect->w - 1, y1 = rect->y + rect->h - 1;
        int ax0 = x0 > s_clipX0 ? x0 : s_clipX0, ay0 = y0 > s_clipY0 ? y0 : s_clipY0;
        int ax1 = x1 < s_clipX1 ? x1 : s_clipX1, ay1 = y1 < s_clipY1 ? y1 : s_clipY1;
        if (ax1 >= ax0 && ay1 >= ay0)
        {
            gxSync();
            gx_blit(ax0, ay0, ax1 - ax0 + 1, ay1 - ay0 + 1, ax0 - s_areaX, ay0 - s_areaY);
        }
        else
        {
            int dx1 = s_disp.x + s_disp.w - 1, dy1 = s_disp.y + s_disp.h - 1;
            int bx0 = x0 > s_disp.x ? x0 : s_disp.x, by0 = y0 > s_disp.y ? y0 : s_disp.y;
            int bx1 = x1 < dx1 ? x1 : dx1, by1 = y1 < dy1 ? y1 : dy1;
            if (bx1 >= bx0 && by1 >= by0)
            {
                gxSync();
                gx_blit(bx0, by0, bx1 - bx0 + 1, by1 - by0 + 1, bx0 - s_disp.x, by0 - s_disp.y);
            }
        }
    }
    return 0;
}

int StoreImage(RECT *rect, u_long *p)
{
    unsigned char *dst = (unsigned char *)p;
    for (int y = 0; y < rect->h; y++)
    {
        int vy = rect->y + y;
        for (int x = 0; x < rect->w; x++)
        {
            int vx = rect->x + x;
            unsigned short w = 0;
            if (vx >= 0 && vx < VRAM_W && vy >= 0 && vy < VRAM_H)
                w = s_vram[vy * VRAM_W + vx];
            dst[0] = (unsigned char)(w & 0xff);
            dst[1] = (unsigned char)(w >> 8);
            dst += 2;
        }
    }
    return 0;
}

int MoveImage(RECT *rect, int x, int y)
{
    invalidatePalette();
    static unsigned short tmp[VRAM_W * VRAM_H];
    int w = rect->w, h = rect->h;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
        {
            int sx = rect->x + i, sy = rect->y + j;
            tmp[j * w + i] = (sx >= 0 && sx < VRAM_W && sy >= 0 && sy < VRAM_H)
                           ? s_vram[sy * VRAM_W + sx] : 0;
        }
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
        {
            int dx = x + i, dy = y + j;
            if (dx >= 0 && dx < VRAM_W && dy >= 0 && dy < VRAM_H)
                s_vram[dy * VRAM_W + dx] = tmp[j * w + i];
        }
    if (s_gx) gx_vram_dirty(x, y, w, h);
    return 0;
}

int ResetGraph(int mode)
{
    (void)mode;
    s_dispOn = true;
    return 0;
}

int  SetGraphDebug(int level) { (void)level; return 0; }
int  DrawSync(int mode)       { (void)mode; return 0; }
void SetDispMask(int mask)    { s_dispOn = mask != 0; }

DISPENV *PutDispEnv(DISPENV *env)
{
    s_disp = env->disp;
    return env;
}

DRAWENV *PutDrawEnv(DRAWENV *env)
{
    s_clipX0 = env->clip.x;
    s_clipY0 = env->clip.y;
    s_clipX1 = env->clip.x + env->clip.w - 1;
    s_clipY1 = env->clip.y + env->clip.h - 1;
    s_offX   = env->ofs[0];
    s_offY   = env->ofs[1];
    s_areaX  = env->clip.x;
    s_areaY  = env->clip.y;
    s_tpage  = env->tpage & 0x19ffu;
    if (env->isbg)
        ClearImage(&env->clip, env->r0, env->g0, env->b0);
    return env;
}

DISPENV *SetDefDispEnv(DISPENV *env, int x, int y, int w, int h)
{
    memset(env, 0, sizeof(*env));
    env->disp.x = (short)x;  env->disp.y = (short)y;
    env->disp.w = (short)w;  env->disp.h = (short)h;
    env->screen.w = 256;     env->screen.h = 240;
    return env;
}

DRAWENV *SetDefDrawEnv(DRAWENV *env, int x, int y, int w, int h)
{
    memset(env, 0, sizeof(*env));
    env->clip.x = (short)x;  env->clip.y = (short)y;
    env->clip.w = (short)w;  env->clip.h = (short)h;
    env->ofs[0] = (short)x;  env->ofs[1] = (short)y;    /* offset starts at the area's corner */
    env->dtd = 1;
    env->dfe = 1;
    return env;
}

void SetDrawEnv(DR_ENV *dr_env, DRAWENV *env)
{
    (void)dr_env;
    (void)env;
}

u_long *ClearOTag(u_long *ot, int n)
{
    if (n <= 0) return ot;
    for (int i = 0; i < n - 1; ++i) ot[i] = (u_long)(&ot[i + 1]);
    ot[n - 1] = PSYQ_OT_END;
    gpu_register_ot(ot, n);
    return ot;
}

u_long *ClearOTagR(u_long *ot, int n)
{
    if (n <= 0) return ot;
    ot[0] = PSYQ_OT_END;
    for (int i = 1; i < n; ++i) ot[i] = (u_long)(&ot[i - 1]);
    gpu_register_ot(ot, n);
    return ot;
}

/* ---------------------------------------------------------------------- */
/* Presenting to the Wii framebuffer                                      */
/* ---------------------------------------------------------------------- */

static unsigned int s_yuvLut[32768];     /* Y in bits 16-23, Cb 8-15, Cr 0-7 */
static unsigned int s_pairLut[32768];    /* the same color as two identical YUYV pixels */
static bool         s_lutReady;

static void buildLut(void)
{
    for (int c = 0; c < 32768; c++)
    {
        int r = ((c & 31) << 3) | ((c & 31) >> 2);
        int g = (((c >> 5) & 31) << 3) | (((c >> 5) & 31) >> 2);
        int b = (((c >> 10) & 31) << 3) | (((c >> 10) & 31) >> 2);
        int y  = (299 * r + 587 * g + 114 * b) / 1000;
        int cb = 128 + ((-169 * r - 331 * g + 500 * b) / 1000);
        int cr = 128 + ((500 * r - 419 * g - 81 * b) / 1000);
        y  = clampi(y, 16, 235);
        cb = clampi(cb, 16, 240);
        cr = clampi(cr, 16, 240);
        s_yuvLut[c] = ((unsigned int)y << 16) | ((unsigned int)cb << 8) | (unsigned int)cr;
        s_pairLut[c] = ((unsigned int)y << 24) | ((unsigned int)cb << 16) |
                       ((unsigned int)y << 8) | (unsigned int)cr;
    }
    s_lutReady = true;
}

/* Converts the displayed VRAM area to the video framebuffer. The framebuffer
 * is written through the cache and flushed once, because uncached writes (and
 * especially reads) are very slow on the Wii. */
/* Shows one movie frame (RGB565, GX tile order). Returns 0 when GX is not in use. */
extern "C" int gpu_show_video(const unsigned short *tiled565, int w, int h)
{
    if (!gxEnsure()) return 0;
    gx_set_screen(w, h);
    gx_set_clip(0, 0, w - 1, h - 1);
    gx_video_frame(tiled565, w, h);
    gx_present(1);
    return 1;
}

extern "C" void gpu_present(void)
{
    if (gxEnsure())
    {
        gx_present(s_dispOn ? 1 : 0);
        return;
    }

    int outW = 0, outH = 0;
    unsigned int *xfbUncached = (unsigned int *)wii_get_xfb(&outW, &outH);
    if (!xfbUncached || outW <= 0 || outH <= 0) return;
    unsigned int *xfb = (unsigned int *)MEM_K1_TO_K0(xfbUncached);
    if (!s_lutReady) buildLut();

    const int pairs = outW / 2;

    if (!s_dispOn || s_disp.w <= 0 || s_disp.h <= 0)
    {
        for (int i = 0; i < pairs * outH; i++)
            xfb[i] = 0x10801080u;               /* black */
        DCFlushRange(xfb, (u32)(pairs * outH * 4));
        return;
    }

    int sw = s_disp.w;
    if (sw > 1024) sw = 1024;

    if (sw * 2 == outW)
    {
        /* Typical case: every source pixel becomes two identical output pixels
         * and every source row becomes two output rows. */
        for (int sy = 0; sy < s_disp.h && sy * 2 + 1 < outH; sy++)
        {
            const unsigned short *src = &s_vram[((s_disp.y + sy) & (VRAM_H - 1)) * VRAM_W];
            unsigned int *row = xfb + (sy * 2) * pairs;
            int sx = s_disp.x;
            if (sx + sw <= VRAM_W)
            {
                for (int i = 0; i < sw; i++)
                    row[i] = s_pairLut[src[sx + i] & 0x7fff];
            }
            else
            {
                for (int i = 0; i < sw; i++)
                    row[i] = s_pairLut[src[(sx + i) & (VRAM_W - 1)] & 0x7fff];
            }
            memcpy(row + pairs, row, (size_t)pairs * 4);
        }
        DCFlushRange(xfb, (u32)(pairs * outH * 4));
        return;
    }

    /* General scaling. */
    static int xmap[2][1024];
    for (int i = 0; i < pairs; i++)
    {
        xmap[0][i] = (i * 2) * sw / outW;
        xmap[1][i] = (i * 2 + 1) * sw / outW;
    }

    int lastSy = -1;
    for (int oy = 0; oy < outH; oy++)
    {
        int sy = oy * s_disp.h / outH;
        unsigned int *row = xfb + oy * pairs;
        if (sy == lastSy)
        {
            memcpy(row, row - pairs, (size_t)pairs * 4);
            continue;
        }
        lastSy = sy;
        const unsigned short *src = &s_vram[((s_disp.y + sy) & (VRAM_H - 1)) * VRAM_W];
        for (int i = 0; i < pairs; i++)
        {
            unsigned int a = s_yuvLut[src[(s_disp.x + xmap[0][i]) & (VRAM_W - 1)] & 0x7fff];
            unsigned int b = s_yuvLut[src[(s_disp.x + xmap[1][i]) & (VRAM_W - 1)] & 0x7fff];
            unsigned int cb = (((a >> 8) & 255) + ((b >> 8) & 255)) >> 1;
            unsigned int cr = ((a & 255) + (b & 255)) >> 1;
            row[i] = (((a >> 16) & 255) << 24) | (cb << 16) | (((b >> 16) & 255) << 8) | cr;
        }
    }
    DCFlushRange(xfb, (u32)(pairs * outH * 4));
}

/* Clears a 4-bit texture slot, writes a smaller image into its corner and
 * replaces its 16-color palette. */
extern "C" void wii_vram_write_4bit(int tpx, int tpy, int u, int v, int slotW, int slotH,
                                    int w, int h, const unsigned char *pix,
                                    int clutX, int clutY, const unsigned short *pal)
{
    for (int y = 0; y < slotH; y++)
        for (int x = 0; x < slotW; x++)
        {
            const int tu = u + x;
            unsigned short *word = &s_vram[(tpy + v + y) * VRAM_W + tpx + tu / 4];
            const int shift = (tu & 3) * 4;
            const unsigned int c = (x < w && y < h) ? pix[y * w + x] : 0;
            *word = (unsigned short)((*word & ~(15u << shift)) | (c << shift));
        }
    for (int i = 0; i < 16; i++)
        s_vram[clutY * VRAM_W + clutX + i] = pal[i];

    invalidatePalette();
    if (gxEnsure())
    {
        gx_vram_dirty(tpx + u / 4, tpy + v, (slotW + 3) / 4 + 1, slotH);
        gx_vram_dirty(clutX, clutY, 16, 1);
    }
}

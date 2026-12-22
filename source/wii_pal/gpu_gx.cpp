/*
 * gpu_gx.cpp
 *
 * GX drawing back end for the Wii build. See gpu_gx.h.
 *
 * PlayStation textures live in a 1024x512 16-bit VRAM image. Each texture
 * page that a primitive uses is converted once into a 256x256 GX texture
 * (8-bit palette indices, or RGB5A3 for 15-bit pages) and cached until a VRAM
 * write touches it. The CLUT is loaded as a GX palette (TLUT) per primitive
 * state change. Semi-transparency uses GX blending; the per-texel
 * "semi-transparent" bit of the PlayStation is carried in the palette alpha.
 *
 * Vertex coordinates are whole pixels with w = 1, so textures are mapped
 * without perspective correction, like the original hardware.
 *
 * Written from the public GX documentation in libogc. Contains no Sony code.
 */

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/conf.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include "gpu_gx.h"

extern "C" {
void *wii_get_rmode(void);                    /* wii_boot.cpp */
void *wii_get_xfb(int *width, int *height);   /* wii_boot.cpp */
}

enum { VRAM_W = 1024, VRAM_H = 512 };
enum { FIFO_SIZE = 256 * 1024 };
enum { PAL_POOL = 768 };                      /* palettes per frame */

static const unsigned short *s_vram;
static GXRModeObj *s_rm;
static void       *s_fb[2];
static int         s_cur;
static bool        s_ready;

static int s_scrW = 320, s_scrH = 240;        /* PlayStation screen size */
static int s_clip[4] = { 0, 0, 319, 239 };
static unsigned int s_frame;

/* ---------------------------------------------------------------------- */
/* Texture cache                                                          */
/* ---------------------------------------------------------------------- */

struct TexEntry
{
    void        *data;
    bool         valid;
    unsigned int lastFrame;
};

/* [page row][page column][depth 0..2][semi mode: 0 none, 1..4 = mode + 1] */
static TexEntry s_tex[2][16][3][5];

static unsigned short *s_palPool;
static int             s_palNext;
static unsigned short *s_blitBuf;
static void           *s_frameBuf;          /* native-size copy of the finished frame */
static void           *s_midBuf;            /* the same frame after horizontal scaling */

static TexEntry *s_boundEnt;
static int       s_boundClutX = -1, s_boundClutY = -1, s_boundPalKey = -1;
static unsigned int s_palEpoch, s_boundPalEpoch;
static bool      s_forceBind = true;

static unsigned short encodeTexel(unsigned short c, bool semi, int abr)
{
    if (c == 0)
        return 0;                              /* fully transparent */
    int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    if (semi && (c & 0x8000))
    {
        static const unsigned char alpha[4] = { 4, 7, 7, 2 };
        return (unsigned short)((alpha[abr & 3] << 12) | ((r >> 1) << 8) |
                                ((g >> 1) << 4) | (b >> 1));
    }
    return (unsigned short)(0x8000 | (r << 10) | (g << 5) | b);
}

/* Converts a 4- or 8-bit page into a 256x256 CI8 texture (8x4 texel tiles). */
static void buildCI8(unsigned char *dst, int baseX, int baseY, int depth)
{
    for (int ty = 0; ty < 64; ty++)
        for (int tx = 0; tx < 32; tx++)
        {
            unsigned char *tile = dst + (ty * 32 + tx) * 32;
            for (int r = 0; r < 4; r++)
            {
                const unsigned short *row = &s_vram[((baseY + ty * 4 + r) & (VRAM_H - 1)) * VRAM_W];
                for (int c = 0; c < 8; c++)
                {
                    int x = tx * 8 + c;
                    int idx;
                    if (depth == 0)
                        idx = (row[(baseX + (x >> 2)) & (VRAM_W - 1)] >> ((x & 3) * 4)) & 15;
                    else
                        idx = (row[(baseX + (x >> 1)) & (VRAM_W - 1)] >> ((x & 1) * 8)) & 255;
                    tile[r * 8 + c] = (unsigned char)idx;
                }
            }
        }
}

/* Converts a 15-bit page into a 256x256 RGB5A3 texture (4x4 texel tiles). */
static void buildRGB(unsigned short *dst, int baseX, int baseY, bool semi, int abr)
{
    for (int ty = 0; ty < 64; ty++)
        for (int tx = 0; tx < 64; tx++)
        {
            unsigned short *tile = dst + (ty * 64 + tx) * 16;
            for (int r = 0; r < 4; r++)
            {
                const unsigned short *row = &s_vram[((baseY + ty * 4 + r) & (VRAM_H - 1)) * VRAM_W];
                for (int c = 0; c < 4; c++)
                    tile[r * 4 + c] = encodeTexel(row[(baseX + tx * 4 + c) & (VRAM_W - 1)], semi, abr);
            }
        }
}

void gx_vram_dirty(int x, int y, int w, int h)
{
    if (!s_ready) return;
    s_palEpoch++;
    for (int py = 0; py < 2; py++)
        for (int px = 0; px < 16; px++)
            for (int d = 0; d < 3; d++)
            {
                int x0 = px * 64, x1 = x0 + (64 << d);
                int y0 = py * 256, y1 = y0 + 256;
                if (x + w <= x0 || x >= x1 || y + h <= y0 || y >= y1)
                    continue;
                for (int k = 0; k < 5; k++)
                    s_tex[py][px][d][k].valid = false;
            }
}

/* ---------------------------------------------------------------------- */
/* Draw state                                                             */
/* ---------------------------------------------------------------------- */

static int  s_modeKey = -1;          /* textured | raw | blend selection */
static GXTexObj  s_texObj;
static GXTlutObj s_tlutObj;

static void applyMode(bool textured, bool raw, int blend)
{
    int key = (textured ? 1 : 0) | (raw ? 2 : 0) | ((blend + 1) << 2);
    if (key == s_modeKey) return;
    s_modeKey = key;

    if (!textured)
    {
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
        GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
        GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    }
    else
    {
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        if (raw)
        {
            GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
            GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
        }
        else
        {
            /* Texel * vertex color * 2: a vertex value of 128 leaves the texel as it is. */
            GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_RASC, GX_CC_ZERO);
            GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_TRUE, GX_TEVPREV);
            GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
        }
        GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GX_SetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_ALWAYS, 0);
    }

    switch (blend)
    {
        case 0:  GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR); break;
        case 1:  GX_SetBlendMode(GX_BM_BLEND, GX_BL_ONE, GX_BL_ONE, GX_LO_CLEAR); break;
        case 2:  GX_SetBlendMode(GX_BM_SUBTRACT, GX_BL_ONE, GX_BL_ONE, GX_LO_CLEAR); break;
        case 3:  GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_CLEAR); break;
        default: GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR); break;
    }
}

static void bindTexture(unsigned int tpage, int clutX, int clutY, bool semi, int abr)
{
    int px = (int)(tpage & 15), py = (int)((tpage >> 4) & 1);
    int depth = (int)((tpage >> 7) & 3);
    if (depth > 2) depth = 2;
    int semiKey = semi ? abr + 1 : 0;
    int texKey = (depth == 2) ? semiKey : 0;

    TexEntry *e = &s_tex[py][px][depth][texKey];
    if (!e->valid)
    {
        size_t size = depth == 2 ? 256 * 256 * 2 : 256 * 256;
        if (!e->data)
            e->data = memalign(32, size);
        else if (e->lastFrame == s_frame)
            GX_DrawDone();                     /* texture was used earlier in this frame */
        if (!e->data) return;
        if (depth == 2)
            buildRGB((unsigned short *)e->data, px * 64, py * 256, semi, abr);
        else
            buildCI8((unsigned char *)e->data, px * 64, py * 256, depth);
        DCFlushRange(e->data, size);
        GX_InvalidateTexAll();
        e->valid = true;
        s_forceBind = true;
    }
    e->lastFrame = s_frame;

    if (!s_forceBind && e == s_boundEnt && clutX == s_boundClutX && clutY == s_boundClutY &&
        semiKey == s_boundPalKey && s_palEpoch == s_boundPalEpoch)
        return;

    if (depth < 2)
    {
        if (s_palNext >= PAL_POOL)
        {
            GX_DrawDone();
            s_palNext = 0;
        }
        unsigned short *pal = s_palPool + s_palNext * 256;
        s_palNext++;
        const unsigned short *src = &s_vram[(clutY & (VRAM_H - 1)) * VRAM_W];
        int n = depth == 0 ? 16 : 256;
        for (int i = 0; i < n; i++)
            pal[i] = encodeTexel(src[(clutX + i) & (VRAM_W - 1)], semi, abr);
        for (int i = n; i < 256; i++)
            pal[i] = 0;
        DCFlushRange(pal, 512);
        GX_InitTlutObj(&s_tlutObj, pal, GX_TL_RGB5A3, 256);
        GX_LoadTlut(&s_tlutObj, GX_BIGTLUT0);
        GX_InitTexObjCI(&s_texObj, e->data, 256, 256, GX_TF_CI8, GX_REPEAT, GX_REPEAT,
                        GX_FALSE, GX_BIGTLUT0);
    }
    else
    {
        GX_InitTexObj(&s_texObj, e->data, 256, 256, GX_TF_RGB5A3, GX_REPEAT, GX_REPEAT, GX_FALSE);
    }
    GX_InitTexObjFilterMode(&s_texObj, GX_NEAR, GX_NEAR);
    GX_LoadTexObj(&s_texObj, GX_TEXMAP0);

    s_boundEnt = e;
    s_boundClutX = clutX;
    s_boundClutY = clutY;
    s_boundPalKey = semiKey;
    s_boundPalEpoch = s_palEpoch;
    s_forceBind = false;
}

static inline int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

static inline void vertex(float x, float y, int r, int g, int b, int a, float u, float v)
{
    GX_Position2f32(x, y);
    GX_Color4u8((u8)clamp255(r), (u8)clamp255(g), (u8)clamp255(b), (u8)a);
    GX_TexCoord2f32(u, v);
}

/* Texture coordinate for output pixel x when src texels are stretched over dst
 * pixels. Each texel stays solid and only the boundary between two texels is
 * blended, so pixel art stays sharp at scales that are not whole numbers. When
 * shrinking this is ordinary linear filtering. */
static float sharpCoord(int x, int dst, int src)
{
    const float pos = ((float)x + 0.5f) * (float)src / (float)dst - 0.5f;
    int texel = (int)pos;
    if (pos < (float)texel) texel--;
    const float zoom = dst > src ? (float)dst / (float)src : 1.0f;
    float blend = (pos - (float)texel - 0.5f) * zoom + 0.5f;
    if (blend < 0.0f) blend = 0.0f;
    if (blend > 1.0f) blend = 1.0f;
    return ((float)texel + 0.5f + blend) / (float)src;
}

static void loadFrameTexture(void *data, int w, int h)
{
    GX_InitTexObj(&s_texObj, data, (u16)w, (u16)h, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjFilterMode(&s_texObj, GX_LINEAR, GX_LINEAR);
    GX_LoadTexObj(&s_texObj, GX_TEXMAP0);
}

/* ---------------------------------------------------------------------- */
/* Public functions                                                       */
/* ---------------------------------------------------------------------- */

void gx_set_screen(int w, int h)
{
    if (!s_ready || w <= 0 || h <= 0) return;
    if (w == s_scrW && h == s_scrH) return;
    s_scrW = w;
    s_scrH = h;

    Mtx44 proj;
    guOrtho(proj, 0, (f32)h, 0, (f32)w, -1, 1);
    GX_LoadProjectionMtx(proj, GX_ORTHOGRAPHIC);
    GX_SetViewport(0, 0, (f32)w, (f32)h, 0, 1);
    s_clip[0] = s_clip[1] = s_clip[2] = s_clip[3] = -9999;   /* scissor scale changed */
}

void gx_set_clip(int x0, int y0, int x1, int y1)
{
    if (!s_ready) return;
    if (x0 == s_clip[0] && y0 == s_clip[1] && x1 == s_clip[2] && y1 == s_clip[3]) return;
    s_clip[0] = x0; s_clip[1] = y0; s_clip[2] = x1; s_clip[3] = y1;

    int sx0 = x0, sy0 = y0;
    int sx1 = x1 + 1, sy1 = y1 + 1;
    if (sx0 < 0) sx0 = 0;
    if (sy0 < 0) sy0 = 0;
    if (sx1 > s_scrW) sx1 = s_scrW;
    if (sy1 > s_scrH) sy1 = s_scrH;
    if (sx1 <= sx0 || sy1 <= sy0) { sx0 = sy0 = 0; sx1 = sy1 = 1; }
    GX_SetScissor((u32)sx0, (u32)sy0, (u32)(sx1 - sx0), (u32)(sy1 - sy0));
}

void gx_poly(const GxVtx *v, int n, int textured, int semi, int raw, int abr,
             unsigned int tpage, int clutX, int clutY)
{
    if (!s_ready) return;

    int blend = semi ? (abr & 3) : -1;
    applyMode(textured != 0, raw != 0, blend);
    if (textured)
        bindTexture(tpage, clutX, clutY, semi != 0, abr & 3);

    int a = 255;
    if (!textured && semi)
        a = (abr & 3) == 0 ? 128 : ((abr & 3) == 3 ? 64 : 255);

    GX_Begin(n == 4 ? GX_TRIANGLESTRIP : GX_TRIANGLES, GX_VTXFMT0, n);
    for (int i = 0; i < n; i++)
        vertex((f32)v[i].x, (f32)v[i].y, v[i].r, v[i].g, v[i].b, a,
               v[i].u * (1.0f / 256.0f), v[i].v * (1.0f / 256.0f));
    GX_End();
}

void gx_line(int x0, int y0, int r0, int g0, int b0,
             int x1, int y1, int r1, int g1, int b1, int semi, int abr)
{
    if (!s_ready) return;
    applyMode(false, false, semi ? (abr & 3) : -1);
    int a = 255;
    if (semi)
        a = (abr & 3) == 0 ? 128 : ((abr & 3) == 3 ? 64 : 255);
    GX_SetLineWidth(6, GX_TO_ZERO);
    GX_Begin(GX_LINES, GX_VTXFMT0, 2);
    vertex(x0 + 0.5f, y0 + 0.5f, r0, g0, b0, a, 0, 0);
    vertex(x1 + 0.5f, y1 + 0.5f, r1, g1, b1, a, 0, 0);
    GX_End();
}

void gx_flat_rect(int x, int y, int w, int h, int r, int g, int b)
{
    if (!s_ready) return;
    applyMode(false, false, -1);
    GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, 4);
    vertex((f32)x, (f32)y, r, g, b, 255, 0, 0);
    vertex((f32)(x + w), (f32)y, r, g, b, 255, 0, 0);
    vertex((f32)x, (f32)(y + h), r, g, b, 255, 0, 0);
    vertex((f32)(x + w), (f32)(y + h), r, g, b, 255, 0, 0);
    GX_End();
}

void gx_blit(int vx, int vy, int w, int h, int sx, int sy)
{
    if (!s_ready || w <= 0 || h <= 0) return;
    if (w > VRAM_W) w = VRAM_W;
    if (h > VRAM_H) h = VRAM_H;
    int w4 = (w + 3) & ~3, h4 = (h + 3) & ~3;

    GX_DrawDone();                             /* the buffer is reused */
    for (int ty = 0; ty < h4 / 4; ty++)
        for (int tx = 0; tx < w4 / 4; tx++)
        {
            unsigned short *tile = s_blitBuf + (ty * (w4 / 4) + tx) * 16;
            for (int r = 0; r < 4; r++)
                for (int c = 0; c < 4; c++)
                {
                    int x = vx + tx * 4 + c, y = vy + ty * 4 + r;
                    unsigned short p = (x < VRAM_W && y < VRAM_H) ? s_vram[y * VRAM_W + x] : 0;
                    tile[r * 4 + c] = (unsigned short)(0x8000 | ((p & 31) << 10) |
                                                       (p & 0x3e0) | ((p >> 10) & 31));
                }
        }
    DCFlushRange(s_blitBuf, (u32)(w4 * h4 * 2));
    GX_InvalidateTexAll();

    GX_InitTexObj(&s_texObj, s_blitBuf, (u16)w4, (u16)h4, GX_TF_RGB5A3, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjFilterMode(&s_texObj, GX_NEAR, GX_NEAR);
    GX_LoadTexObj(&s_texObj, GX_TEXMAP0);
    s_forceBind = true;

    applyMode(true, true, -1);
    float u1 = (float)w / (float)w4, v1 = (float)h / (float)h4;
    GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, 4);
    vertex((f32)sx, (f32)sy, 255, 255, 255, 255, 0, 0);
    vertex((f32)(sx + w), (f32)sy, 255, 255, 255, 255, u1, 0);
    vertex((f32)sx, (f32)(sy + h), 255, 255, 255, 255, 0, v1);
    vertex((f32)(sx + w), (f32)(sy + h), 255, 255, 255, 255, u1, v1);
    GX_End();
}

void gx_video_frame(const unsigned short *tiled, int w, int h)
{
    if (!s_ready || w <= 0 || h <= 0) return;
    GX_DrawDone();
    DCFlushRange((void *)tiled, (u32)(w * h * 2));
    GX_InvalidateTexAll();
    GX_InitTexObj(&s_texObj, (void *)tiled, (u16)w, (u16)h, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjFilterMode(&s_texObj, GX_LINEAR, GX_LINEAR);
    GX_LoadTexObj(&s_texObj, GX_TEXMAP0);
    s_forceBind = true;

    applyMode(true, true, -1);
    GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, 4);
    vertex(0, 0, 255, 255, 255, 255, 0, 0);
    vertex((f32)s_scrW, 0, 255, 255, 255, 255, 1, 0);
    vertex(0, (f32)s_scrH, 255, 255, 255, 255, 0, 1);
    vertex((f32)s_scrW, (f32)s_scrH, 255, 255, 255, 255, 1, 1);
    GX_End();
}

static void logFps(void)
{
    static u64 last;
    static unsigned int count;
    if (++count < 180) return;
    u64 now = gettime();
    if (last)
    {
        float secs = (float)ticks_to_millisecs(now - last) / 1000.0f;
        FILE *f = fopen("sd:/supersponge/FPS.TXT", "a");
        if (f)
        {
            fprintf(f, "%.1f fps\n", (double)(count / secs));
            fclose(f);
        }
    }
    last = now;
    count = 0;
}

void gx_present(int dispOn)
{
    if (!s_ready) return;

    if (!dispOn)
    {
        gx_set_clip(0, 0, s_scrW - 1, s_scrH - 1);
        gx_flat_rect(0, 0, s_scrW, s_scrH, 0, 0, 0);
    }

    GX_SetColorUpdate(GX_TRUE);

    /* The frame was drawn at the game's own resolution. Copy it out and scale it once
     * to the output size with sharpCoord(), which keeps the pixel art crisp even
     * though 512 and 256 do not divide evenly into the output. */
    const int fw = (int)s_rm->fbWidth, fh = (int)s_rm->efbHeight;
    GX_SetTexCopySrc(0, 0, (u16)s_scrW, (u16)s_scrH);
    GX_SetTexCopyDst((u16)s_scrW, (u16)s_scrH, GX_TF_RGBA8, GX_FALSE);
    GX_CopyTex(s_frameBuf, GX_FALSE);
    GX_PixModeSync();
    GX_InvalidateTexAll();

    GX_SetViewport(0, 0, (f32)fw, (f32)fh, 0, 1);
    GX_SetScissor(0, 0, (u32)fw, (u32)fh);
    Mtx44 proj;
    guOrtho(proj, 0, (f32)fh, 0, (f32)fw, -1, 1);
    GX_LoadProjectionMtx(proj, GX_ORTHOGRAPHIC);
    /* The game is a 4:3 picture. On a 16:9 console setting the video chip stretches the
     * 640-wide buffer across the wide screen, so draw the picture 480 wide in the middle
     * and black out the sides; it then comes out 4:3 again. */
    f32 dx = 0, dw = (f32)fw;
    if (CONF_GetAspectRatio() == CONF_ASPECT_16_9)
    {
        dw = (f32)(fw * 3 / 4);
        dx = (f32)((fw - (int)dw) / 2);
    }

    /* Scale in two passes, one axis at a time: first widen (or narrow) each
     * column into s_midBuf, then stretch the rows onto the screen. */
    const int outW = (int)dw;
    applyMode(true, true, -1);
    loadFrameTexture(s_frameBuf, s_scrW, s_scrH);
    GX_Begin(GX_QUADS, GX_VTXFMT0, (u16)(outW * 4));
    for (int x = 0; x < outW; x++)
    {
        const float u = sharpCoord(x, outW, s_scrW);
        vertex((f32)x, 0, 255, 255, 255, 255, u, 0);
        vertex((f32)(x + 1), 0, 255, 255, 255, 255, u, 0);
        vertex((f32)(x + 1), (f32)s_scrH, 255, 255, 255, 255, u, 1);
        vertex((f32)x, (f32)s_scrH, 255, 255, 255, 255, u, 1);
    }
    GX_End();
    GX_SetTexCopySrc(0, 0, (u16)outW, (u16)s_scrH);
    GX_SetTexCopyDst((u16)outW, (u16)s_scrH, GX_TF_RGBA8, GX_FALSE);
    GX_CopyTex(s_midBuf, GX_FALSE);
    GX_PixModeSync();
    GX_InvalidateTexAll();

    if (outW < fw)
    {
        applyMode(false, false, -1);
        GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, 4);
        vertex(0, 0, 0, 0, 0, 255, 0, 0);
        vertex(dx, 0, 0, 0, 0, 255, 0, 0);
        vertex(0, (f32)fh, 0, 0, 0, 255, 0, 0);
        vertex(dx, (f32)fh, 0, 0, 0, 255, 0, 0);
        GX_End();
        GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, 4);
        vertex(dx + dw, 0, 0, 0, 0, 255, 0, 0);
        vertex((f32)fw, 0, 0, 0, 0, 255, 0, 0);
        vertex(dx + dw, (f32)fh, 0, 0, 0, 255, 0, 0);
        vertex((f32)fw, (f32)fh, 0, 0, 0, 255, 0, 0);
        GX_End();
    }

    applyMode(true, true, -1);
    loadFrameTexture(s_midBuf, outW, s_scrH);
    GX_Begin(GX_QUADS, GX_VTXFMT0, (u16)(fh * 4));
    for (int y = 0; y < fh; y++)
    {
        const float v = sharpCoord(y, fh, s_scrH);
        vertex(dx, (f32)y, 255, 255, 255, 255, 0, v);
        vertex(dx + dw, (f32)y, 255, 255, 255, 255, 1, v);
        vertex(dx + dw, (f32)(y + 1), 255, 255, 255, 255, 1, v);
        vertex(dx, (f32)(y + 1), 255, 255, 255, 255, 0, v);
    }
    GX_End();

    GX_CopyDisp(s_fb[s_cur], GX_FALSE);
    GX_DrawDone();

    /* back to native-size drawing for the next frame */
    GX_SetViewport(0, 0, (f32)s_scrW, (f32)s_scrH, 0, 1);
    guOrtho(proj, 0, (f32)s_scrH, 0, (f32)s_scrW, -1, 1);
    GX_LoadProjectionMtx(proj, GX_ORTHOGRAPHIC);
    s_clip[0] = s_clip[1] = s_clip[2] = s_clip[3] = -9999;
    gx_set_clip(0, 0, s_scrW - 1, s_scrH - 1);

    VIDEO_SetNextFramebuffer(s_fb[s_cur]);
    VIDEO_Flush();
    s_cur ^= 1;

    s_frame++;
    s_palNext = 0;
    s_forceBind = true;
    logFps();
}

static void *s_holdBuf;              /* the game frame shown behind a prompt */
static int   s_holdW, s_holdH;       /* its size, which the prompt's may not match */

static void overlayQuad(const void *tex, int texW, int texH, int light)
{
    loadFrameTexture((void *)tex, texW, texH);
    GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, 4);
    vertex(0, 0, light, light, light, 255, 0, 0);
    vertex((f32)s_scrW, 0, light, light, light, 255, 1, 0);
    vertex(0, (f32)s_scrH, light, light, light, 255, 0, 1);
    vertex((f32)s_scrW, (f32)s_scrH, light, light, light, 255, 1, 1);
    GX_End();
}

void gx_hold_frame(void)
{
    if (!s_ready) return;
    const u32 size = (u32)(s_scrW * s_scrH * 4);
    if (!s_holdBuf) s_holdBuf = memalign(32, 1024 * 512 * 4);
    if (!s_holdBuf) return;
    DCInvalidateRange(s_frameBuf, size);
    memcpy(s_holdBuf, s_frameBuf, size);
    DCFlushRange(s_holdBuf, size);
    s_holdW = s_scrW;
    s_holdH = s_scrH;
}

void gx_overlay(const void *tex, int mode)
{
    if (!s_ready) return;
    gx_set_screen(512, 256);
    gx_set_clip(0, 0, s_scrW - 1, s_scrH - 1);
    GX_SetColorUpdate(GX_TRUE);
    GX_InvalidateTexAll();

    applyMode(false, false, -1);
    gx_flat_rect(0, 0, s_scrW, s_scrH, 0, 0, 0);
    if (mode != 0 && s_holdBuf)
    {
        /* A vertex value of 128 leaves the texel as it is; 58 dims it. */
        applyMode(true, mode == 2, -1);
        overlayQuad(s_holdBuf, s_holdW, s_holdH, mode == 2 ? 255 : 58);
    }
    if (mode != 2 && tex)
    {
        applyMode(true, true, 0);
        overlayQuad(tex, s_scrW, s_scrH, 255);
    }
    gx_present(1);
}

int gx_init(const unsigned short *vram)
{
    if (s_ready) return 1;

    CONF_Init();
    s_rm = (GXRModeObj *)wii_get_rmode();
    int w = 0, h = 0;
    void *fb0 = wii_get_xfb(&w, &h);
    if (!s_rm || !fb0) return 0;
    s_vram = vram;

    s_fb[0] = fb0;
    s_fb[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(s_rm));
    s_cur = 1;

    s_palPool = (unsigned short *)memalign(32, PAL_POOL * 512);
    s_blitBuf = (unsigned short *)memalign(32, VRAM_W * VRAM_H * 2);
    s_frameBuf = memalign(32, 1024 * 512 * 4);
    s_midBuf = memalign(32, 640 * 512 * 4);
    void *fifo = memalign(32, FIFO_SIZE);
    if (!s_fb[1] || !s_palPool || !s_blitBuf || !s_frameBuf || !s_midBuf || !fifo) return 0;
    /* Only the GPU touches these two; drop any stale CPU cache lines once so none
     * are written back over a finished copy later. */
    DCInvalidateRange(s_frameBuf, 1024 * 512 * 4);
    DCInvalidateRange(s_midBuf, 640 * 512 * 4);
    memset(fifo, 0, FIFO_SIZE);

    GX_Init(fifo, FIFO_SIZE);
    GXColor black = { 0, 0, 0, 255 };
    GX_SetCopyClear(black, GX_MAX_Z24);

    GX_SetViewport(0, 0, s_rm->fbWidth, s_rm->efbHeight, 0, 1);
    f32 yscale = GX_GetYScaleFactor(s_rm->efbHeight, s_rm->xfbHeight);
    u32 xfbHeight = GX_SetDispCopyYScale(yscale);
    GX_SetScissor(0, 0, s_rm->fbWidth, s_rm->efbHeight);
    GX_SetDispCopySrc(0, 0, s_rm->fbWidth, s_rm->efbHeight);
    GX_SetDispCopyDst(s_rm->fbWidth, xfbHeight);
    GX_SetCopyFilter(s_rm->aa, s_rm->sample_pattern, GX_FALSE, s_rm->vfilter);
    GX_SetFieldMode(s_rm->field_rendering, (s_rm->viHeight == 2 * s_rm->xfbHeight) ? GX_ENABLE : GX_DISABLE);
    if (s_rm->aa)
        GX_SetPixelFmt(GX_PF_RGB565_Z16, GX_ZC_LINEAR);
    else
        GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetCullMode(GX_CULL_NONE);
    GX_SetDispCopyGamma(GX_GM_1_0);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GX_SetColorUpdate(GX_TRUE);
    GX_SetAlphaUpdate(GX_FALSE);

    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);

    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_VTX, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    GX_SetNumTexGens(1);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GX_SetNumTevStages(1);

    Mtx mv;
    guMtxIdentity(mv);
    GX_LoadPosMtxImm(mv, GX_PNMTX0);
    GX_SetCurrentMtx(GX_PNMTX0);

    s_ready = true;
    s_scrW = s_scrH = 0;                       /* force the projection to be set */
    gx_set_screen(320, 240);
    gx_set_clip(0, 0, 319, 239);
    s_modeKey = -1;
    return 1;
}

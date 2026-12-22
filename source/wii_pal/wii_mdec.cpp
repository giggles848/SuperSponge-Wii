/*
 * wii_mdec.cpp
 *
 * STR movie decoding for the Wii build. The video format is the PlayStation
 * MDEC version 2 bitstream: 16-bit little endian words read most significant
 * bit first, 16x16 macroblocks stored column by column, six 8x8 blocks each
 * in the order Cr, Cb, Y top-left, Y top-right, Y bottom-left, Y bottom-right.
 * The AC code table is the MPEG-1 intra table; values for it, the quantizer
 * matrix and the code lengths were taken from FFmpeg's mpeg12data.c (LGPL 2.1 or
 * later). This file is under the same license; see LICENSE.LGPL-2.1.
 */

#include "wii_mdec.h"
#include <string.h>

/* ---- AC code table (MPEG-1, B.14) ------------------------------------- */

static const uint16_t kCode[113][2] = {
    {0x3,2},{0x4,4},{0x5,5},{0x6,7},{0x26,8},{0x21,8},{0xa,10},{0x1d,12},
    {0x18,12},{0x13,12},{0x10,12},{0x1a,13},{0x19,13},{0x18,13},{0x17,13},{0x1f,14},
    {0x1e,14},{0x1d,14},{0x1c,14},{0x1b,14},{0x1a,14},{0x19,14},{0x18,14},{0x17,14},
    {0x16,14},{0x15,14},{0x14,14},{0x13,14},{0x12,14},{0x11,14},{0x10,14},{0x18,15},
    {0x17,15},{0x16,15},{0x15,15},{0x14,15},{0x13,15},{0x12,15},{0x11,15},{0x10,15},
    {0x3,3},{0x6,6},{0x25,8},{0xc,10},{0x1b,12},{0x16,13},{0x15,13},{0x1f,15},
    {0x1e,15},{0x1d,15},{0x1c,15},{0x1b,15},{0x1a,15},{0x19,15},{0x13,16},{0x12,16},
    {0x11,16},{0x10,16},{0x5,4},{0x4,7},{0xb,10},{0x14,12},{0x14,13},{0x7,5},
    {0x24,8},{0x1c,12},{0x13,13},{0x6,5},{0xf,10},{0x12,12},{0x7,6},{0x9,10},
    {0x12,13},{0x5,6},{0x1e,12},{0x14,16},{0x4,6},{0x15,12},{0x7,7},{0x11,12},
    {0x5,7},{0x11,13},{0x27,8},{0x10,13},{0x23,8},{0x1a,16},{0x22,8},{0x19,16},
    {0x20,8},{0x18,16},{0xe,10},{0x17,16},{0xd,10},{0x16,16},{0x8,10},{0x15,16},
    {0x1f,12},{0x1a,12},{0x19,12},{0x17,12},{0x16,12},{0x1f,13},{0x1e,13},{0x1d,13},
    {0x1c,13},{0x1b,13},{0x1f,16},{0x1e,16},{0x1d,16},{0x1c,16},{0x1b,16},
    {0x1,6},   /* escape */
    {0x2,2}    /* end of block */
};

static const uint8_t kRun[111] = {
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,2,2,
    2,2,2,3,3,3,3,4,4,4,5,5,5,6,6,6,7,7,8,8,
    9,9,10,10,11,11,12,12,13,13,14,14,15,15,16,16,17,18,19,20,
    21,22,23,24,25,26,27,28,29,30,31
};

static const uint8_t kLevel[111] = {
    1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,
    21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
    1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,1,2,
    3,4,5,1,2,3,4,1,2,3,1,2,3,1,2,3,1,2,1,2,
    1,2,1,2,1,2,1,2,1,2,1,2,1,2,1,2,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1
};

static const uint8_t kQuant[64] = {
     2,16,19,22,26,27,29,34,
    16,16,22,24,27,29,34,37,
    19,22,26,27,29,34,34,38,
    22,22,26,27,29,34,37,40,
    22,26,27,29,32,35,40,48,
    26,27,29,32,35,40,48,58,
    26,27,29,34,38,46,56,69,
    27,29,35,38,46,56,69,83
};

static const uint8_t kZigzag[64] = {
     0, 1, 8,16, 9, 2, 3,10,
    17,24,32,25,18,11, 4, 5,
    12,19,26,33,40,48,41,34,
    27,20,13, 6, 7,14,21,28,
    35,42,49,56,57,50,43,36,
    29,22,15,23,30,37,44,51,
    58,59,52,45,38,31,39,46,
    53,60,61,54,47,55,62,63
};

/* Lookup by the next 16 bits: bits 0-7 code length, bits 16-23 run, bits 24-31 level.
 * Length 0 marks an unused pattern; EOB and escape are flagged in bits 8 and 9. */
#define VLC_EOB    0x100u
#define VLC_ESCAPE 0x200u
static uint32_t s_vlc[65536];
static int      s_vlcReady;
static int16_t  s_cos[8][8];       /* [u][x], scaled by 4096 */

static void initTables(void)
{
    if (s_vlcReady) return;
    memset(s_vlc, 0, sizeof(s_vlc));
    for (int i = 0; i < 113; i++)
    {
        int code = kCode[i][0], len = kCode[i][1];
        uint32_t entry;
        if (i == 111)      entry = VLC_ESCAPE | (uint32_t)len;
        else if (i == 112) entry = VLC_EOB | (uint32_t)len;
        else               entry = (uint32_t)len | ((uint32_t)kRun[i] << 16) | ((uint32_t)kLevel[i] << 24);
        int shift = 16 - len;
        int base = code << shift;
        for (int k = 0; k < (1 << shift); k++) s_vlc[base + k] = entry;
    }
    /* cosine matrix: 0.5 * c(u) * cos((2x+1) u pi / 16) */
    static const double c[8][8] = {
        { 0.353553390593, 0.353553390593, 0.353553390593, 0.353553390593, 0.353553390593, 0.353553390593, 0.353553390593, 0.353553390593 },
        { 0.490392640202, 0.415734806151, 0.277785116510, 0.097545161008,-0.097545161008,-0.277785116510,-0.415734806151,-0.490392640202 },
        { 0.461939766256, 0.191341716183,-0.191341716183,-0.461939766256,-0.461939766256,-0.191341716183, 0.191341716183, 0.461939766256 },
        { 0.415734806151,-0.097545161008,-0.490392640202,-0.277785116510, 0.277785116510, 0.490392640202, 0.097545161008,-0.415734806151 },
        { 0.353553390593,-0.353553390593,-0.353553390593, 0.353553390593, 0.353553390593,-0.353553390593,-0.353553390593, 0.353553390593 },
        { 0.277785116510,-0.490392640202, 0.097545161008, 0.415734806151,-0.415734806151,-0.097545161008, 0.490392640202,-0.277785116510 },
        { 0.191341716183,-0.461939766256, 0.461939766256,-0.191341716183,-0.191341716183, 0.461939766256,-0.461939766256, 0.191341716183 },
        { 0.097545161008,-0.277785116510, 0.415734806151,-0.490392640202, 0.490392640202,-0.415734806151, 0.277785116510,-0.097545161008 }
    };
    for (int u = 0; u < 8; u++)
        for (int x = 0; x < 8; x++)
            s_cos[u][x] = (int16_t)(c[u][x] * 4096.0 + (c[u][x] < 0 ? -0.5 : 0.5));
    s_vlcReady = 1;
}

/* ---- bit reader --------------------------------------------------------- */

struct Bits
{
    const uint8_t *p;
    const uint8_t *end;
    uint32_t cache;      /* left aligned */
    int      n;          /* valid bits in cache */
};

static inline void fill(Bits *b)
{
    while (b->n <= 16)
    {
        uint32_t w = 0;
        if (b->p + 1 < b->end) { w = (uint32_t)b->p[0] | ((uint32_t)b->p[1] << 8); b->p += 2; }
        else if (b->p < b->end) { w = b->p[0]; b->p++; }
        b->cache |= w << (16 - b->n);
        b->n += 16;
    }
}
static inline uint32_t peek(Bits *b, int k) { return b->cache >> (32 - k); }
static inline void skip(Bits *b, int k) { b->cache <<= k; b->n -= k; }

/* ---- IDCT --------------------------------------------------------------- */

/* coef is dequantized, in natural order; out gets 64 values (-128..127 range, not clamped). */
static void idct8x8(const int16_t *coef, int nonzeroRows, int *out)
{
    int tmp[64];
    /* columns first: for each column x of coefficients (u index along row) */
    for (int r = 0; r < 8; r++)
    {
        const int16_t *row = coef + r * 8;
        if (r >= nonzeroRows)
        {
            for (int x = 0; x < 8; x++) tmp[r * 8 + x] = 0;
            continue;
        }
        for (int x = 0; x < 8; x++)
        {
            int s = 0;
            for (int u = 0; u < 8; u++) s += row[u] * s_cos[u][x];
            tmp[r * 8 + x] = s >> 12;
        }
    }
    for (int x = 0; x < 8; x++)
        for (int y = 0; y < 8; y++)
        {
            int s = 0;
            for (int v = 0; v < nonzeroRows; v++) s += tmp[v * 8 + x] * s_cos[v][y];
            out[y * 8 + x] = (s + 2048) >> 12;
        }
}

/* Decode one block. Returns 0 on success. */
static int decodeBlock(Bits *b, int qscale, int *out)
{
    int16_t coef[64];
    memset(coef, 0, sizeof(coef));
    fill(b);
    int dc = (int)peek(b, 10);
    skip(b, 10);
    if (dc & 0x200) dc -= 0x400;
    coef[0] = (int16_t)(dc * kQuant[0]);
    int maxRow = 0;
    int k = 0;
    for (;;)
    {
        fill(b);
        uint32_t e = s_vlc[peek(b, 16)];
        int run, level;
        if (e & VLC_EOB) { skip(b, 2); break; }
        if (e & VLC_ESCAPE)
        {
            skip(b, 6);
            fill(b);
            run = (int)peek(b, 6); skip(b, 6);
            level = (int)peek(b, 10); skip(b, 10);
            if (level & 0x200) level -= 0x400;
            if (run == 0 && level == 0) break;
        }
        else
        {
            int len = (int)(e & 0xff);
            if (len == 0) return -1;
            skip(b, len);
            run = (int)((e >> 16) & 0xff);
            level = (int)(e >> 24);
            if (peek(b, 1)) level = -level;
            skip(b, 1);
        }
        k += run + 1;
        if (k > 63) return -1;
        int pos = kZigzag[k];
        int v = (level * kQuant[pos] * qscale + 4) >> 3;
        if (v > 1023) v = 1023;
        if (v < -1024) v = -1024;
        coef[pos] = (int16_t)v;
        if ((pos >> 3) + 1 > maxRow) maxRow = (pos >> 3) + 1;
    }
    if (maxRow == 0)
    {
        int v = (coef[0] + 4) >> 3;
        for (int i = 0; i < 64; i++) out[i] = v;
        return 0;
    }
    idct8x8(coef, maxRow, out);
    return 0;
}

static inline int clamp8(int v) { return v < -128 ? -128 : (v > 127 ? 127 : v); }

int mdec_decode_frame(const uint8_t *bs, int len, int qscale, int width, int height, uint16_t *out)
{
    initTables();
    Bits b;
    b.p = bs; b.end = bs + len; b.cache = 0; b.n = 0;

    int mbw = width / 16, mbh = height / 16;
    int cr[64], cb[64], y[4][64];
    for (int mx = 0; mx < mbw; mx++)
        for (int my = 0; my < mbh; my++)
        {
            if (decodeBlock(&b, qscale, cr)) return -1;
            if (decodeBlock(&b, qscale, cb)) return -1;
            for (int i = 0; i < 4; i++)
                if (decodeBlock(&b, qscale, y[i])) return -1;

            uint16_t *dst = out + (my * 16) * width + mx * 16;
            for (int py = 0; py < 16; py++)
            {
                for (int px = 0; px < 16; px++)
                {
                    int ci = (py >> 1) * 8 + (px >> 1);
                    int rcr = cr[ci], rcb = cb[ci];
                    int yy = y[((py >> 3) << 1) | (px >> 3)][(py & 7) * 8 + (px & 7)];
                    int r = clamp8(yy + ((rcr * 5743) >> 12)) + 128;
                    int g = clamp8(yy - ((rcb * 1409 + rcr * 2926) >> 12)) + 128;
                    int bl = clamp8(yy + ((rcb * 7258) >> 12)) + 128;
                    dst[py * width + px] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (bl >> 3));
                }
            }
        }
    return 0;
}

void mdec_tile565(const uint16_t *src, uint16_t *dst, int width, int height)
{
    for (int ty = 0; ty < height / 4; ty++)
        for (int tx = 0; tx < width / 4; tx++)
        {
            uint16_t *t = dst + (ty * (width / 4) + tx) * 16;
            const uint16_t *s = src + ty * 4 * width + tx * 4;
            for (int r = 0; r < 4; r++)
                for (int c = 0; c < 4; c++) t[r * 4 + c] = s[r * width + c];
        }
}

/* ---- XA ADPCM ----------------------------------------------------------- */

int xa_decode_sector(const uint8_t *sector, XaState *st, int16_t *left, int16_t *right)
{
    static const int f0[4] = { 0, 60, 115, 98 };
    static const int f1[4] = { 0, 0, -52, -55 };
    const uint8_t coding = sector[3];
    if ((coding & 0x15) != 0x01) return 0;     /* stereo, 37.8 kHz, 4 bit only */

    const uint8_t *data = sector + 8;
    int n = 0;
    for (int g = 0; g < 18; g++)
    {
        const uint8_t *grp = data + g * 128;
        for (int blk = 0; blk < 8; blk++)
        {
            int ch = blk & 1;
            int hdr = grp[4 + blk];
            int shift = hdr & 0x0f;
            int filter = (hdr >> 4) & 3;
            if (shift > 12) shift = 9;
            int16_t *dst = (ch ? right : left) + n + (blk >> 1) * 28;
            for (int w = 0; w < 28; w++)
            {
                int byte = grp[16 + w * 4 + (blk >> 1)];
                int nib = (blk & 1) ? (byte >> 4) : (byte & 15);
                int s = (int16_t)(nib << 12) >> shift;
                int v = s + ((st->old[ch] * f0[filter] + st->older[ch] * f1[filter] + 32) >> 6);
                if (v > 32767) v = 32767;
                if (v < -32768) v = -32768;
                st->older[ch] = st->old[ch];
                st->old[ch] = v;
                dst[w] = (int16_t)v;
            }
        }
        n += 4 * 28;
    }
    return n;
}

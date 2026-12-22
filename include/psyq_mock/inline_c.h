/*
 * psyq_mock/inline_c.h
 *
 * The gte_* load, store and command macros. On the PlayStation each of
 * these was a single GTE instruction. Here they operate on the software
 * register file declared in libgte.h (psyq_gte).
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code.
 *
 * Status
 *   Implemented:  all load and store macros, gte_nclip, gte_sqr0, gte_rtps,
 *                 gte_rtpt, gte_rt, gte_rtir.
 *
 * Conventions
 *   - Macros that take a pointer read or write the structure field by
 *     field, so they behave the same on little- and big-endian targets.
 *   - Macros that take a plain word (gte_ldsxy0 and friends) treat it as a
 *     raw memory image of a DVECTOR, which is how the game builds those
 *     words (by copying 32 bits out of a DVECTOR array). The image is
 *     decoded through a DVECTOR, so byte order does not matter.
 */
#ifndef PSYQ_MOCK_INLINE_C_H
#define PSYQ_MOCK_INLINE_C_H

#include <string.h>
#include <libgte.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------- */
/* Helpers                                                                */
/* ---------------------------------------------------------------------- */

/* Values written to IR1..IR3 are clamped to 16 bits by the hardware. */
static inline int psyq_sat16(long v)
{
    return v > 32767 ? 32767 : (v < -32768 ? -32768 : (int)v);
}

static inline int psyq_lo16(int v)
{
    return (short)v;
}

static inline int psyq_hi16(int v)
{
    return (short)((unsigned int)v >> 16);
}

/* Pack two signed 16-bit values the way the GTE stores them. */
static inline int psyq_pack_xy(int x, int y)
{
    return (int)(((unsigned int)(unsigned short)y << 16) |
                  (unsigned int)(unsigned short)x);
}

/* Read a DVECTOR image from memory into packed register form. */
static inline int psyq_xy_from_mem(const void *src)
{
    DVECTOR d;
    memcpy(&d, src, sizeof(d));
    return psyq_pack_xy(d.vx, d.vy);
}

/* Write a packed register value to memory as a DVECTOR. */
static inline void psyq_xy_to_mem(void *dst, int packed)
{
    DVECTOR d;
    d.vx = (short)psyq_lo16(packed);
    d.vy = (short)psyq_hi16(packed);
    memcpy(dst, &d, sizeof(d));
}

static inline void psyq_word_to_mem(void *dst, int v)
{
    memcpy(dst, &v, sizeof(v));
}

/* ---------------------------------------------------------------------- */
/* Load macros                                                            */
/* ---------------------------------------------------------------------- */

/* Vertex registers V0..V2 from SVECTORs. */
static inline void psyq_ldv(int n, const SVECTOR *v)
{
    PSYQ_GTE_DR(2 * n)     = psyq_pack_xy(v->vx, v->vy);
    PSYQ_GTE_DR(2 * n + 1) = v->vz;
}

#define gte_ldv0(r)         psyq_ldv(0, (const SVECTOR *)(r))
#define gte_ldv3(r0, r1, r2)                    \
    do {                                        \
        psyq_ldv(0, (const SVECTOR *)(r0));     \
        psyq_ldv(1, (const SVECTOR *)(r1));     \
        psyq_ldv(2, (const SVECTOR *)(r2));     \
    } while (0)

/* V0 from a VECTOR (low 16 bits of each component). */
static inline void psyq_ldlv0(const VECTOR *v)
{
    PSYQ_GTE_DR(PSYQ_DR_VXY0) = psyq_pack_xy((short)v->vx, (short)v->vy);
    PSYQ_GTE_DR(PSYQ_DR_VZ0)  = (short)v->vz;
}
#define gte_ldlv0(r)        psyq_ldlv0((const VECTOR *)(r))

/* IR1..IR3 from an SVECTOR. */
static inline void psyq_ldsv(const SVECTOR *v)
{
    PSYQ_GTE_DR(PSYQ_DR_IR1) = v->vx;
    PSYQ_GTE_DR(PSYQ_DR_IR2) = v->vy;
    PSYQ_GTE_DR(PSYQ_DR_IR3) = v->vz;
}
#define gte_ldsv(r)         psyq_ldsv((const SVECTOR *)(r))

/* IR1..IR3 from a VECTOR. The hardware keeps only 16 bits. */
static inline void psyq_ldlvl(const VECTOR *v)
{
    PSYQ_GTE_DR(PSYQ_DR_IR1) = (short)v->vx;
    PSYQ_GTE_DR(PSYQ_DR_IR2) = (short)v->vy;
    PSYQ_GTE_DR(PSYQ_DR_IR3) = (short)v->vz;
}
#define gte_ldlvl(r)        psyq_ldlvl((const VECTOR *)(r))

/* Screen XY FIFO entries, from a raw DVECTOR image. */
static inline void psyq_ldsxy(int n, unsigned int word)
{
    PSYQ_GTE_DR(PSYQ_DR_SXY0 + n) = psyq_xy_from_mem(&word);
}
#define gte_ldsxy0(v)       psyq_ldsxy(0, (unsigned int)(v))
#define gte_ldsxy1(v)       psyq_ldsxy(1, (unsigned int)(v))
#define gte_ldsxy2(v)       psyq_ldsxy(2, (unsigned int)(v))

/* IR0 from a value. */
#define gte_lddp(v)         (PSYQ_GTE_DR(PSYQ_DR_IR0) = (short)(v))

/* IR1..IR3 from the first column of a matrix. */
static inline void psyq_ldclmv(const MATRIX *m)
{
    PSYQ_GTE_DR(PSYQ_DR_IR1) = m->m[0][0];
    PSYQ_GTE_DR(PSYQ_DR_IR2) = m->m[1][0];
    PSYQ_GTE_DR(PSYQ_DR_IR3) = m->m[2][0];
}
#define gte_ldclmv(r)       psyq_ldclmv((const MATRIX *)(r))

/* ---------------------------------------------------------------------- */
/* Store macros                                                           */
/* ---------------------------------------------------------------------- */

/* Screen XY FIFO, written as DVECTORs. gte_stsxy stores the newest entry. */
#define gte_stsxy(r)        psyq_xy_to_mem((r), PSYQ_GTE_DR(PSYQ_DR_SXY2))
#define gte_stsxy3(r0, r1, r2)                                      \
    do {                                                            \
        psyq_xy_to_mem((r0), PSYQ_GTE_DR(PSYQ_DR_SXY0));            \
        psyq_xy_to_mem((r1), PSYQ_GTE_DR(PSYQ_DR_SXY1));            \
        psyq_xy_to_mem((r2), PSYQ_GTE_DR(PSYQ_DR_SXY2));            \
    } while (0)

/* All three entries to consecutive 4-byte slots. */
static inline void psyq_stsxy3c(void *dst)
{
    unsigned char *p = (unsigned char *)dst;
    psyq_xy_to_mem(p,     PSYQ_GTE_DR(PSYQ_DR_SXY0));
    psyq_xy_to_mem(p + 4, PSYQ_GTE_DR(PSYQ_DR_SXY1));
    psyq_xy_to_mem(p + 8, PSYQ_GTE_DR(PSYQ_DR_SXY2));
}
#define gte_stsxy3c(r)      psyq_stsxy3c(r)

/* 32-bit stores of single registers. */
#define gte_stopz(r)        psyq_word_to_mem((r), PSYQ_GTE_DR(PSYQ_DR_MAC0))
#define gte_stdp(r)         psyq_word_to_mem((r), PSYQ_GTE_DR(PSYQ_DR_IR0))
#define gte_stlvnl0(r)      psyq_word_to_mem((r), PSYQ_GTE_DR(PSYQ_DR_MAC1))
#define gte_stlvnl1(r)      psyq_word_to_mem((r), PSYQ_GTE_DR(PSYQ_DR_MAC2))
#define gte_stlvnl2(r)      psyq_word_to_mem((r), PSYQ_GTE_DR(PSYQ_DR_MAC3))

/* IR1..IR3 to a VECTOR. */
static inline void psyq_stlvl(VECTOR *v)
{
    v->vx = PSYQ_GTE_DR(PSYQ_DR_IR1);
    v->vy = PSYQ_GTE_DR(PSYQ_DR_IR2);
    v->vz = PSYQ_GTE_DR(PSYQ_DR_IR3);
}
#define gte_stlvl(r)        psyq_stlvl((VECTOR *)(r))

/* MAC1..MAC3 to a VECTOR. */
static inline void psyq_stlvnl(VECTOR *v)
{
    v->vx = PSYQ_GTE_DR(PSYQ_DR_MAC1);
    v->vy = PSYQ_GTE_DR(PSYQ_DR_MAC2);
    v->vz = PSYQ_GTE_DR(PSYQ_DR_MAC3);
}
#define gte_stlvnl(r)       psyq_stlvnl((VECTOR *)(r))

/* IR1..IR3 to the first column of a matrix. */
static inline void psyq_stclmv(MATRIX *m)
{
    m->m[0][0] = (short)PSYQ_GTE_DR(PSYQ_DR_IR1);
    m->m[1][0] = (short)PSYQ_GTE_DR(PSYQ_DR_IR2);
    m->m[2][0] = (short)PSYQ_GTE_DR(PSYQ_DR_IR3);
}
#define gte_stclmv(r)       psyq_stclmv((MATRIX *)(r))

/* ---------------------------------------------------------------------- */
/* Commands                                                               */
/* ---------------------------------------------------------------------- */

/*
 * NCLIP: signed area of the screen-space triangle SXY0, SXY1, SXY2.
 * The sign gives the winding direction, which the game uses for back-face
 * culling. The result lands in MAC0.
 */
static inline void psyq_nclip(void)
{
    long long x0 = psyq_lo16(PSYQ_GTE_DR(PSYQ_DR_SXY0));
    long long y0 = psyq_hi16(PSYQ_GTE_DR(PSYQ_DR_SXY0));
    long long x1 = psyq_lo16(PSYQ_GTE_DR(PSYQ_DR_SXY1));
    long long y1 = psyq_hi16(PSYQ_GTE_DR(PSYQ_DR_SXY1));
    long long x2 = psyq_lo16(PSYQ_GTE_DR(PSYQ_DR_SXY2));
    long long y2 = psyq_hi16(PSYQ_GTE_DR(PSYQ_DR_SXY2));

    PSYQ_GTE_DR(PSYQ_DR_MAC0) =
        (int)(x0 * y1 + x1 * y2 + x2 * y0 - x0 * y2 - x1 * y0 - x2 * y1);
}
#define gte_nclip()         psyq_nclip()
#define gte_nclip_b()       psyq_nclip()

/*
 * SQR (shift 0): square IR1..IR3 into MAC1..MAC3, then saturate back into
 * IR1..IR3. The game uses this to get squared vector lengths.
 */
static inline void psyq_sqr0(void)
{
    int i;
    for (i = 0; i < 3; i++) {
        int ir  = psyq_lo16(PSYQ_GTE_DR(PSYQ_DR_IR1 + i));
        int sq  = ir * ir;
        PSYQ_GTE_DR(PSYQ_DR_MAC1 + i) = sq;
        PSYQ_GTE_DR(PSYQ_DR_IR1 + i)  = (sq > 0x7fff) ? 0x7fff : sq;
    }
}
#define gte_sqr0()          psyq_sqr0()

/*
 * Rotate/translate/perspective commands. All of them use the settings the
 * game relies on: result shifted right by 12 (sf = 1) and IR clamped to
 * the signed 16-bit range (lm = 0).
 */
static inline long long psyq_rot_row(int row, int x, int y, int z, int withTrans)
{
    short r0, r1, r2;
    /* The matrix is packed two entries per register in row-major order. */
    int idx = row * 3;
    {
        int w0 = PSYQ_GTE_CR((idx + 0) / 2), w1 = PSYQ_GTE_CR((idx + 1) / 2), w2 = PSYQ_GTE_CR((idx + 2) / 2);
        r0 = (short)(((idx + 0) & 1) ? psyq_hi16(w0) : psyq_lo16(w0));
        r1 = (short)(((idx + 1) & 1) ? psyq_hi16(w1) : psyq_lo16(w1));
        r2 = (short)(((idx + 2) & 1) ? psyq_hi16(w2) : psyq_lo16(w2));
    }
    long long acc = (long long)r0 * x + (long long)r1 * y + (long long)r2 * z;
    if (withTrans)
        acc += (long long)PSYQ_GTE_CR(PSYQ_CR_TRX + row) * 0x1000;
    return acc;
}

static inline void psyq_set_mac_ir(long long a1, long long a2, long long a3)
{
    int m1 = (int)(a1 >> 12), m2 = (int)(a2 >> 12), m3 = (int)(a3 >> 12);
    PSYQ_GTE_DR(PSYQ_DR_MAC1) = m1;
    PSYQ_GTE_DR(PSYQ_DR_MAC2) = m2;
    PSYQ_GTE_DR(PSYQ_DR_MAC3) = m3;
    PSYQ_GTE_DR(PSYQ_DR_IR1) = psyq_sat16(m1);
    PSYQ_GTE_DR(PSYQ_DR_IR2) = psyq_sat16(m2);
    PSYQ_GTE_DR(PSYQ_DR_IR3) = psyq_sat16(m3);
}

static inline void psyq_rtp_one(int n, int isLast)
{
    int xy = PSYQ_GTE_DR(2 * n), z = psyq_lo16(PSYQ_GTE_DR(2 * n + 1));
    int x = psyq_lo16(xy), y = psyq_hi16(xy);
    long long a1 = psyq_rot_row(0, x, y, z, 1);
    long long a2 = psyq_rot_row(1, x, y, z, 1);
    long long a3 = psyq_rot_row(2, x, y, z, 1);
    int m3;
    int sz, h, ir1, ir2, sx, sy;
    unsigned long long q;

    psyq_set_mac_ir(a1, a2, a3);
    m3 = (int)(a3 >> 12);
    sz = m3 < 0 ? 0 : (m3 > 65535 ? 65535 : m3);

    PSYQ_GTE_DR(PSYQ_DR_SZ0) = PSYQ_GTE_DR(PSYQ_DR_SZ1);
    PSYQ_GTE_DR(PSYQ_DR_SZ1) = PSYQ_GTE_DR(PSYQ_DR_SZ2);
    PSYQ_GTE_DR(PSYQ_DR_SZ2) = PSYQ_GTE_DR(PSYQ_DR_SZ3);
    PSYQ_GTE_DR(PSYQ_DR_SZ3) = sz;

    h = (unsigned short)PSYQ_GTE_CR(PSYQ_CR_H);
    if (sz == 0 || (unsigned int)sz * 2 <= (unsigned int)h) {
        q = 0x1ffff;
    } else {
        q = (((unsigned long long)h * 0x20000ULL / (unsigned int)sz) + 1) / 2;
        if (q > 0x1ffff) q = 0x1ffff;
    }
    ir1 = psyq_lo16(PSYQ_GTE_DR(PSYQ_DR_IR1));
    ir2 = psyq_lo16(PSYQ_GTE_DR(PSYQ_DR_IR2));
    {
        long long px = ((long long)q * ir1 + (long long)PSYQ_GTE_CR(PSYQ_CR_OFX)) >> 16;
        long long py = ((long long)q * ir2 + (long long)PSYQ_GTE_CR(PSYQ_CR_OFY)) >> 16;
        sx = px < -0x400 ? -0x400 : (px > 0x3ff ? 0x3ff : (int)px);
        sy = py < -0x400 ? -0x400 : (py > 0x3ff ? 0x3ff : (int)py);
    }
    PSYQ_GTE_DR(PSYQ_DR_SXY0) = PSYQ_GTE_DR(PSYQ_DR_SXY1);
    PSYQ_GTE_DR(PSYQ_DR_SXY1) = PSYQ_GTE_DR(PSYQ_DR_SXY2);
    PSYQ_GTE_DR(PSYQ_DR_SXY2) = psyq_pack_xy(sx, sy);

    if (isLast) {
        long long m0 = (long long)q * psyq_lo16(PSYQ_GTE_CR(PSYQ_CR_DQA)) + PSYQ_GTE_CR(PSYQ_CR_DQB);
        long long i0 = m0 >> 12;
        PSYQ_GTE_DR(PSYQ_DR_MAC0) = (int)m0;
        PSYQ_GTE_DR(PSYQ_DR_IR0) = i0 < 0 ? 0 : (i0 > 4096 ? 4096 : (int)i0);
    }
}

static inline void psyq_rtps(void)
{
    psyq_rtp_one(0, 1);
}

static inline void psyq_rtpt(void)
{
    psyq_rtp_one(0, 0);
    psyq_rtp_one(1, 0);
    psyq_rtp_one(2, 1);
}

/* Rotate + translate V0, no projection. */
static inline void psyq_rt(void)
{
    int xy = PSYQ_GTE_DR(PSYQ_DR_VXY0), z = psyq_lo16(PSYQ_GTE_DR(PSYQ_DR_VZ0));
    int x = psyq_lo16(xy), y = psyq_hi16(xy);
    psyq_set_mac_ir(psyq_rot_row(0, x, y, z, 1),
                    psyq_rot_row(1, x, y, z, 1),
                    psyq_rot_row(2, x, y, z, 1));
}

/* Rotate the IR vector, no translation. */
static inline void psyq_rtir(void)
{
    int x = psyq_lo16(PSYQ_GTE_DR(PSYQ_DR_IR1));
    int y = psyq_lo16(PSYQ_GTE_DR(PSYQ_DR_IR2));
    int z = psyq_lo16(PSYQ_GTE_DR(PSYQ_DR_IR3));
    psyq_set_mac_ir(psyq_rot_row(0, x, y, z, 0),
                    psyq_rot_row(1, x, y, z, 0),
                    psyq_rot_row(2, x, y, z, 0));
}

#define gte_rtps()          psyq_rtps()     /* rotate+translate+perspective, V0  */
#define gte_rtpt()          psyq_rtpt()     /* same, V0..V2                      */
#define gte_rtpt_b()        psyq_rtpt()
#define gte_rt()            psyq_rt()       /* rotate+translate, V0 -> MAC       */
#define gte_rtir()          psyq_rtir()     /* rotate IR vector                  */

#ifdef __cplusplus
}
#endif

#endif /* PSYQ_MOCK_INLINE_C_H */

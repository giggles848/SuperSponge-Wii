/*
 * psyq_mock/libgte.h
 *
 * Geometry types and prototypes for the PlayStation GTE (geometry
 * transformation engine) library, plus the register file used to emulate
 * the GTE in software.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code.
 *
 * The functions declared here are implemented in source/wii_pal/.
 */
#ifndef PSYQ_MOCK_LIBGTE_H
#define PSYQ_MOCK_LIBGTE_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1.0 in the GTE's 4.12 fixed-point format. Angles use the same scale:
 * 4096 units is a full turn. */
#define ONE 4096

typedef struct SVECTOR { short vx, vy, vz, pad; } SVECTOR;
typedef struct VECTOR { long  vx, vy, vz, pad; } VECTOR;
typedef struct CVECTOR { u_char r, g, b, cd;    } CVECTOR;
typedef struct DVECTOR { short vx, vy;          } DVECTOR;

/*
 * Rotation matrix (4.12 fixed point) plus translation. The translation
 * vector sits at byte offset 20, and the game's helper macros rely on that.
 */
typedef struct MATRIX {
    short m[3][3];
    long  t[3];
} MATRIX;

#if defined(__powerpc__) && !defined(PSYQ_MOCK_NO_SIZE_CHECKS)
typedef char psyq_check_svector_size[(sizeof(SVECTOR) == 8)  ? 1 : -1];
typedef char psyq_check_vector_size [(sizeof(VECTOR)  == 16) ? 1 : -1];
typedef char psyq_check_dvector_size[(sizeof(DVECTOR) == 4)  ? 1 : -1];
typedef char psyq_check_matrix_size [(sizeof(MATRIX)  == 32) ? 1 : -1];
#endif

/* ---------------------------------------------------------------------- */
/* Emulated GTE register file                                             */
/* ---------------------------------------------------------------------- */

/*
 * Register numbers follow the hardware (COP2 data registers 0-31 and
 * control registers 0-31), so code that used to say "mfc2 $12, $9" maps to
 * PSYQ_GTE_DR(9). Values are kept in the same packed form the hardware
 * uses, for example SXY0 is (y << 16) | (x & 0xffff).
 *
 * The single instance, psyq_gte, is defined in source/wii_pal/.
 */
typedef struct PsyqGteRegs {
    int dr[32];   /* data registers    */
    int cr[32];   /* control registers */
} PsyqGteRegs;

extern PsyqGteRegs psyq_gte;

#define PSYQ_GTE_DR(n)  (psyq_gte.dr[(n)])
#define PSYQ_GTE_CR(n)  (psyq_gte.cr[(n)])

/* Data register numbers. */
enum {
    PSYQ_DR_VXY0 = 0,  PSYQ_DR_VZ0  = 1,
    PSYQ_DR_VXY1 = 2,  PSYQ_DR_VZ1  = 3,
    PSYQ_DR_VXY2 = 4,  PSYQ_DR_VZ2  = 5,
    PSYQ_DR_RGBC = 6,  PSYQ_DR_OTZ  = 7,
    PSYQ_DR_IR0  = 8,  PSYQ_DR_IR1  = 9,
    PSYQ_DR_IR2  = 10, PSYQ_DR_IR3  = 11,
    PSYQ_DR_SXY0 = 12, PSYQ_DR_SXY1 = 13,
    PSYQ_DR_SXY2 = 14, PSYQ_DR_SXYP = 15,
    PSYQ_DR_SZ0  = 16, PSYQ_DR_SZ1  = 17,
    PSYQ_DR_SZ2  = 18, PSYQ_DR_SZ3  = 19,
    PSYQ_DR_RGB0 = 20, PSYQ_DR_RGB1 = 21,
    PSYQ_DR_RGB2 = 22, PSYQ_DR_RES1 = 23,
    PSYQ_DR_MAC0 = 24, PSYQ_DR_MAC1 = 25,
    PSYQ_DR_MAC2 = 26, PSYQ_DR_MAC3 = 27,
    PSYQ_DR_IRGB = 28, PSYQ_DR_ORGB = 29,
    PSYQ_DR_LZCS = 30, PSYQ_DR_LZCR = 31
};

/* Control register numbers. */
enum {
    PSYQ_CR_R11R12 = 0,  PSYQ_CR_R13R21 = 1,  PSYQ_CR_R22R23 = 2,
    PSYQ_CR_R31R32 = 3,  PSYQ_CR_R33    = 4,
    PSYQ_CR_TRX = 5,     PSYQ_CR_TRY = 6,     PSYQ_CR_TRZ = 7,
    PSYQ_CR_L11L12 = 8,  PSYQ_CR_L13L21 = 9,  PSYQ_CR_L22L23 = 10,
    PSYQ_CR_L31L32 = 11, PSYQ_CR_L33    = 12,
    PSYQ_CR_RBK = 13,    PSYQ_CR_GBK = 14,    PSYQ_CR_BBK = 15,
    PSYQ_CR_LR1LR2 = 16, PSYQ_CR_LR3LG1 = 17, PSYQ_CR_LG2LG3 = 18,
    PSYQ_CR_LB1LB2 = 19, PSYQ_CR_LB3    = 20,
    PSYQ_CR_RFC = 21,    PSYQ_CR_GFC = 22,    PSYQ_CR_BFC = 23,
    PSYQ_CR_OFX = 24,    PSYQ_CR_OFY = 25,    PSYQ_CR_H   = 26,
    PSYQ_CR_DQA = 27,    PSYQ_CR_DQB = 28,
    PSYQ_CR_ZSF3 = 29,   PSYQ_CR_ZSF4 = 30,   PSYQ_CR_FLAG = 31
};

/* ---------------------------------------------------------------------- */
/* Library functions (implemented in source/wii_pal/)                     */
/* ---------------------------------------------------------------------- */

void    InitGeom(void);
void    SetGeomOffset(long ofx, long ofy);
void    SetGeomScreen(long h);

void    SetRotMatrix(MATRIX *m);
void    SetTransMatrix(MATRIX *m);

/* Transform one vertex. Returns the average-Z (OTZ) value. */
long    RotTransPers(SVECTOR *v0, long *sxy, long *p, long *flag);

/* Rotate and translate one vertex with the current matrices, no projection. */
void    RotTransSV(SVECTOR *v0, SVECTOR *v1, long *flag);

/* Build a rotation matrix from three angles (4096 units per turn). */
MATRIX *RotMatrix_gte(SVECTOR *r, MATRIX *m);

MATRIX *RotMatrixZ(long r, MATRIX *m);
MATRIX *ScaleMatrix(MATRIX *m, VECTOR *v);
MATRIX *MulMatrix(MATRIX *m0, MATRIX *m1);
MATRIX *CompMatrix(MATRIX *m0, MATRIX *m1, MATRIX *m2);
MATRIX *TransposeMatrix(MATRIX *m0, MATRIX *m1);
VECTOR *ApplyMatrix(MATRIX *m, SVECTOR *v0, VECTOR *v1);
VECTOR *ApplyMatrixLV(MATRIX *m, VECTOR *v0, VECTOR *v1);

long    SquareRoot0(long a);

/* Table-based trigonometry. Angles: 4096 = 360 degrees. Results: 4.12. */
long    rsin(long a);
long    rcos(long a);
long    ratan2(long y, long x);

#ifdef __cplusplus
}
#endif

#endif /* PSYQ_MOCK_LIBGTE_H */

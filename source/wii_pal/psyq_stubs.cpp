/*
 * psyq_stubs.cpp
 *
 * Stand-ins for the PlayStation library calls that the game makes, so the Wii
 * build links. The graphics-math routines do real work. Many of the other
 * calls have no Wii counterpart and do nothing.
 */

#include <math.h>
#include <string.h>

#include <sys/types.h>
#include <libetc.h>
#include <libapi.h>
#include <libgte.h>
#include <libgpu.h>
#include <libpad.h>
#include <libcd.h>
#include <libspu.h>
#include <libsnd.h>
#include <libmcrd.h>
#include <libpress.h>
#include <libsn.h>
#include <xmplay.h>

/* ---------------------------------------------------------------------- */
/* GTE                                                                    */
/* ---------------------------------------------------------------------- */

PsyqGteRegs psyq_gte;

/* Control register numbers used below. */
enum {
    CR_TRX = 5, CR_TRY = 6, CR_TRZ = 7,
    CR_OFX = 24, CR_OFY = 25, CR_H = 26
};

static inline short sat16(long v)
{
    return (short)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
}

extern "C" {

void InitGeom(void)
{
    memset(&psyq_gte, 0, sizeof(psyq_gte));
}

void SetGeomOffset(long ofx, long ofy)
{
    PSYQ_GTE_CR(CR_OFX) = (int)(ofx << 16);
    PSYQ_GTE_CR(CR_OFY) = (int)(ofy << 16);
}

void SetGeomScreen(long h)
{
    PSYQ_GTE_CR(CR_H) = (int)h;
}

/* The rotation matrix lives in control registers 0-4, two entries per word,
 * row by row: (m00,m01) (m02,m10) (m11,m12) (m20,m21) (m22). */
static void put_rot(const MATRIX *m)
{
    const short *e = &m->m[0][0];
    for (int i = 0; i < 4; ++i)
        PSYQ_GTE_CR(i) = (int)(((unsigned)(unsigned short)e[2 * i]) |
                               ((unsigned)(unsigned short)e[2 * i + 1] << 16));
    PSYQ_GTE_CR(4) = (int)(short)e[8];
}

static void get_rot(short out[9])
{
    for (int i = 0; i < 4; ++i) {
        out[2 * i]     = (short)(PSYQ_GTE_CR(i) & 0xffff);
        out[2 * i + 1] = (short)((unsigned)PSYQ_GTE_CR(i) >> 16);
    }
    out[8] = (short)PSYQ_GTE_CR(4);
}

void SetRotMatrix(MATRIX *m)
{
    put_rot(m);
}

void SetTransMatrix(MATRIX *m)
{
    PSYQ_GTE_CR(CR_TRX) = (int)m->t[0];
    PSYQ_GTE_CR(CR_TRY) = (int)m->t[1];
    PSYQ_GTE_CR(CR_TRZ) = (int)m->t[2];
}

/* Transform one vertex with the current matrices and project it. */
long RotTransPers(SVECTOR *v0, long *sxy, long *p, long *flag)
{
    short r[9];
    get_rot(r);

    long long x = (long long)r[0] * v0->vx + (long long)r[1] * v0->vy + (long long)r[2] * v0->vz;
    long long y = (long long)r[3] * v0->vx + (long long)r[4] * v0->vy + (long long)r[5] * v0->vz;
    long long z = (long long)r[6] * v0->vx + (long long)r[7] * v0->vy + (long long)r[8] * v0->vz;

    long tx = (long)((x >> 12) + PSYQ_GTE_CR(CR_TRX));
    long ty = (long)((y >> 12) + PSYQ_GTE_CR(CR_TRY));
    long tz = (long)((z >> 12) + PSYQ_GTE_CR(CR_TRZ));

    long sz = tz < 0 ? 0 : (tz > 65535 ? 65535 : tz);
    long long div = sz > 0 ? ((((long long)PSYQ_GTE_CR(CR_H) * 0x20000 / sz) + 1) / 2) : 0x1ffff;
    if (div > 0x1ffff) div = 0x1ffff;

    long sx = (long)(((long long)PSYQ_GTE_CR(CR_OFX) + (long long)sat16(tx) * div) >> 16);
    long sy = (long)(((long long)PSYQ_GTE_CR(CR_OFY) + (long long)sat16(ty) * div) >> 16);
    if (sx < -1024) sx = -1024; else if (sx > 1023) sx = 1023;
    if (sy < -1024) sy = -1024; else if (sy > 1023) sy = 1023;

    DVECTOR d; d.vx = (short)sx; d.vy = (short)sy;
    memcpy(sxy, &d, sizeof(d));
    if (p)    *p = 0;
    if (flag) *flag = 0;
    return sz >> 2;
}

void RotTransSV(SVECTOR *v0, SVECTOR *v1, long *flag)
{
    short r[9];
    get_rot(r);
    long long x = (long long)r[0] * v0->vx + (long long)r[1] * v0->vy + (long long)r[2] * v0->vz;
    long long y = (long long)r[3] * v0->vx + (long long)r[4] * v0->vy + (long long)r[5] * v0->vz;
    long long z = (long long)r[6] * v0->vx + (long long)r[7] * v0->vy + (long long)r[8] * v0->vz;
    v1->vx = sat16((long)((x >> 12) + PSYQ_GTE_CR(CR_TRX)));
    v1->vy = sat16((long)((y >> 12) + PSYQ_GTE_CR(CR_TRY)));
    v1->vz = sat16((long)((z >> 12) + PSYQ_GTE_CR(CR_TRZ)));
    if (flag) *flag = 0;
}

/* m = Rz * Ry * Rx, like the original library. */
MATRIX *RotMatrix_gte(SVECTOR *r, MATRIX *m)
{
    const double k = 6.283185307179586 / 4096.0;
    double sx = sin(r->vx * k), cx = cos(r->vx * k);
    double sy = sin(r->vy * k), cy = cos(r->vy * k);
    double sz = sin(r->vz * k), cz = cos(r->vz * k);
    double e[3][3] = {
        { cz * cy,  cz * sy * sx - sz * cx,  cz * sy * cx + sz * sx },
        { sz * cy,  sz * sy * sx + cz * cx,  sz * sy * cx - cz * sx },
        { -sy,      cy * sx,                 cy * cx                }
    };
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            m->m[i][j] = (short)floor(e[i][j] * 4096.0 + 0.5);
    return m;
}

MATRIX *TransposeMatrix(MATRIX *m0, MATRIX *m1)
{
    MATRIX t;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            t.m[i][j] = m0->m[j][i];
    for (int i = 0; i < 3; ++i) t.t[i] = m0->t[i];
    *m1 = t;
    return m1;
}

/* m0 = m0 * m1 (rotation part only). */
MATRIX *MulMatrix(MATRIX *m0, MATRIX *m1)
{
    short r[3][3];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            long s = 0;
            for (int k = 0; k < 3; ++k) s += (long)m0->m[i][k] * m1->m[k][j];
            r[i][j] = (short)(s >> 12);
        }
    memcpy(m0->m, r, sizeof(r));
    return m0;
}

/* m2 = m0 * m1, with m0's translation added after rotating m1's. */
MATRIX *CompMatrix(MATRIX *m0, MATRIX *m1, MATRIX *m2)
{
    MATRIX out;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            long s = 0;
            for (int k = 0; k < 3; ++k) s += (long)m0->m[i][k] * m1->m[k][j];
            out.m[i][j] = (short)(s >> 12);
        }
    for (int i = 0; i < 3; ++i) {
        long long s = 0;
        for (int k = 0; k < 3; ++k) s += (long long)m0->m[i][k] * m1->t[k];
        out.t[i] = (long)((s >> 12) + m0->t[i]);
    }
    *m2 = out;
    return m2;
}

/* TODO: check the argument order and rotation direction against a real
 * use before relying on it. */
MATRIX *RotMatrixZ(long r, MATRIX *m)
{
    double a = (double)r * 6.283185307179586 / 4096.0;
    long c = (long)floor(cos(a) * 4096.0 + 0.5);
    long s = (long)floor(sin(a) * 4096.0 + 0.5);
    MATRIX rz;
    memset(&rz, 0, sizeof(rz));
    rz.m[0][0] = (short)c;  rz.m[0][1] = (short)-s;
    rz.m[1][0] = (short)s;  rz.m[1][1] = (short)c;
    rz.m[2][2] = 4096;
    MulMatrix(&rz, m);
    memcpy(m->m, rz.m, sizeof(rz.m));
    return m;
}

/* Scale the columns of m by v. */
MATRIX *ScaleMatrix(MATRIX *m, VECTOR *v)
{
    long s[3] = { v->vx, v->vy, v->vz };
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            m->m[i][j] = (short)(((long)m->m[i][j] * s[j]) >> 12);
    return m;
}

VECTOR *ApplyMatrix(MATRIX *m, SVECTOR *v0, VECTOR *v1)
{
    long x = v0->vx, y = v0->vy, z = v0->vz;
    v1->vx = ((long)m->m[0][0] * x + (long)m->m[0][1] * y + (long)m->m[0][2] * z) >> 12;
    v1->vy = ((long)m->m[1][0] * x + (long)m->m[1][1] * y + (long)m->m[1][2] * z) >> 12;
    v1->vz = ((long)m->m[2][0] * x + (long)m->m[2][1] * y + (long)m->m[2][2] * z) >> 12;
    return v1;
}

VECTOR *ApplyMatrixLV(MATRIX *m, VECTOR *v0, VECTOR *v1)
{
    long long x = v0->vx, y = v0->vy, z = v0->vz;
    v1->vx = (long)(((long long)m->m[0][0] * x + (long long)m->m[0][1] * y + (long long)m->m[0][2] * z) >> 12);
    v1->vy = (long)(((long long)m->m[1][0] * x + (long long)m->m[1][1] * y + (long long)m->m[1][2] * z) >> 12);
    v1->vz = (long)(((long long)m->m[2][0] * x + (long long)m->m[2][1] * y + (long long)m->m[2][2] * z) >> 12);
    return v1;
}

long SquareRoot0(long a)
{
    if (a <= 0) return 0;
    return (long)sqrt((double)a);
}

/* Angles: 4096 units per turn. Results: 4096 = 1.0. */
long rsin(long a)
{
    return (long)floor(sin((double)a * 6.283185307179586 / 4096.0) * 4096.0 + 0.5);
}

long rcos(long a)
{
    return (long)floor(cos((double)a * 6.283185307179586 / 4096.0) * 4096.0 + 0.5);
}

long ratan2(long y, long x)
{
    return (long)floor(atan2((double)y, (double)x) * 4096.0 / 6.283185307179586 + 0.5);
}

/* ---------------------------------------------------------------------- */
/* libetc / libapi                                                        */
/* ---------------------------------------------------------------------- */

static int s_vsyncCount;

extern "C" void wii_wait_vsync(void);   /* wii_boot.cpp */
extern "C" void gpu_present(void);      /* gpu_soft.cpp */

int VSync(int mode)
{
    if (mode == -1) return s_vsyncCount;
    gpu_present();
    wii_wait_vsync();
    return ++s_vsyncCount;
}

long VSyncCallback(void (*f)(void))  { (void)f; return 0; }
long SetVideoMode(long mode)         { (void)mode; return MODE_NTSC; }
long GetVideoMode(void)              { return MODE_NTSC; }

void EnterCriticalSection(void)      {}
void ExitCriticalSection(void)       {}
void FlushCache(void)                {}
long ResetCallback(void)             { return 0; }
long StopCallback(void)              { return 0; }
void RestartCallback(void)           {}
long CheckCallback(void)             { return 0; }

/* ---------------------------------------------------------------------- */
/* Events, root counters, stack pointer                                   */
/* ---------------------------------------------------------------------- */

/* TODO: the game only uses one counter event as a click counter; drive it
 * from the Wii's timer if that counter ever matters. */
long OpenEvent(unsigned long desc, long spec, long mode, long (*func)())
{ (void)desc; (void)spec; (void)mode; (void)func; return 1; }
long CloseEvent(long event)          { (void)event; return 1; }
long EnableEvent(long event)         { (void)event; return 1; }
long DisableEvent(long event)        { (void)event; return 1; }
long TestEvent(long event)           { (void)event; return 0; }
long WaitEvent(long event)           { (void)event; return 1; }
long DeliverEvent(unsigned long desc, long spec) { (void)desc; (void)spec; return 1; }
long SetRCnt(unsigned long spec, unsigned short target, long mode)
{ (void)spec; (void)target; (void)mode; return 1; }
long GetRCnt(unsigned long spec)     { (void)spec; return 0; }
long StartRCnt(unsigned long spec)   { (void)spec; return 1; }
long StopRCnt(unsigned long spec)    { (void)spec; return 1; }
long ResetRCnt(unsigned long spec)   { (void)spec; return 1; }

unsigned long SetSp(unsigned long sp){ return sp; }
unsigned long GetSp(void)            { return 0; }

void PadInit(int mode)               { (void)mode; }

/* The module player lives in wii_xm.cpp. */
extern "C" void wxm_voice_volume(unsigned long voiceMask, int left, int right);


/* ---------------------------------------------------------------------- */
/* libgpu                                                                 */
/* ---------------------------------------------------------------------- */

/* The GPU functions live in gpu_soft.cpp. */

/* ---------------------------------------------------------------------- */
/* libpad                                                                 */
/* ---------------------------------------------------------------------- */

/* PadInitDirect, PadStartCom, PadStopCom, PadGetState and PadSetAct are in wii_input.cpp. */
int  PadInfoMode(int port, int term, int offs)               { (void)port; (void)term; (void)offs; return 0; }
int  PadSetMainMode(int port, int offs, int lock)            { (void)port; (void)offs; (void)lock; return 1; }
int  PadSetActAlign(int port, unsigned char *data)           { (void)port; (void)data; return 1; }
unsigned long PadRead(int clear)                             { (void)clear; return 0; }

/* ---------------------------------------------------------------------- */
/* libcd (the Wii build reads files through libfat instead)               */
/* ---------------------------------------------------------------------- */

int   CdInit(void)                                        { return 1; }
int   CdControl(u_char com, u_char *param, u_char *result){ (void)com; (void)param; (void)result; return 1; }
int   CdControlB(u_char com, u_char *param, u_char *result){ (void)com; (void)param; (void)result; return 1; }
int   CdControlF(u_char com, u_char *param)               { (void)com; (void)param; return 1; }
int   CdSync(int mode, u_char *result)                    { (void)mode; (void)result; return 0; }
int   CdRead(int sectors, u_long *buf, int mode)          { (void)sectors; (void)buf; (void)mode; return 0; }
int   CdRead2(long mode)                                  { (void)mode; return 1; }
int   CdReadSync(int mode, u_char *result)                { (void)mode; (void)result; return 0; }
int   CdMix(CdlATV *vol)                                  { (void)vol; return 1; }
int   CdGetSector(void *madr, int size)                   { (void)madr; (void)size; return 1; }
CdlCB CdReadyCallback(CdlCB func)                         { (void)func; return 0; }
CdlCB CdReadCallback(CdlCB func)                          { (void)func; return 0; }
CdlFILE *CdSearchFile(CdlFILE *fp, char *name)
{
    (void)name;
    memset(fp, 0, sizeof(*fp));
    return fp;
}
int CdSetDebug(int level)                                 { (void)level; return 0; }

/* Sector numbers are addressed as minute/second/frame with 150 sectors of lead-in. */
static int bcd(int v)        { return ((v / 10) << 4) | (v % 10); }
static int unbcd(int v)      { return (v >> 4) * 10 + (v & 15); }

CdlLOC *CdIntToPos(int i, CdlLOC *p)
{
    i += 150;
    p->minute = (u_char)bcd(i / (75 * 60));
    p->second = (u_char)bcd((i / 75) % 60);
    p->sector = (u_char)bcd(i % 75);
    p->track  = 0;
    return p;
}

int CdPosToInt(CdlLOC *p)
{
    return (unbcd(p->minute) * 60 + unbcd(p->second)) * 75 + unbcd(p->sector) - 150;
}

/* ---------------------------------------------------------------------- */
/* libspu / libsnd (no-ops: audio is in wii_xm)                                       */
/* ---------------------------------------------------------------------- */

void SpuInit(void)                                       {}
void SpuSetEnv(SpuEnv *env)                              { (void)env; }
long SpuInitMalloc(long num, char *top)                  { (void)num; (void)top; return 0; }
long SpuSetTransferMode(long mode)                       { return mode; }
unsigned long SpuSetTransferStartAddr(unsigned long a)   { return a; }
unsigned long SpuWrite0(unsigned long size)              { return size; }
unsigned long SpuWrite(unsigned char *addr, unsigned long size) { (void)addr; return size; }
long SpuIsTransferCompleted(long flag)                   { (void)flag; return 1; }
SpuTransferCallbackProc SpuSetTransferCallback(SpuTransferCallbackProc f) { (void)f; return 0; }
void SpuSetCommonAttr(SpuCommonAttr *attr)               { (void)attr; }
void SpuSetCommonMasterVolume(short l, short r)          { (void)l; (void)r; }
void SpuSetCommonCDVolume(short l, short r)              { (void)l; (void)r; }
long SpuSetCommonCDMix(long on_off)                      { return on_off; }
void SpuSetVoiceAttr(SpuVoiceAttr *attr)
{
    if (attr && (attr->mask & (SPU_VOICE_VOLL | SPU_VOICE_VOLR)))
        wxm_voice_volume(attr->voice, attr->volume.left, attr->volume.right);
}
long SpuSetReverb(long on_off)                           { return on_off; }
long SpuReserveReverbWorkArea(long on_off)               { return on_off; }
long SpuSetReverbModeType(long mode)                     { return mode; }
void SpuSetReverbModeDepth(short l, short r)             { (void)l; (void)r; }
void SpuSetReverbModeDelayTime(long delay)               { (void)delay; }
void SpuSetReverbModeFeedback(long feedback)             { (void)feedback; }
void SpuSetReverbVoice(long on_off, unsigned long v)     { (void)on_off; (void)v; }
void SsInit(void)                                        {}

/* libmcrd lives in wii_memcard.cpp (saves on the SD card). */

/* ---------------------------------------------------------------------- */
/* libpress (movie decoder, FMV is not played yet) and libsn              */
/* ---------------------------------------------------------------------- */

long StCdIntrFlag;

void DecDCTReset(int mode)                       { (void)mode; }
void DecDCTin(u_long *buf, int mode)             { (void)buf; (void)mode; }
void DecDCTout(u_long *buf, int size)            { (void)buf; (void)size; }
DecDCToutCallbackProc DecDCToutCallback(DecDCToutCallbackProc f) { (void)f; return 0; }
void DecDCTvlcBuild3(u_short *table)             { (void)table; }
void DecDCTvlcSize3(int size)                    { (void)size; }
int  DecDCTvlc3(u_long *bs, u_long *out)         { (void)bs; (void)out; return 0; }

/* PCinit/PCopen/PCread/... live in wii_pc_io.cpp (libfat). */

}   /* extern "C" */

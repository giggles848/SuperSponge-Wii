/*
 * psyq_mock/libcd.h
 *
 * CD-ROM access. The Wii build reads files through libfat instead.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code. Declarations only; the bodies, where any are
 * needed, live in source/wii_pal/.
 */
#ifndef PSYQ_MOCK_LIBCD_H
#define PSYQ_MOCK_LIBCD_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct CdlLOC {
    u_char minute, second, sector, track;
} CdlLOC;

typedef struct CdlFILE {
    CdlLOC pos;
    u_long size;
    char   name[16];
} CdlFILE;

typedef struct CdlFILTER {
    u_char file, chan;
    u_short pad;
} CdlFILTER;

typedef struct CdlATV {
    u_char val0, val1, val2, val3;
} CdlATV;

typedef void (*CdlCB)(u_char intr, u_char *result);

/* Commands */
#define CdlNop          0x01
#define CdlSetloc       0x02
#define CdlPlay         0x03
#define CdlForward      0x04
#define CdlBackward     0x05
#define CdlReadN        0x06
#define CdlStandby      0x07
#define CdlStop         0x08
#define CdlPause        0x09
#define CdlMute         0x0b
#define CdlDemute       0x0c
#define CdlSetfilter    0x0d
#define CdlSetmode      0x0e
#define CdlGetparam     0x0f
#define CdlGetlocL      0x10
#define CdlGetlocP      0x11
#define CdlSeekL        0x15
#define CdlSeekP        0x16
#define CdlReadS        0x1b

/* Mode bits */
#define CdlModeStream   0x100
#define CdlModeSize1    0x20
#define CdlModeSize0    0x10
#define CdlModeRT       0x40
#define CdlModeSF       0x08
#define CdlModeSpeed    0x80

/* Interrupt / status codes */
#define CdlNoIntr       0x00
#define CdlDataReady    0x01
#define CdlComplete     0x02
#define CdlAcknowledge  0x03
#define CdlDataEnd      0x04
#define CdlDiskError    0x05

int   CdInit(void);
int   CdControl(u_char com, u_char *param, u_char *result);
int   CdControlB(u_char com, u_char *param, u_char *result);
int   CdControlF(u_char com, u_char *param);
int   CdSync(int mode, u_char *result);
int   CdRead(int sectors, u_long *buf, int mode);
int   CdRead2(long mode);
int   CdReadSync(int mode, u_char *result);
int   CdMix(CdlATV *vol);
int   CdGetSector(void *madr, int size);
CdlCB CdReadyCallback(CdlCB func);
CdlCB CdReadCallback(CdlCB func);
CdlFILE *CdSearchFile(CdlFILE *fp, char *name);
CdlLOC  *CdIntToPos(int i, CdlLOC *p);
int      CdPosToInt(CdlLOC *p);
int      CdSetDebug(int level);

#ifdef __cplusplus
}
#endif

#endif

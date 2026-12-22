/*
 * psyq_mock/libpress.h
 *
 * Motion-decoder (MDEC) interface. Used by the FMV player only.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code. Declarations only; the bodies, where any are
 * needed, live in source/wii_pal/.
 */
#ifndef PSYQ_MOCK_LIBPRESS_H
#define PSYQ_MOCK_LIBPRESS_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Work area for the VLC decoder. */
typedef u_long DECDCTTAB[0x4000];

/* Header of a stream sector that carries a video frame. */
typedef struct StHEADER {
    u_short id;
    u_short type;
    u_short secCount;
    u_short nSectors;
    u_long  frameCount;
    u_long  frameSize;
    u_short width;
    u_short height;
    u_long  headm;
    u_long  headv;
    u_long  pad[2];
} StHEADER;

extern long StCdIntrFlag;

void DecDCTReset(int mode);
void DecDCTin(u_long *buf, int mode);
void DecDCTout(u_long *buf, int size);
typedef void (*DecDCToutCallbackProc)(void);
DecDCToutCallbackProc DecDCToutCallback(DecDCToutCallbackProc func);
void DecDCTvlcBuild3(u_short *table);
void DecDCTvlcSize3(int size);
int  DecDCTvlc3(u_long *bs, u_long *out);

#ifdef __cplusplus
}
#endif

#endif

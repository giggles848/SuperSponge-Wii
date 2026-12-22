/*
 * psyq_mock/libetc.h
 *
 * Video sync, display mode and pad-bit helpers.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code. Declarations only; the bodies, where any are
 * needed, live in source/wii_pal/.
 */
#ifndef PSYQ_MOCK_LIBETC_H
#define PSYQ_MOCK_LIBETC_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Digital button bits, in the layout of the libpad report: the first report byte
 * (select, L3, R3, start, up, right, down, left) is the high byte, the second
 * (L2, R2, L1, R1, triangle, circle, cross, square) the low byte, inverted. */
#define PADLup      (1 << 12)
#define PADLdown    (1 << 14)
#define PADLleft    (1 << 15)
#define PADLright   (1 << 13)
#define PADRup      (1 << 4)
#define PADRdown    (1 << 6)
#define PADRleft    (1 << 7)
#define PADRright   (1 << 5)
#define PADL1       (1 << 2)
#define PADL2       (1 << 0)
#define PADR1       (1 << 3)
#define PADR2       (1 << 1)
#define PADstart    (1 << 11)
#define PADselect   (1 << 8)

#define MODE_NTSC   0
#define MODE_PAL    1

/* Waits for vertical blanks. mode 0: wait for the next one, n>1: wait until
 * n have passed since the previous call, -1: return the running count. */
int  VSync(int mode);
long VSyncCallback(void (*f)(void));
long SetVideoMode(long mode);
long GetVideoMode(void);

void PadInit(int mode);

unsigned long PadRead(int clear);

#ifdef __cplusplus
}
#endif

#endif

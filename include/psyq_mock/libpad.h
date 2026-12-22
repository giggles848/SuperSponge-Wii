/*
 * psyq_mock/libpad.h
 *
 * Controller access, direct buffer mode and DualShock actuators.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code. Declarations only; the bodies, where any are
 * needed, live in source/wii_pal/.
 */
#ifndef PSYQ_MOCK_LIBPAD_H
#define PSYQ_MOCK_LIBPAD_H

#include <sys/types.h>
#include "libetc.h"   /* button bits */

#ifdef __cplusplus
extern "C" {
#endif

/* Port state, as returned by PadGetState(). */
#define PadStateDiscon      0
#define PadStateFindPad     1
#define PadStateFindCTP1    2
#define PadStateStable      6

/* Selectors for PadInfoMode(). */
#define InfoModeCurID       1
#define InfoModeCurExID     2
#define InfoModeCurExOffs   3
#define InfoModeIdTable     4

void PadInitDirect(unsigned char *bufA, unsigned char *bufB);
void PadStartCom(void);
void PadStopCom(void);
int  PadGetState(int port);
int  PadInfoMode(int port, int term, int offs);
int  PadSetMainMode(int port, int offs, int lock);
int  PadSetAct(int port, unsigned char *data, int len);
int  PadSetActAlign(int port, unsigned char *data);
unsigned long PadRead(int clear);

#ifdef __cplusplus
}
#endif

#endif

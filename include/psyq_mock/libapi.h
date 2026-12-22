/*
 * psyq_mock/libapi.h
 *
 * Critical sections, cache control and callback management.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code. Declarations only; the bodies, where any are
 * needed, live in source/wii_pal/.
 */
#ifndef PSYQ_MOCK_LIBAPI_H
#define PSYQ_MOCK_LIBAPI_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

struct DIRENTRY {
    char            name[20];
    long            attr;
    long            size;
    struct DIRENTRY *next;
    long            head;
    char            system[32];
};

void EnterCriticalSection(void);
void ExitCriticalSection(void);
void FlushCache(void);
long ResetCallback(void);
long StopCallback(void);
void RestartCallback(void);
long CheckCallback(void);

/* Event and root-counter services (the game uses one counter event as a clock). */
#define DescRC          0xf2000000u
#define RCntCNT0        (DescRC | 0x00)
#define RCntCNT1        (DescRC | 0x01)
#define RCntCNT2        (DescRC | 0x02)
#define RCntCNT3        (DescRC | 0x03)
#define RCntMdINTR      0x1000
#define RCntMdSP        0x0001
#define EvSpINT         0x0002
#define EvSpTIE         0x0004
#define EvMdINTR        0x1000
#define EvMdNOINTR      0x2000
#define EvStUNUSED      0x0000
#define EvStWAIT        0x1000
#define EvStACTIVE      0x2000
#define EvStALREADY     0x4000

long OpenEvent(unsigned long desc, long spec, long mode, long (*func)());
long CloseEvent(long event);
long EnableEvent(long event);
long DisableEvent(long event);
long TestEvent(long event);
long WaitEvent(long event);
long DeliverEvent(unsigned long desc, long spec);
long SetRCnt(unsigned long spec, unsigned short target, long mode);
long GetRCnt(unsigned long spec);
long StartRCnt(unsigned long spec);
long StopRCnt(unsigned long spec);
long ResetRCnt(unsigned long spec);

/* Stack pointer access; there is no stack to move on the Wii, so these only
 * pass the value through. */
unsigned long SetSp(unsigned long sp);
unsigned long GetSp(void);

#ifdef __cplusplus
}
#endif

#endif

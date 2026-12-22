/*
 * psyq_mock/libmcrd.h
 *
 * Memory card access. The Wii build keeps saves on the SD card.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code. Declarations only; the bodies, where any are
 * needed, live in source/wii_pal/.
 */
#ifndef PSYQ_MOCK_LIBMCRD_H
#define PSYQ_MOCK_LIBMCRD_H

#include <sys/types.h>
#include "libapi.h"   /* struct DIRENTRY */

#ifdef __cplusplus
extern "C" {
#endif

/* Result codes */
#define McErrNone           0
#define McErrCardNotExist   1
#define McErrCardInvalid    2
#define McErrNewCard        3
#define McErrNotFormat      4
#define McErrFileNotExist   5
#define McErrAlreadyExist   6
#define McErrBlockFull      7


void MemCardInit(long val);
void MemCardEnd(void);
void MemCardStart(void);
void MemCardStop(void);
long MemCardExist(long chan);
long MemCardAccept(long chan);
long MemCardSync(long mode, long *cmds, long *rslt);
long MemCardOpen(long chan, char *file, long flag);
void MemCardClose(void);
long MemCardReadData(unsigned long *adrs, long ofs, long bytes);
long MemCardReadFile(long chan, char *file, unsigned long *buf, long offset, long bytes);
long MemCardWriteFile(long chan, char *file, unsigned long *buf, long offset, long bytes);
long MemCardCreateFile(long chan, char *file, long blocks);
long MemCardDeleteFile(long chan, char *file);
long MemCardFormat(long chan);
long MemCardUnformat(long chan);
long MemCardGetDirentry(long chan, char *name, struct DIRENTRY *dir, long *files, long ofs, long max);

#ifdef __cplusplus
}
#endif

#endif

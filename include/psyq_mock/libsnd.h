/*
 * psyq_mock/libsnd.h
 *
 * Sound library. The game only initializes it.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code. Declarations only; the bodies, where any are
 * needed, live in source/wii_pal/.
 */
#ifndef PSYQ_MOCK_LIBSND_H
#define PSYQ_MOCK_LIBSND_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

void SsInit(void);

#ifdef __cplusplus
}
#endif

#endif

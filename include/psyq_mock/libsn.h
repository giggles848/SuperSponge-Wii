/*
 * psyq_mock/libsn.h
 *
 * PC file serving over the development link. Used only by debug builds.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code. Declarations only; the bodies, where any are
 * needed, live in source/wii_pal/.
 */
#ifndef PSYQ_MOCK_LIBSN_H
#define PSYQ_MOCK_LIBSN_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

int PCinit(void);
int PCcreat(char *name, int perms);
int PCopen(char *name, int flags, int perms);
int PCclose(int fd);
int PCread(int fd, char *buf, int len);
int PCwrite(int fd, char *buf, int len);
int PClseek(int fd, int offset, int mode);

/* Debugger break and host poll: nothing to talk to on the Wii. */
#define pollhost()  ((void)0)
#define PSYQpause() ((void)0)

#ifdef __cplusplus
}
#endif

#endif

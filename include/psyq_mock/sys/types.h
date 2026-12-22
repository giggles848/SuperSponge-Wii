/*
 * psyq_mock/sys/types.h
 *
 * Integer type names that PlayStation SDK code expects (u_char, u_long, ...).
 * Independent implementation written from how the game uses these names.
 * Contains no Sony code.
 */
#ifndef PSYQ_MOCK_SYS_TYPES_H
#define PSYQ_MOCK_SYS_TYPES_H

/*
 * This directory is searched before the toolchain's include paths, so it
 * shadows the real <sys/types.h>. Chain to the real one first, otherwise
 * newlib and libogc lose off_t, time_t, ssize_t and friends.
 */
#include_next <sys/types.h>

/*
 * newlib already declares some of these. Repeating a typedef with the
 * identical type is legal in C++ and in C11 or later.
 *
 * u_long must stay "unsigned long" (32 bits on PowerPC). The game's own u32
 * is "unsigned long", and the two have to be the same type or pointer
 * conversions such as (u32 *) to (u_long *) stop compiling.
 */
typedef unsigned char   u_char;
typedef unsigned short  u_short;
typedef unsigned int    u_int;
typedef unsigned long   u_long;

typedef unsigned char   uchar;
typedef unsigned short  ushort;
typedef unsigned int    uint;
typedef unsigned long   ulong;

/* Used by the game's GTE helper macros. */
typedef unsigned long   ULONG;

#if defined(__powerpc__) && !defined(PSYQ_MOCK_NO_SIZE_CHECKS)
typedef char psyq_check_long_is_32_bit[(sizeof(long) == 4) ? 1 : -1];
#endif

#endif /* PSYQ_MOCK_SYS_TYPES_H */

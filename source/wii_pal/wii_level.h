#ifndef WII_LEVEL_H
#define WII_LEVEL_H

#ifdef _WII_PORT
/* Converts a freshly loaded level file to the byte order of this machine.
   Must run before any of the header offsets are turned into pointers. */
void wii_swap_level(void *file, unsigned int fileSize);
#endif

#endif

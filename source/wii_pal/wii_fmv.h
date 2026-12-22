/*
 * wii_fmv.h
 *
 * Movie audio hook for the software mixer in wii_xm.cpp.
 */

#ifndef WII_FMV_H
#define WII_FMV_H

#ifdef __cplusplus
extern "C" {
#endif

/* Adds the audio of the movie that is playing, if any, to n output samples (48 kHz). */
void wii_fmv_mix(float *L, float *R, int n);

#ifdef __cplusplus
}
#endif

#endif

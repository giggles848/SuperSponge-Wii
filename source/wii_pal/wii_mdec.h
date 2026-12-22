/*
 * wii_mdec.h
 *
 * PlayStation STR movie decoding: the MDEC version 2 video bitstream and
 * CD-ROM XA ADPCM audio. Plain C++ with no console headers so the same code
 * can be checked against reference output on a desktop machine.
 */

#ifndef WII_MDEC_H
#define WII_MDEC_H

#include <stdint.h>

enum { MDEC_MAX_W = 320, MDEC_MAX_H = 240 };

/* Decode one frame. bs points to the bitstream (after the 32 byte chunk
 * header of the first sector, chunks joined together), len is its size in
 * bytes. qscale comes from the sector header. width/height are multiples of 16.
 * out receives width*height RGB565 pixels in plain row order.
 * Returns 0 on success. */
int mdec_decode_frame(const uint8_t *bs, int len, int qscale, int width, int height,
                      uint16_t *out);

/* Rearrange a row-order RGB565 image into the 4x4 tile order of GX_TF_RGB565. */
void mdec_tile565(const uint16_t *src, uint16_t *dst, int width, int height);

typedef struct XaState
{
    int old[2];
    int older[2];
} XaState;

/* Decode the audio of one 2336-byte sector (stereo, 4 bit). Writes 2016
 * samples per channel. Returns the number of samples per channel written, or 0
 * when the sector is not in the supported format. */
int xa_decode_sector(const uint8_t *sector, XaState *st, int16_t *left, int16_t *right);

#endif

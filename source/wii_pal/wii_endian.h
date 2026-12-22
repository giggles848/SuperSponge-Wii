/*
 * Byte-order helpers for data files built for the PlayStation (little-endian).
 * The Wii CPU is big-endian, so each loader swaps the fields it reads.
 * Independent implementation; no third-party code.
 */
#ifndef WII_ENDIAN_H
#define WII_ENDIAN_H

#ifdef _WII_PORT

static inline unsigned short wii_le16(unsigned short v)
{
    return (unsigned short)((v >> 8) | (v << 8));
}

static inline unsigned int wii_le32(unsigned int v)
{
    return (v >> 24) | ((v >> 8) & 0xff00u) | ((v << 8) & 0xff0000u) | (v << 24);
}

static inline void wii_swap16_array(void *p, int count)
{
    unsigned short *w = (unsigned short *)p;
    for (int i = 0; i < count; i++) w[i] = wii_le16(w[i]);
}

static inline void wii_swap32_array(void *p, int count)
{
    unsigned int *w = (unsigned int *)p;
    for (int i = 0; i < count; i++) w[i] = wii_le32(w[i]);
}

#endif /* _WII_PORT */
#endif /* WII_ENDIAN_H */

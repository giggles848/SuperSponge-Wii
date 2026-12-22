/*
 * psyq_mock/libspu.h
 *
 * Sound processor: voices, reverb, CD mix and sample memory.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code. Declarations only; the bodies, where any are
 * needed, live in source/wii_pal/.
 */
#ifndef PSYQ_MOCK_LIBSPU_H
#define PSYQ_MOCK_LIBSPU_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SPU_OFF                 0
#define SPU_ON                  1
#define SPU_BIT                 8
#define SPU_MALLOC_RECSIZ       8

#define SPU_TRANSFER_BY_DMA     0
#define SPU_TRANSFER_BY_IO      1
#define SPU_TRANSFER_WAIT       1
#define SPU_TRANSFER_PEEK       0

#define SPU_ENV_EVENT_QUEUEING  (1 << 0)

#define SPU_VOICE_VOLL          (1 << 1)
#define SPU_VOICE_VOLR          (1 << 2)

#define SPU_COMMON_CDVOLL       (1 << 16)
#define SPU_COMMON_CDVOLR       (1 << 17)
#define SPU_COMMON_CDMIX        (1 << 19)

#define SPU_REV_MODE_OFF        0
#define SPU_REV_MODE_ROOM       1
#define SPU_REV_MODE_STUDIO_A   2
#define SPU_REV_MODE_STUDIO_B   3
#define SPU_REV_MODE_STUDIO_C   4
#define SPU_REV_MODE_HALL       5
#define SPU_REV_MODE_SPACE      6
#define SPU_REV_MODE_ECHO       7
#define SPU_REV_MODE_DELAY      8
#define SPU_REV_MODE_PIPE       9
#define SPU_REV_MODE_MAX        10

typedef struct SpuVolume {
    short left;
    short right;
} SpuVolume;

typedef struct SpuEnv {
    unsigned long mask;
    long          queueing;
} SpuEnv;

typedef struct SpuVoiceAttr {
    unsigned long voice;
    unsigned long mask;
    SpuVolume     volume;
    SpuVolume     volmode;
    SpuVolume     volumex;
    unsigned short pitch;
    unsigned long addr;
    unsigned long loop_addr;
} SpuVoiceAttr;

typedef struct SpuCommonAttr {
    unsigned long mask;
    SpuVolume     mvol;
    SpuVolume     mvolmode;
    SpuVolume     mvolx;
    struct {
        short         volume_left;
        short         volume_right;
        long          reverb;
        long          mix;
    } cd;
} SpuCommonAttr;

typedef struct SpuReverbAttr {
    unsigned long mask;
    long          mode;
    SpuVolume     depth;
    long          delay;
    long          feedback;
} SpuReverbAttr;

void SpuInit(void);
void SpuSetEnv(SpuEnv *env);
long SpuInitMalloc(long num, char *top);
long SpuSetTransferMode(long mode);
unsigned long SpuSetTransferStartAddr(unsigned long addr);
unsigned long SpuWrite0(unsigned long size);
unsigned long SpuWrite(unsigned char *addr, unsigned long size);
long SpuIsTransferCompleted(long flag);
typedef void (*SpuTransferCallbackProc)(void);
SpuTransferCallbackProc SpuSetTransferCallback(SpuTransferCallbackProc func);

void SpuSetCommonAttr(SpuCommonAttr *attr);
void SpuSetCommonMasterVolume(short left, short right);
void SpuSetCommonCDVolume(short left, short right);
long SpuSetCommonCDMix(long on_off);
void SpuSetVoiceAttr(SpuVoiceAttr *attr);

long SpuSetReverb(long on_off);
long SpuReserveReverbWorkArea(long on_off);
long SpuSetReverbModeType(long mode);
void SpuSetReverbModeDepth(short left, short right);
void SpuSetReverbModeDelayTime(long delay);
void SpuSetReverbModeFeedback(long feedback);
void SpuSetReverbVoice(long on_off, unsigned long voice_bit);

#ifdef __cplusplus
}
#endif

#endif

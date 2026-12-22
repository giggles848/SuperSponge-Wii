/*
 * wii_fmv.cpp
 *
 * Plays the PlayStation STR movies (THQ and Climax logos, intro) on the Wii.
 * This file stands in for fmv/fmv.cpp, which drove the PlayStation's MDEC chip
 * and CD drive.
 *
 * The .str files are read from sd:/supersponge/ in 2336-byte sectors. Video
 * frames are put back together from their chunks, decoded in software
 * (wii_mdec.cpp) and shown through the GX layer as a 320x240 texture, timed by the
 * disc sector clock (150 sectors a second). The CD-XA audio in the same file is decoded sector by
 * sector into a ring buffer that the mixer in wii_xm.cpp reads and resamples
 * to 48 kHz. A missing movie file is skipped.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

#include "wii_screens.h"
#include "wii_fmv.h"
#include "wii_mdec.h"

#ifdef GEKKO
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
extern "C" void wii_wait_vsync(void);
#endif

extern "C" void XM_OnceOffInit(int pal);      /* wii_xm.cpp, safe to call twice */
extern "C" int gpu_show_video(const unsigned short *tiled565, int w, int h);

/* Same declarations as fmv/fmv.h. That header pulls in the game's own integer
 * typedefs, which clash with libogc's, so it cannot be included next to gccore.h. */
enum { FMV_THQ, FMV_CLIMAX, FMV_INTRO, MAX_FMVS };
typedef bool (*FmvPerFrameFunc)(void);
int  FMV_play(int fmvNumber, FmvPerFrameFunc func);
void SetCDVolumeOn(void);
void SetCDVolumeOff(void);

namespace {

enum
{
    SECTOR_SIZE   = 2336,
    READ_SECTORS  = 24,
    FORM1_DATA    = 2048,            /* video sectors carry 2048 bytes of data */
    HEADER_SIZE   = 32,              /* chunk header at the start of that data */
    STREAM_HEADER = 8,               /* repeated frame header at the start of chunk 0 */
    RING_SIZE     = 1 << 15          /* stereo sample pairs, about 0.87 s */
};

const double XA_RATE  = 37800.0;
const double OUT_RATE = 48000.0;

struct MovieFile
{
    const char *name;
    int         frames;              /* frames to show, as the PlayStation build counted them */
};

const MovieFile kMovies[MAX_FMVS] =
{
    { "sd:/supersponge/thq.str",    270 - 15 },
    { "sd:/supersponge/climax.str", 243 - 15 },
    { "sd:/supersponge/intro.str",  607 - 15 },
};

/* Audio ring, written by the player, read by the mixer thread. The indices only
 * ever grow; the position inside the ring is the index masked with RING_SIZE-1. */
short           *s_ringL = 0;
short           *s_ringR = 0;
volatile unsigned s_wr = 0;
volatile unsigned s_rd = 0;
volatile int     s_audioOn = 0;
double           s_pos = 0.0;

unsigned rd16(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
unsigned rd32(const unsigned char *p) { return rd16(p) | (rd16(p + 2) << 16); }

struct Reader
{
    FILE *f;
    unsigned char *buf;
    int count, next;

    bool open(const char *name)
    {
        f = fopen(name, "rb");
        buf = (unsigned char *)memalign(32, READ_SECTORS * SECTOR_SIZE);
        count = next = 0;
        return f && buf;
    }
    void close()
    {
        if (f) fclose(f);
        free(buf);
        f = 0; buf = 0;
    }
    const unsigned char *sector()
    {
        if (next >= count)
        {
            count = (int)(fread(buf, SECTOR_SIZE, READ_SECTORS, f));
            next = 0;
            if (count <= 0) return 0;
        }
        return buf + (next++) * SECTOR_SIZE;
    }
};

#ifdef GEKKO
unsigned long long nowUs()
{
    return (unsigned long long)ticks_to_microsecs(gettime()) - wii_prompt_us();
}
#endif

void pushAudio(const unsigned char *sector, XaState *st)
{
    static short L[2016], R[2016];
    int n = xa_decode_sector(sector, st, L, R);
    if (!n) return;

    /* Never wait for the mixer: if the ring is full the sector is dropped, so a stalled
     * audio output can only cost sound, not freeze the picture. */
    if ((RING_SIZE - (s_wr - s_rd)) < (unsigned)n) return;
    unsigned wr = s_wr;
    for (int i = 0; i < n; i++)
    {
        s_ringL[(wr + i) & (RING_SIZE - 1)] = L[i];
        s_ringR[(wr + i) & (RING_SIZE - 1)] = R[i];
    }
#ifdef GEKKO
    __asm__ volatile("sync" ::: "memory");
#endif
    s_wr = wr + n;
}

} // namespace

extern "C" void wii_fmv_mix(float *L, float *R, int n)
{
    if (!s_audioOn || !s_ringL) return;
    const unsigned wr = s_wr;
    const double step = XA_RATE / OUT_RATE;
    const float gain = 0.9f / 32768.0f;
    double pos = s_pos;
    for (int i = 0; i < n; i++)
    {
        unsigned ip = (unsigned)pos;
        if (ip + 1 >= wr) break;                      /* ran out of decoded audio */
        float f = (float)(pos - ip);
        unsigned a = ip & (RING_SIZE - 1), b = (ip + 1) & (RING_SIZE - 1);
        L[i] += ((float)s_ringL[a] * (1.0f - f) + (float)s_ringL[b] * f) * gain;
        R[i] += ((float)s_ringR[a] * (1.0f - f) + (float)s_ringR[b] * f) * gain;
        pos += step;
    }
    s_pos = pos;
    s_rd = (unsigned)pos;
}

namespace {

enum { QUEUE = 8, SLOT_BYTES = 48 * 1024 };

struct Slot
{
    unsigned char *bits;
    int len, width, height, qscale;
    unsigned startSec;         /* sector index where the frame begins; the disc ran at 150 per second */
};

unsigned s_secCount = 0;

/* Reads sectors until one whole video frame is in the slot. Audio sectors met on the
 * way are decoded straight into the ring. Returns false at the end of the file. */
bool readFrame(Reader &rd, XaState *xa, Slot *slot)
{
    int expect = -1;
    slot->len = 0;
    for (;;)
    {
        const unsigned char *sec = rd.sector();
        if (!sec) return false;
        s_secCount++;

        if (sec[2] & 0x04)                              /* audio */
        {
            pushAudio(sec, xa);
            continue;
        }

        const unsigned char *d = sec + 8;
        if (rd16(d) != 0x0160 || rd16(d + 2) != 0x8001) continue;
        const int chunk = (int)rd16(d + 4), chunks = (int)rd16(d + 6);

        if (chunk == 0)
        {
            slot->len = 0;
            expect = 0;
            slot->startSec = s_secCount - 1;
            slot->width = (int)rd16(d + 16);
            slot->height = (int)rd16(d + 18);
            slot->qscale = (int)rd16(d + 24);
        }
        if (chunk != expect) { expect = -1; continue; }
        expect++;

        const int skip = chunk == 0 ? HEADER_SIZE + STREAM_HEADER : HEADER_SIZE;
        const int take = FORM1_DATA - skip;
        if (slot->len + take > SLOT_BYTES) { expect = -1; continue; }
        memcpy(slot->bits + slot->len, d + skip, (size_t)take);
        slot->len += take;
        if (chunk != chunks - 1) continue;

        if (slot->width > 320 || slot->height > 240 || (slot->width & 15) || (slot->height & 15))
        {
            expect = -1;
            slot->len = 0;
            continue;
        }
        return true;
    }
}

} // namespace

int FMV_play(int fmvNumber, FmvPerFrameFunc func)
{
#ifdef GEKKO
    if (fmvNumber < 0 || fmvNumber >= MAX_FMVS) return 0;

    Reader rd;
    if (!rd.open(kMovies[fmvNumber].name))
    {
        rd.close();
        return 0;
    }

    /* The sound output normally starts later, with the first song. The movie needs it now. */
    XM_OnceOffInit(0);

    unsigned short *pix = (unsigned short *)memalign(32, 320 * 240 * 2);
    unsigned short *tiled = (unsigned short *)memalign(32, 320 * 240 * 2);
    Slot slots[QUEUE];
    bool ok = pix && tiled;
    for (int i = 0; i < QUEUE; i++)
    {
        slots[i].bits = (unsigned char *)memalign(32, SLOT_BYTES);
        slots[i].len = 0;
        ok = ok && slots[i].bits;
    }
    /* The ring buffers are kept for the life of the program: the mixer thread may still
     * be inside wii_fmv_mix() when a movie ends. */
    if (!s_ringL) s_ringL = (short *)memalign(32, RING_SIZE * 2);
    if (!s_ringR) s_ringR = (short *)memalign(32, RING_SIZE * 2);
    ok = ok && s_ringL && s_ringR;

    int shown = 0;
    bool quit = false;
    if (ok)
    {
        s_audioOn = 0;
        s_wr = s_rd = 0;
        s_pos = 0.0;
        XaState xa;
        memset(&xa, 0, sizeof(xa));

        const int total = kMovies[fmvNumber].frames;
        s_secCount = 0;

        /* Read a few frames ahead so the audio ring has a head start. A frame is shown
         * from the oldest slot while the next one is read into the slot just freed. */
        int filled = 0, head = 0, tail = 0;
        bool eof = false;
        while (filled < QUEUE - 1 && !eof)
        {
            if (readFrame(rd, &xa, &slots[tail])) { tail = (tail + 1) % QUEUE; filled++; }
            else eof = true;
        }

        unsigned long long start = nowUs();
        s_audioOn = 1;

        while (!quit && shown < total && filled > 0)
        {
            Slot &cur = slots[head];
            const unsigned long long due = start + (unsigned long long)cur.startSec * 1000000ULL / 150ULL;
            const unsigned long long now = nowUs();

            /* Drop a picture only when well behind; the audio keeps playing. */
            if (!(now > due + 50000ULL))
            {
                if (mdec_decode_frame(cur.bits, cur.len, cur.qscale, cur.width, cur.height, pix) == 0)
                {
                    mdec_tile565(pix, tiled, cur.width, cur.height);
                    while (nowUs() + 8000ULL < due) wii_wait_vsync();
                    if (!gpu_show_video(tiled, cur.width, cur.height)) quit = true;
                }
            }
            shown++;
            head = (head + 1) % QUEUE;
            filled--;

            if (func && func()) quit = true;

            if (!eof)
            {
                if (readFrame(rd, &xa, &slots[tail])) { tail = (tail + 1) % QUEUE; filled++; }
                else eof = true;
            }
        }
    }

    s_audioOn = 0;
    s_wr = s_rd = 0;
    s_pos = 0.0;
    for (int i = 0; i < QUEUE; i++) free(slots[i].bits);
    free(pix); free(tiled);
    rd.close();
    return quit ? 1 : 0;
#else
    (void)fmvNumber; (void)func;
    return 0;
#endif
}

void SetCDVolumeOn(void)  {}
void SetCDVolumeOff(void) {}

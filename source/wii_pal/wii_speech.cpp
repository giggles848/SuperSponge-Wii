/*
 * wii_speech.cpp
 *
 * Plays speech clips from sd:/supersponge/SPEECH.BIN. A loader thread reads
 * and decodes the requested clip into one of two buffers, so the mixer never
 * waits on the SD card. The mixer only reads a buffer after it is marked ready.
 *
 * The IMA ADPCM decoder follows the standard 4-bit scheme. If SPEECH.BIN is
 * missing, speech requests finish at once and the game carries on silently.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

#include "wii_speech.h"

#ifdef GEKKO
#include <ogcsys.h>
#include <gccore.h>
#endif

namespace {

const char *SPEECH_FILE = "sd:/supersponge/SPEECH.BIN";
const double OUT_RATE = 48000.0;

const int stepTab[89] = {
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,
    143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,
    1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,
    7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767 };
const int idxTab[16] = { -1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8 };

struct Entry { unsigned key, offset, samples, rate; };

Entry *s_entries = 0;
unsigned s_count = 0;
unsigned s_maxSamples = 0;
bool s_indexRead = false;

enum { IDLE = 0, LOADING, READY };

struct Slot
{
    short *pcm;
    volatile int state;        /* IDLE, LOADING or READY */
    unsigned samples;
    double step;               /* source samples per output sample */
};

Slot s_slot[2];
volatile int s_active = -1;    /* slot the mixer is playing, or -1 */
double s_pos = 0.0;
volatile int s_paused = 0;

volatile unsigned s_request = 0;     /* key + 1 wanted by the loader, 0 if none (key 0 is a real clip) */
volatile int s_requestGen = 0;
volatile int s_wanted = 0;           /* 1 from play() until the clip finishes or stops */
int s_nextSlot = 0;

#ifdef GEKKO
lwp_t s_thread;
sem_t s_sem;
bool  s_threadUp = false;
#endif

unsigned be32(const unsigned char *p)
{
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

bool readIndex(FILE *f)
{
    unsigned char hdr[8];
    if (fread(hdr, 1, 8, f) != 8 || memcmp(hdr, "SPCH", 4)) return false;
    s_count = be32(hdr + 4);
    if (s_count == 0 || s_count > 4096) return false;
    unsigned char *raw = (unsigned char *)malloc(s_count * 16);
    s_entries = (Entry *)malloc(s_count * sizeof(Entry));
    if (!raw || !s_entries) { free(raw); return false; }
    if (fread(raw, 16, s_count, f) != s_count) { free(raw); return false; }
    for (unsigned i = 0; i < s_count; i++)
    {
        s_entries[i].key     = be32(raw + i * 16);
        s_entries[i].offset  = be32(raw + i * 16 + 4);
        s_entries[i].samples = be32(raw + i * 16 + 8);
        s_entries[i].rate    = be32(raw + i * 16 + 12);
        if (s_entries[i].samples > s_maxSamples) s_maxSamples = s_entries[i].samples;
    }
    free(raw);
    return true;
}

bool decode(const unsigned char *src, unsigned samples, short *out)
{
    int pred = (short)((src[0] << 8) | src[1]);
    int idx = src[2];
    if (idx > 88) idx = 88;
    src += 4;
    for (unsigned i = 0; i < samples; i++)
    {
        int code = (i & 1) ? (src[i >> 1] >> 4) : (src[i >> 1] & 15);
        int step = stepTab[idx];
        int d = step >> 3;
        if (code & 4) d += step;
        if (code & 2) d += step >> 1;
        if (code & 1) d += step >> 2;
        pred += (code & 8) ? -d : d;
        if (pred > 32767) pred = 32767;
        if (pred < -32768) pred = -32768;
        idx += idxTab[code];
        if (idx < 0) idx = 0;
        if (idx > 88) idx = 88;
        out[i] = (short)pred;
    }
    return true;
}

/* Reads and decodes one clip. Returns true if it is ready to play. */
bool loadClip(unsigned key, int gen)
{
    FILE *f = fopen(SPEECH_FILE, "rb");
    if (!f) return false;
    if (!s_indexRead)
    {
        s_indexRead = true;
        if (!readIndex(f)) { fclose(f); return false; }
        for (int i = 0; i < 2; i++)
        {
            s_slot[i].pcm = (short *)memalign(32, (s_maxSamples + 64) * 2);
            s_slot[i].state = IDLE;
        }
    }
    if (!s_entries || !s_slot[0].pcm || !s_slot[1].pcm) { fclose(f); return false; }

    const Entry *e = 0;
    for (unsigned i = 0; i < s_count; i++) if (s_entries[i].key == key) { e = &s_entries[i]; break; }
    if (!e) { fclose(f); return false; }

    unsigned bytes = 4 + (e->samples + 1) / 2;
    unsigned char *buf = (unsigned char *)malloc(bytes);
    if (!buf) { fclose(f); return false; }
    bool ok = fseek(f, e->offset, SEEK_SET) == 0 && fread(buf, 1, bytes, f) == bytes;
    fclose(f);
    if (!ok) { free(buf); return false; }

    int slot = s_nextSlot;
    s_nextSlot ^= 1;
    if (s_active == slot) { slot ^= 1; s_nextSlot = slot ^ 1; }
    Slot &s = s_slot[slot];
    s.state = LOADING;
    decode(buf, e->samples, s.pcm);
    free(buf);
    if (gen != s_requestGen) { s.state = IDLE; return true; }   /* superseded while loading */
    s.samples = e->samples;
    s.step = (double)e->rate / OUT_RATE;
    s_pos = 0.0;
    s.state = READY;
    s_active = slot;
    return true;
}

void loadRequest(void)
{
    for (;;)
    {
        unsigned req = s_request;
        int gen = s_requestGen;
        if (!req) return;
        bool ok = loadClip(req - 1, gen);
        if (gen != s_requestGen) continue;      /* a newer request arrived */
        if (!ok) s_wanted = 0;
        return;
    }
}

#ifdef GEKKO
void *loaderThread(void *)
{
    for (;;)
    {
        LWP_SemWait(s_sem);
        loadRequest();
    }
    return 0;
}
#endif

}   /* namespace */

extern "C" void wii_speech_play(unsigned int key)
{
    s_active = -1;
    s_paused = 0;
    s_request = key + 1;
    s_requestGen++;
    s_wanted = 1;
#ifdef GEKKO
    if (!s_threadUp)
    {
        s_threadUp = true;
        LWP_SemInit(&s_sem, 0, 4);
        void *stack = memalign(32, 16384);
        LWP_CreateThread(&s_thread, loaderThread, NULL, stack, 16384, 40);
    }
    LWP_SemPost(s_sem);
#else
    loadRequest();
#endif
}

extern "C" void wii_speech_stop(void)
{
    s_request = 0;
    s_requestGen++;
    s_active = -1;
    s_wanted = 0;
    s_paused = 0;
}

extern "C" int wii_speech_playing(void)
{
    return s_wanted ? 1 : 0;
}

extern "C" void wii_speech_pause(int paused)
{
    s_paused = paused;
}

extern "C" void wii_speech_mix(float *L, float *R, int n)
{
    int a = s_active;
    if (a < 0 || s_paused) return;
    Slot &s = s_slot[a];
    if (s.state != READY) return;

    const float gain = 0.9f / 32768.0f;
    double pos = s_pos;
    int i = 0;
    for (; i < n; i++)
    {
        unsigned ip = (unsigned)pos;
        if (ip + 1 >= s.samples) break;
        float f = (float)(pos - ip);
        float v = ((float)s.pcm[ip] * (1.0f - f) + (float)s.pcm[ip + 1] * f) * gain;
        L[i] += v;
        R[i] += v;
        pos += s.step;
    }
    s_pos = pos;
    if (i < n)
    {
        s_active = -1;
        s.state = IDLE;
        s_wanted = 0;
    }
}

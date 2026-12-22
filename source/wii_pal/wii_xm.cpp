/*
 * wii_xm.cpp
 *
 * Music and sound effect player for the Wii build.
 *
 * The PlayStation game plays its music and effects through a closed-source module
 * player. This file provides the same entry points (declared in
 * include/psyq_mock/xmplay.h) with an independent software player:
 *
 *   - The module files (.PXM) are FastTracker 2 "Extended Module" files with the
 *     instrument sample data removed and the pattern data re-packed. Every row is
 *     either one 0xFF byte (empty row), or the number of the first used channel,
 *     then each cell in the usual packed XM form followed by the number of the next
 *     used channel, with 0xFF ending the row.
 *   - The samples are in the .VB file as PlayStation SPU ADPCM, in the order the
 *     .VH size table lists them. The Nth sample belongs to the Nth instrument.
 *     Loop points come from the flags of the ADPCM blocks.
 *   - Playback is a normal XM replayer driven from the audio output, so timing
 *     follows the song tempo and not the video frame rate.
 *
 * References for the formats: the FastTracker 2 XM file format description
 * (Triton, later documented in "The Unofficial XM File Format Specification"), and
 * the PlayStation SPU ADPCM description in the nocash PSX specifications.
 *
 * Envelopes, auto-vibrato and instrument fade-out are not implemented because none
 * of the shipped modules use them.
 */
#include "wii_speech.h"
#include "wii_fmv.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <sys/types.h>
#include <xmplay.h>

#ifdef GEKKO
#include <gccore.h>
#include <malloc.h>
#endif

extern "C" void wxm_voice_volume(unsigned long voiceMask, int left, int right);

namespace {

enum
{
    RATE        = 48000,
    MAX_VABS    = 8,
    MAX_MODS    = 8,
    MAX_SONGS   = 24,
    MAX_CH      = 32,
    RAW_VOICES  = 24,
    ORPHANS     = 48,
    CHUNK       = 1024          /* output frames per buffer */
};

/* ---------------------------------------------------------------------- */
/* Little-endian readers                                                  */
/* ---------------------------------------------------------------------- */

inline unsigned rd16(const u_char *p) { return p[0] | (p[1] << 8); }
inline unsigned rd32(const u_char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24); }

/* ---------------------------------------------------------------------- */
/* Sample banks                                                           */
/* ---------------------------------------------------------------------- */

struct Smp
{
    short *pcm;
    int    len;
    int    ls, le;              /* ADPCM loop start / end, -1 when the block flags set no loop */
};

struct Vab
{
    bool used;
    Smp *s;                     /* index 1..n, as in the size table */
    int  n;
};

Vab s_vab[MAX_VABS];

void decodeAdpcm(const u_char *src, int bytes, Smp *out)
{
    static const int k0[5] = { 0, 60, 115, 98, 122 };
    static const int k1[5] = { 0, 0, -52, -55, -60 };
    int blocks = bytes / 16;
    short *pcm = (short *)malloc((size_t)(blocks * 28 + 1) * sizeof(short));
    int n = 0, s1 = 0, s2 = 0;
    out->ls = out->le = -1;
    for (int b = 0; b < blocks; b++)
    {
        const u_char *blk = src + b * 16;
        int shift = blk[0] & 15;
        int filter = (blk[0] >> 4) & 15;
        int flags = blk[1];
        if (filter > 4) filter = 4;
        if (shift > 12) shift = 9;
        if ((flags & 4) && out->ls < 0) out->ls = n;
        for (int i = 0; i < 14; i++)
        {
            for (int h = 0; h < 2; h++)
            {
                int v = h ? (blk[2 + i] >> 4) : (blk[2 + i] & 15);
                if (v & 8) v -= 16;
                int smp = (v << (12 - shift)) + ((k0[filter] * s1 + k1[filter] * s2) >> 6);
                if (smp > 32767) smp = 32767;
                if (smp < -32768) smp = -32768;
                pcm[n++] = (short)smp;
                s2 = s1;
                s1 = smp;
            }
        }
        if (flags & 1)
        {
            if (flags & 2) out->le = n;
            break;
        }
    }
    if (out->ls >= 0 && out->le <= out->ls) out->ls = out->le = -1;
    out->pcm = pcm;
    out->len = n;
}

/* ---------------------------------------------------------------------- */
/* Modules                                                                */
/* ---------------------------------------------------------------------- */

struct Cell { u_char note, inst, vol, eff, par; };

struct Pattern
{
    int   rows;
    Cell *cells;                /* rows * nch */
};

struct Inst
{
    int    ns;
    u_char keymap[96];
    int    vag[16];             /* sample number in the bank, per sample */
    u_char vol[16], pan[16], type[16];
    signed char fine[16], rel[16];
};

struct Mod
{
    bool     used;
    int      songLen, restart, nch, npat, ninst, flags, tempo, bpm;
    u_char   order[256];
    Pattern *pat;
    Inst    *inst;
};

Mod s_mod[MAX_MODS];

void freeMod(Mod *m)
{
    if (!m->used) return;
    for (int i = 0; i < m->npat; i++) free(m->pat[i].cells);
    free(m->pat);
    free(m->inst);
    m->used = false;
}

bool loadMod(Mod *m, const u_char *d)
{
    memset(m, 0, sizeof(*m));
    if (memcmp(d, "Extended Module: ", 17) != 0) return false;
    unsigned hs = rd32(d + 60);
    m->songLen = (int)rd16(d + 64);
    m->restart = (int)rd16(d + 66);
    m->nch     = (int)rd16(d + 68);
    m->npat    = (int)rd16(d + 70);
    m->ninst   = (int)rd16(d + 72);
    m->flags   = (int)rd16(d + 74);
    m->tempo   = (int)rd16(d + 76);
    m->bpm     = (int)rd16(d + 78);
    if (m->nch < 1 || m->nch > MAX_CH || m->songLen > 256) return false;
    memcpy(m->order, d + 80, 256);

    const u_char *p = d + 60 + hs;
    m->pat = (Pattern *)calloc((size_t)m->npat, sizeof(Pattern));
    for (int i = 0; i < m->npat; i++)
    {
        unsigned hl = rd32(p);
        int rows = (int)rd16(p + 5);
        unsigned size = rd16(p + 7);
        const u_char *q = p + hl, *end = q + size;
        Pattern *pt = &m->pat[i];
        pt->rows = rows;
        pt->cells = (Cell *)calloc((size_t)(rows * m->nch), sizeof(Cell));
        for (int r = 0; r < rows && q < end; r++)
        {
            Cell *row = pt->cells + r * m->nch;
            int c = *q++;
            if (c == 0xff) continue;
            while (q < end)
            {
                Cell cell = { 0, 0, 0, 0, 0 };
                int f = *q++;
                if (f & 0x80)
                {
                    if (f & 1)  cell.note = *q++;
                    if (f & 2)  cell.inst = *q++;
                    if (f & 4)  cell.vol  = *q++;
                    if (f & 8)  cell.eff  = *q++;
                    if (f & 16) cell.par  = *q++;
                }
                else
                {
                    cell.note = (u_char)f;
                    cell.inst = *q++; cell.vol = *q++; cell.eff = *q++; cell.par = *q++;
                }
                if (c < m->nch) row[c] = cell;
                c = *q++;
                if (c == 0xff) break;
            }
        }
        p += hl + size;
    }

    m->inst = (Inst *)calloc((size_t)(m->ninst + 1), sizeof(Inst));
    int vagNo = 1;
    for (int i = 0; i < m->ninst; i++)
    {
        Inst *in = &m->inst[i + 1];
        unsigned isz = rd32(p);
        int ns = (int)rd16(p + 27);
        if (ns > 16) ns = 16;
        in->ns = ns;
        const u_char *q = p + isz;
        if (ns)
        {
            unsigned shs = rd32(p + 29);
            memcpy(in->keymap, p + 33, 96);
            unsigned long dataBytes = 0;
            for (int s = 0; s < ns; s++)
            {
                const u_char *h = q + s * shs;
                dataBytes += rd32(h);
                in->vag[s]  = vagNo++;
                in->vol[s]  = h[12];
                in->fine[s] = (signed char)h[13];
                in->type[s] = h[14];
                in->pan[s]  = h[15];
                in->rel[s]  = (signed char)h[16];
            }
            q += ns * shs + dataBytes;
        }
        p = q;
    }
    m->used = true;
    return true;
}

/* ---------------------------------------------------------------------- */
/* Voices and the replayer                                                */
/* ---------------------------------------------------------------------- */

struct Voice
{
    const Smp *smp;
    double     pos;
    double     incr;
    bool       on, loop;
    float      gl, gr;          /* target gains */
    float      cl, cr;          /* gains reached so far (ramped to avoid clicks) */
};

struct Chan
{
    Voice  v;
    int    inst, sample;
    int    note;
    int    period, portaTarget;
    int    vol, pan;
    int    fine, rel;
    int    smpType;
    u_char portaUp, portaDown, portaSpeed, vibSpeed, vibDepth, vibPos, vibType;
    u_char tremSpeed, tremDepth, tremPos, tremType, volSlide, panSlide, fineUp, fineDown;
    u_char retrig, retrigVol, offset, arp, globSlide, extraFine;
    u_char vcolVib;
    int    delayTick;
    Cell   delayCell;
    int    loopRow, loopCount;
    int    vibVal, tremVal;
    bool   keyOff;
    bool   tremorOn;
};

struct Song
{
    bool    active;
    int     status;             /* XM_STOPPED / XM_PLAYING / XM_PAUSED */
    int     vab, mod;
    bool    sfx, loop;
    unsigned mask;
    int     order, row, pattern, tick, speed, bpm;
    int     jumpOrder, breakRow, patDelay;
    int     globalVol;
    int     masterVol, masterPan;
    double  samplesLeft;
    bool    rowDone;
    Chan    ch[MAX_CH];
};

Song  s_song[MAX_SONGS];
Voice s_raw[RAW_VOICES];
Voice s_orphan[ORPHANS];
bool  s_mono = false;
int   s_inited = 0;

const int vibTable[32] =
{
      0,  24,  49,  74,  97, 120, 141, 161,
    180, 197, 212, 224, 235, 244, 250, 253,
    255, 253, 250, 244, 235, 224, 212, 197,
    180, 161, 141, 120,  97,  74,  49,  24
};

inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

double periodToFreq(int period)
{
    return 8363.0 * pow(2.0, (4608.0 - (double)period) / 768.0);
}

int notePeriod(int note, int rel, int fine)
{
    int n = note + rel;
    n = clampi(n, 1, 119);
    return 7680 - (n - 1) * 64 - fine / 2;
}

void silence(Voice *v) { v->on = false; v->smp = 0; v->cl = v->cr = 0; }

void orphanVoice(const Voice *v)
{
    if (!v->on || v->loop) return;
    for (int i = 0; i < ORPHANS; i++)
        if (!s_orphan[i].on) { s_orphan[i] = *v; return; }
}

int panTo255(int p) { return clampi(p, 0, 255); }

void setVoiceGain(Song *s, Chan *c, int volume64, float vibVol)
{
    (void)vibVol;
    float v = (float)volume64 / 64.0f;
    v *= (float)s->globalVol / 64.0f;
    v *= (float)s->masterVol / 128.0f;
    int pan = panTo255(c->pan + s->masterPan);
    const float half = 1.5707963f;
    float a = (float)pan / 255.0f * half;
    float l = cosf(a), r = sinf(a);
    const float gain = 0.40f;
    c->v.gl = v * l * gain;
    c->v.gr = v * r * gain;
}

void startSample(Song *s, Chan *c, int inst, int sample, bool resetVol)
{
    const Mod *m = &s_mod[s->mod];
    const Vab *vb = &s_vab[s->vab];
    const Inst *in = &m->inst[inst];
    int vag = in->vag[sample];
    c->sample = sample;
    c->smpType = in->type[sample];
    c->fine = in->fine[sample];
    c->rel = in->rel[sample];
    if (resetVol)
    {
        c->vol = in->vol[sample];
        c->pan = in->pan[sample];
    }
    const Smp *sm = (vb->used && vag >= 1 && vag <= vb->n) ? &vb->s[vag] : 0;
    c->v.smp = sm;
    c->v.pos = 0;
    c->v.loop = sm && (c->smpType & 3) != 0 && sm->ls >= 0;
    c->v.on = sm && sm->len > 0;
    c->keyOff = false;
}

void doNote(Song *s, Chan *c, const Cell *cell, bool delayed)
{
    const Mod *m = &s_mod[s->mod];
    int note = cell->note, inst = cell->inst;
    bool tonePorta = (cell->eff == 3 || cell->eff == 5) || ((cell->vol & 0xf0) == 0xf0);

    if (inst && inst <= m->ninst)
    {
        if (note == 0 || note >= 97 || tonePorta)
        {
            /* instrument alone: reset volume and panning of the playing note */
            const Inst *in = &m->inst[inst];
            if (in->ns && c->inst == inst) { c->vol = in->vol[c->sample]; c->pan = in->pan[c->sample]; }
        }
        c->inst = inst;
    }

    if (note == 97)
    {
        /* No volume envelope in the shipped modules: key off silences the note. */
        c->keyOff = true;
        c->vol = 0;
    }
    else if (note >= 1 && note <= 96 && c->inst && c->inst <= m->ninst)
    {
        const Inst *in = &m->inst[c->inst];
        if (in->ns)
        {
            int sample = in->keymap[note - 1];
            if (sample >= in->ns) sample = 0;
            if (tonePorta)
            {
                if (c->v.smp) c->portaTarget = notePeriod(note, in->rel[c->sample], c->fine);
                else
                {
                    startSample(s, c, c->inst, sample, true);
                    c->period = notePeriod(note, c->rel, c->fine);
                    c->portaTarget = c->period;
                }
            }
            else
            {
                startSample(s, c, c->inst, sample, inst != 0 || true);
                c->note = note;
                c->period = notePeriod(note, c->rel, c->fine);
                c->vibPos = 0; c->tremPos = 0;
            }
        }
    }
    (void)delayed;

    /* volume column */
    int vc = cell->vol;
    if (vc >= 0x10 && vc <= 0x50) c->vol = vc - 0x10;
    else if (vc >= 0x80 && vc < 0x90) c->vol = clampi(c->vol - (vc & 15), 0, 64);
    else if (vc >= 0x90 && vc < 0xa0) c->vol = clampi(c->vol + (vc & 15), 0, 64);
    else if (vc >= 0xa0 && vc < 0xb0) { if (vc & 15) c->vibSpeed = (u_char)((vc & 15) << 2) ; }
    else if (vc >= 0xb0 && vc < 0xc0) { if (vc & 15) c->vibDepth = (u_char)(vc & 15); }
    else if (vc >= 0xc0 && vc < 0xd0) c->pan = (vc & 15) * 17;
    else if (vc >= 0xf0) { if (vc & 15) c->portaSpeed = (u_char)((vc & 15) << 4); }
}

void rowEffects(Song *s, Chan *c, const Cell *cell)
{
    int e = cell->eff, p = cell->par;
    switch (e)
    {
        case 1: if (p) c->portaUp = (u_char)p; break;
        case 2: if (p) c->portaDown = (u_char)p; break;
        case 3: if (p) c->portaSpeed = (u_char)p; break;
        case 4:
            if (p & 0xf0) c->vibSpeed = (u_char)((p >> 4) * 4 / 4 * 1);
            if (p & 0x0f) c->vibDepth = (u_char)(p & 15);
            break;
        case 5: case 6: case 10:
            if (p) c->volSlide = (u_char)p;
            break;
        case 7:
            if (p & 0xf0) c->tremSpeed = (u_char)(p >> 4);
            if (p & 0x0f) c->tremDepth = (u_char)(p & 15);
            break;
        case 8: c->pan = p; break;
        case 9:
            if (p) c->offset = (u_char)p;
            if (c->v.smp && c->v.on)
            {
                double np = (double)c->offset * 256.0;
                if (np >= c->v.smp->len) c->v.on = false; else c->v.pos = np;
            }
            break;
        case 11: s->jumpOrder = p; break;
        case 12: c->vol = clampi(p, 0, 64); break;
        case 13: s->breakRow = (p >> 4) * 10 + (p & 15); break;
        case 14:
        {
            int sub = p >> 4, x = p & 15;
            switch (sub)
            {
                case 1: if (x) c->fineUp = (u_char)x; c->period -= c->fineUp * 4; break;
                case 2: if (x) c->fineDown = (u_char)x; c->period += c->fineDown * 4; break;
                case 4: c->vibType = (u_char)(x & 3); break;
                case 5: c->fine = (x - 8) * 16; break;
                case 6:
                    if (x == 0) c->loopRow = s->row;
                    else
                    {
                        if (c->loopCount == 0) c->loopCount = x; else c->loopCount--;
                        if (c->loopCount) s->breakRow = -2 - c->loopRow;   /* encoded: stay in pattern */
                    }
                    break;
                case 7: c->tremType = (u_char)(x & 3); break;
                case 8: c->pan = x * 17; break;
                case 9: if (x) c->retrig = (u_char)x; break;
                case 10: c->vol = clampi(c->vol + x, 0, 64); break;
                case 11: c->vol = clampi(c->vol - x, 0, 64); break;
                case 14: s->patDelay = x; break;
            }
            break;
        }
        case 15:
            if (p == 0) { s->status = XM_STOPPED; }
            else if (p < 32) s->speed = p;
            else s->bpm = p;
            break;
        case 16: s->globalVol = clampi(p, 0, 64); break;
        case 17: if (p) c->globSlide = (u_char)p; break;
        case 20: if (c->v.smp) { c->keyOff = true; if (p == 0) c->vol = 0; } break;
        case 25: if (p) c->panSlide = (u_char)p; break;
        case 33:
            if ((p >> 4) == 1) { c->period -= (p & 15); }
            else if ((p >> 4) == 2) { c->period += (p & 15); }
            break;
    }
    if (e == 0 && p) c->arp = (u_char)p;
    if (e != 0) c->arp = 0;
    if (e == 10 || e == 5 || e == 6)
    {
        int sp = c->volSlide;
        if ((sp & 0xf0) == 0 && false) {}
    }
    /* fine volume slides in column 'A' are processed on later ticks only */
}

void tickEffects(Song *s, Chan *c, const Cell *cell)
{
    int e = cell->eff, p = cell->par, t = s->tick;

    /* volume column slides on ticks after the first */
    int vc = cell->vol;
    if (vc >= 0x60 && vc < 0x70) c->vol = clampi(c->vol - (vc & 15), 0, 64);
    else if (vc >= 0x70 && vc < 0x80) c->vol = clampi(c->vol + (vc & 15), 0, 64);
    else if (vc >= 0xd0 && vc < 0xe0) c->pan = clampi(c->pan - (vc & 15), 0, 255);
    else if (vc >= 0xe0 && vc < 0xf0) c->pan = clampi(c->pan + (vc & 15), 0, 255);
    else if (vc >= 0xb0 && vc < 0xc0) { /* vibrato continues below */ }

    bool vib = false;
    switch (e)
    {
        case 0:
            if (p)
            {
                int phase = t % 3;
                int add = phase == 0 ? 0 : (phase == 1 ? (p >> 4) : (p & 15));
                c->vibVal = -add * 64;           /* arpeggio, in period units */
            }
            break;
        case 1: c->period -= c->portaUp * 4; break;
        case 2: c->period += c->portaDown * 4; break;
        case 3: case 5:
        {
            int step = c->portaSpeed * 4;
            if (c->period < c->portaTarget) { c->period += step; if (c->period > c->portaTarget) c->period = c->portaTarget; }
            else if (c->period > c->portaTarget) { c->period -= step; if (c->period < c->portaTarget) c->period = c->portaTarget; }
            if (e == 5) goto volslide;
            break;
        }
        case 4: vib = true; break;
        case 6: vib = true; goto volslide;
        case 7:
        {
            int tv = vibTable[c->tremPos & 31];
            if ((c->tremPos & 32)) tv = -tv;
            c->tremVal = (tv * c->tremDepth) >> 6;
            c->tremPos = (u_char)((c->tremPos + c->tremSpeed) & 63);
            break;
        }
        case 10:
        volslide:
        {
            int sp = c->volSlide;
            if (sp & 0xf0) c->vol = clampi(c->vol + (sp >> 4), 0, 64);
            else c->vol = clampi(c->vol - (sp & 15), 0, 64);
            break;
        }
        case 14:
        {
            int sub = p >> 4, x = p & 15;
            if (sub == 12 && t == x) c->vol = 0;
            else if (sub == 13 && t == x && c->delayTick == x)
            {
                doNote(s, c, &c->delayCell, true);
                c->delayTick = -1;
            }
            else if (sub == 9 && c->retrig && (t % c->retrig) == 0 && c->v.smp)
            {
                c->v.pos = 0; c->v.on = c->v.smp->len > 0;
            }
            break;
        }
        case 17:
        {
            int sp = c->globSlide;
            if (sp & 0xf0) s->globalVol = clampi(s->globalVol + (sp >> 4), 0, 64);
            else s->globalVol = clampi(s->globalVol - (sp & 15), 0, 64);
            break;
        }
        case 18: break;
        case 25:
        {
            int sp = c->panSlide;
            if (sp & 0xf0) c->pan = clampi(c->pan + (sp >> 4), 0, 255);
            else c->pan = clampi(c->pan - (sp & 15), 0, 255);
            break;
        }
        case 27:
        {
            int x = p & 15, y = p >> 4;
            if (x == 0) x = c->retrig; else c->retrig = (u_char)x;
            if (y) c->retrigVol = (u_char)y;
            if (x && (t % x) == 0 && c->v.smp) { c->v.pos = 0; c->v.on = c->v.smp->len > 0; }
            break;
        }
    }
    if (e != 0) c->vibVal = (e == 4 || e == 6) ? c->vibVal : 0;
    if (vib || (vc >= 0xb0 && vc < 0xc0 && e != 4))
    {
        int pos = c->vibPos & 31;
        int v = vibTable[pos];
        if (c->vibPos & 32) v = -v;
        c->vibVal = (v * c->vibDepth) >> 5;
        c->vibPos = (u_char)((c->vibPos + c->vibSpeed) & 63);
    }
    else if (e != 0 && e != 4 && e != 6) c->vibVal = 0;
}

void updateVoice(Song *s, Chan *c)
{
    if (!c->v.smp) return;
    int period = c->period + c->vibVal;
    if (period < 32) period = 32;
    if (period > 7680) period = 7680;
    c->v.incr = periodToFreq(period) / (double)RATE;
    int vol = c->vol;
    if (c->tremVal) vol = clampi(vol + c->tremVal, 0, 64);
    setVoiceGain(s, c, vol, 0);
}

void processRow(Song *s)
{
    const Mod *m = &s_mod[s->mod];
    const Pattern *pt = &m->pat[s->pattern];
    const Cell *cells = pt->cells + s->row * m->nch;
    s->jumpOrder = -1;
    s->breakRow = -1;
    for (int ci = 0; ci < m->nch; ci++)
    {
        if (!(s->mask & (1u << ci))) continue;
        Chan *c = &s->ch[ci];
        const Cell *cell = &cells[ci];
        c->delayTick = -1;
        if (cell->eff == 14 && (cell->par >> 4) == 13 && (cell->par & 15))
        {
            c->delayTick = cell->par & 15;
            c->delayCell = *cell;
            /* effect parameters of the row still apply from the delayed note */
        }
        else doNote(s, c, cell, false);
        rowEffects(s, c, cell);
        updateVoice(s, c);
    }
}

void advanceRow(Song *s)
{
    const Mod *m = &s_mod[s->mod];
    if (s->patDelay > 0) { s->patDelay--; return; }

    if (s->breakRow <= -2)           /* pattern loop */
    {
        s->row = -2 - s->breakRow;
        s->breakRow = -1;
        s->jumpOrder = -1;
        return;
    }
    if (s->sfx)
    {
        s->row++;
        if (s->jumpOrder >= 0 || s->breakRow >= 0 || s->row >= m->pat[s->pattern].rows)
        {
            s->status = XM_STOPPED;
            s->row = m->pat[s->pattern].rows - 1;
        }
        return;
    }
    int nextOrder = s->order, nextRow = s->row + 1;
    if (s->jumpOrder >= 0 || s->breakRow >= 0)
    {
        nextOrder = s->jumpOrder >= 0 ? s->jumpOrder : s->order + 1;
        nextRow = s->breakRow >= 0 ? s->breakRow : 0;
    }
    else if (nextRow >= m->pat[s->pattern].rows)
    {
        nextOrder = s->order + 1;
        nextRow = 0;
    }
    else
    {
        s->row = nextRow;
        return;
    }
    if (nextOrder >= m->songLen)
    {
        if (!s->loop) { s->status = XM_STOPPED; return; }
        nextOrder = m->restart < m->songLen ? m->restart : 0;
        if (nextRow >= m->pat[m->order[nextOrder] < m->npat ? m->order[nextOrder] : 0].rows) nextRow = 0;
    }
    s->order = nextOrder;
    int pat = m->order[s->order];
    s->pattern = pat < m->npat ? pat : 0;
    if (nextRow >= m->pat[s->pattern].rows) nextRow = 0;
    s->row = nextRow;
}

void songTick(Song *s)
{
    const Mod *m = &s_mod[s->mod];
    if (s->tick == 0)
    {
        processRow(s);
    }
    else
    {
        const Cell *cells = m->pat[s->pattern].cells + s->row * m->nch;
        for (int ci = 0; ci < m->nch; ci++)
        {
            if (!(s->mask & (1u << ci))) continue;
            Chan *c = &s->ch[ci];
            const Cell *cell = &cells[ci];
            if (cell->eff == 14 && (cell->par >> 4) == 13 && c->delayTick == s->tick)
            {
                doNote(s, c, &c->delayCell, true);
                c->delayTick = -1;
                rowEffects(s, c, cell);
            }
            tickEffects(s, c, cell);
            updateVoice(s, c);
        }
    }
    s->tick++;
    if (s->tick >= s->speed + 0)
    {
        s->tick = 0;
        advanceRow(s);
        if (s->status == XM_STOPPED)
        {
            /* leave the last notes ringing but stop sequencing */
        }
    }
}

/* ---------------------------------------------------------------------- */
/* Mixing                                                                 */
/* ---------------------------------------------------------------------- */

float s_mixL[CHUNK], s_mixR[CHUNK];

void mixVoice(Voice *v, int n, float *L, float *R)
{
    if (!v->on || !v->smp) return;
    const Smp *sm = v->smp;
    const short *pcm = sm->pcm;
    const int len = sm->len;
    const bool loop = v->loop;
    const int ls = loop ? sm->ls : 0, le = loop ? sm->le : len;
    float cl = v->cl, cr = v->cr;
    const float dl = (v->gl - cl) / (float)n, dr = (v->gr - cr) / (float)n;
    double pos = v->pos;
    const double incr = v->incr;
    const float k = 1.0f / 32768.0f;

    for (int i = 0; i < n; i++)
    {
        int ip = (int)pos;
        if (ip >= le)
        {
            if (!loop) { v->on = false; break; }
            pos -= (double)(le - ls);
            ip = (int)pos;
            if (ip >= le) { v->on = false; break; }
        }
        float frac = (float)(pos - (double)ip);
        int ni = ip + 1;
        if (ni >= le) ni = loop ? ls + (ni - le) : -1;
        float a = (float)pcm[ip];
        float b = ni >= 0 ? (float)pcm[ni] : 0.0f;
        float s = (a + (b - a) * frac) * k;
        cl += dl; cr += dr;
        L[i] += s * cl;
        R[i] += s * cr;
        pos += incr;
    }
    v->pos = pos;
    v->cl = v->gl;
    v->cr = v->gr;
}

void renderChunk(int n)
{
    for (int i = 0; i < n; i++) { s_mixL[i] = 0; s_mixR[i] = 0; }

    for (int si = 0; si < MAX_SONGS; si++)
    {
        Song *s = &s_song[si];
        if (!s->active) continue;
        int done = 0;
        while (done < n)
        {
            if (s->status == XM_PLAYING && s->samplesLeft <= 0.0)
            {
                songTick(s);
                s->samplesLeft += (double)RATE * 2.5 / (double)clampi(s->bpm, 32, 255);
            }
            int todo = n - done;
            if (s->status == XM_PLAYING)
            {
                int upto = (int)ceil(s->samplesLeft);
                if (upto < 1) upto = 1;
                if (upto < todo) todo = upto;
            }
            const Mod *m = &s_mod[s->mod];
            for (int ci = 0; ci < m->nch; ci++)
                mixVoice(&s->ch[ci].v, todo, s_mixL + done, s_mixR + done);
            if (s->status == XM_PLAYING) s->samplesLeft -= (double)todo;
            done += todo;
        }
    }
    for (int i = 0; i < RAW_VOICES; i++) mixVoice(&s_raw[i], n, s_mixL, s_mixR);
    for (int i = 0; i < ORPHANS; i++) mixVoice(&s_orphan[i], n, s_mixL, s_mixR);
    wii_speech_mix(s_mixL, s_mixR, n);
    wii_fmv_mix(s_mixL, s_mixR, n);
}

}   /* namespace */

/* ---------------------------------------------------------------------- */
/* Output                                                                 */
/* ---------------------------------------------------------------------- */

extern "C" void wxm_render(short *out, int frames)
{
    int done = 0;
    while (done < frames)
    {
        int n = frames - done;
        if (n > CHUNK) n = CHUNK;
        renderChunk(n);
        for (int i = 0; i < n; i++)
        {
            float l = s_mixL[i], r = s_mixR[i];
            if (s_mono) { l = r = (l + r) * 0.5f; }
            int il = (int)(l * 32767.0f), ir = (int)(r * 32767.0f);
            out[(done + i) * 2]     = (short)clampi(il, -32768, 32767);
            out[(done + i) * 2 + 1] = (short)clampi(ir, -32768, 32767);
        }
        done += n;
    }
}

#ifdef GEKKO

namespace {

/* The audio interface latches the buffer for the next period when the DMA callback
 * runs, so at any time one buffer is playing and one is queued behind it. The mixer
 * only ever writes to the other buffers of the ring, running up to two periods ahead. */
enum { DMA_FRAMES = 640, NBUF = 4 };

short *s_dma[NBUF];
volatile int s_play = 0;        /* buffer being played */
volatile int s_wr = 1;          /* next buffer the mixer fills */
volatile int s_k = 0;           /* DMA callbacks so far */
lwp_t   s_thread;
sem_t   s_sem;
mutex_t s_lock;
bool    s_run = false;

void dmaDone(void)
{
    s_k++;
    s_play = (s_k - 1) % NBUF;
    AUDIO_InitDMA((u32)s_dma[(s_play + 1) % NBUF], DMA_FRAMES * 4);
    LWP_SemPost(s_sem);
}

void *mixThread(void *)
{
    while (s_run)
    {
        LWP_SemWait(s_sem);
        for (;;)
        {
            int w = s_wr;
            if (w == s_play) break;
            LWP_MutexLock(s_lock);
            wxm_render(s_dma[w], DMA_FRAMES);
            LWP_MutexUnlock(s_lock);
            DCFlushRange(s_dma[w], DMA_FRAMES * 4);
            s_wr = (w + 1) % NBUF;
        }
    }
    return 0;
}

void startOutput(void)
{
    for (int i = 0; i < NBUF; i++)
    {
        s_dma[i] = (short *)memalign(32, DMA_FRAMES * 4);
        if (!s_dma[i]) return;
        memset(s_dma[i], 0, DMA_FRAMES * 4);
        DCFlushRange(s_dma[i], DMA_FRAMES * 4);
    }

    LWP_MutexInit(&s_lock, false);
    LWP_SemInit(&s_sem, 1, 8);          /* one pass at start fills the ring */
    s_run = true;
    void *stack = memalign(32, 16384);
    LWP_CreateThread(&s_thread, mixThread, NULL, stack, 16384, 90);

    AUDIO_Init(NULL);
    AUDIO_SetDSPSampleRate(AI_SAMPLERATE_48KHZ);
    AUDIO_RegisterDMACallback(dmaDone);
    s_k = 0; s_play = 0;
    AUDIO_InitDMA((u32)s_dma[0], DMA_FRAMES * 4);
    AUDIO_StartDMA();
}

struct Guard
{
    Guard()  { if (s_run) LWP_MutexLock(s_lock); }
    ~Guard() { if (s_run) LWP_MutexUnlock(s_lock); }
};

}   /* namespace */

#else

namespace { struct Guard { }; void startOutput(void) {} }

#endif

/* ---------------------------------------------------------------------- */
/* Entry points used by the game                                          */
/* ---------------------------------------------------------------------- */

extern "C" {

void XM_OnceOffInit(int pal)
{
    (void)pal;
    if (s_inited) return;
    s_inited = 1;
    memset(s_song, 0, sizeof(s_song));
    memset(s_raw, 0, sizeof(s_raw));
    memset(s_orphan, 0, sizeof(s_orphan));
    startOutput();
}

void XM_Update(void) {}
void XM_SetSongAddress(u_char *address)         { (void)address; }
int  XM_GetSongSize(void)                       { return 16; }
void XM_SetFileHeaderAddress(u_char *address)   { (void)address; }
int  XM_GetFileHeaderSize(void)                 { return 16; }
void XM_SetMono(void)                           { s_mono = true; }
void XM_SetStereo(void)                         { s_mono = false; }

int XM_VABInit(u_char *vh, u_char *vb)
{
    Guard g;
    if (!vh || !vb || memcmp(vh, "pBAV", 4) != 0) return -1;
    int id = -1;
    for (int i = 0; i < MAX_VABS; i++) if (!s_vab[i].used) { id = i; break; }
    if (id < 0) return -1;

    int ps = (int)rd16(vh + 0x12);
    const u_char *tab = vh + 32 + 2048 + ps * 512;
    Vab *v = &s_vab[id];
    v->s = (Smp *)calloc(257, sizeof(Smp));
    v->n = 0;
    unsigned long off = 0;
    for (int k = 1; k < 256; k++)
    {
        unsigned size = rd16(tab + k * 2) * 8u;
        if (!size) break;
        decodeAdpcm(vb + off, (int)size, &v->s[k]);
        off += size;
        v->n = k;
    }
    v->used = true;
    return id;
}

void XM_CloseVAB(int vabId)
{
    Guard g;
    if (vabId < 0 || vabId >= MAX_VABS || !s_vab[vabId].used) return;
    /* stop anything still reading from the bank */
    for (int i = 0; i < MAX_SONGS; i++)
        if (s_song[i].active && s_song[i].vab == vabId)
            for (int c = 0; c < MAX_CH; c++) silence(&s_song[i].ch[c].v);
    for (int i = 0; i < RAW_VOICES; i++) silence(&s_raw[i]);
    for (int i = 0; i < ORPHANS; i++) silence(&s_orphan[i]);
    Vab *v = &s_vab[vabId];
    for (int k = 1; k <= v->n; k++) free(v->s[k].pcm);
    free(v->s);
    memset(v, 0, sizeof(*v));
}

int InitXMData(u_char *data, int xmId, int s3mPan)
{
    Guard g;
    (void)s3mPan;
    if (xmId < 0 || xmId >= MAX_MODS) return -1;
    for (int i = 0; i < MAX_SONGS; i++)
        if (s_song[i].active && s_song[i].mod == xmId)
        {
            for (int c = 0; c < MAX_CH; c++) silence(&s_song[i].ch[c].v);
            s_song[i].active = false;
        }
    freeMod(&s_mod[xmId]);
    return loadMod(&s_mod[xmId], data) ? 0 : -1;
}

int XM_Init(int vabId, int xmId, int songId, int firstCh, int loop, int playMask, int playType, int sfxNum)
{
    Guard g;
    (void)firstCh;
    if (vabId < 0 || vabId >= MAX_VABS || !s_vab[vabId].used) return -1;
    if (xmId < 0 || xmId >= MAX_MODS || !s_mod[xmId].used) return -1;
    if (songId < 0)
    {
        for (int i = 0; i < MAX_SONGS; i++) if (!s_song[i].active) { songId = i; break; }
        if (songId < 0) return -1;
    }
    Mod *m = &s_mod[xmId];
    Song *s = &s_song[songId];
    memset(s, 0, sizeof(*s));
    s->active = true;
    s->vab = vabId;
    s->mod = xmId;
    s->sfx = playType == XM_SFX;
    s->loop = loop != 0;
    s->mask = (unsigned)playMask;
    s->speed = m->tempo ? m->tempo : 6;
    s->bpm = m->bpm ? m->bpm : 125;
    s->globalVol = 64;
    s->masterVol = 128;
    s->masterPan = 0;
    s->samplesLeft = 0;
    if (s->sfx)
    {
        s->pattern = sfxNum < m->npat ? sfxNum : 0;
        s->order = 0;
    }
    else
    {
        s->order = sfxNum < m->songLen ? sfxNum : 0;
        int pat = m->order[s->order];
        s->pattern = pat < m->npat ? pat : 0;
    }
    s->row = 0;
    s->tick = 0;
    s->status = playMask == 0 ? XM_PAUSED : XM_PLAYING;
    for (int c = 0; c < MAX_CH; c++)
    {
        Chan *ch = &s->ch[c];
        ch->pan = 128;
        ch->delayTick = -1;
        ch->vibType = 0;
    }
    return songId;
}

void XM_PlayStart(int songId, int playMask)
{
    Guard g;
    if (songId < 0 || songId >= MAX_SONGS || !s_song[songId].active) return;
    s_song[songId].mask = (unsigned)playMask;
    s_song[songId].status = XM_PLAYING;
}

void XM_PlayStop(int songId)
{
    Guard g;
    if (songId < 0 || songId >= MAX_SONGS || !s_song[songId].active) return;
    Song *s = &s_song[songId];
    s->status = XM_STOPPED;
    for (int c = 0; c < MAX_CH; c++) silence(&s->ch[c].v);
}

void XM_Quit(int songId)
{
    Guard g;
    if (songId < 0 || songId >= MAX_SONGS || !s_song[songId].active) return;
    Song *s = &s_song[songId];
    /* A one-shot effect that ran off the end of its pattern keeps ringing. */
    for (int c = 0; c < MAX_CH; c++)
    {
        orphanVoice(&s->ch[c].v);
        silence(&s->ch[c].v);
    }
    s->active = false;
}

int XM_GetFeedback(int songId, XM_Feedback *fb)
{
    Guard g;
    if (fb) memset(fb, 0, sizeof(*fb));
    if (songId < 0 || songId >= MAX_SONGS || !s_song[songId].active) return 1;
    const Song *s = &s_song[songId];
    if (fb)
    {
        fb->Volume = (u_char)s->masterVol;
        fb->Panning = (short)s->masterPan;
        fb->PlayNext = -1;
        fb->SongLength = (u_short)s_mod[s->mod].songLen;
        fb->Status = (u_char)s->status;
        fb->PatternPos = (u_short)s->row;
        fb->SongPos = (short)s->order;
        fb->CurrentPattern = (u_short)s->pattern;
        fb->SongSpeed = (u_short)s->speed;
        fb->SongBPM = (u_short)s->bpm;
        fb->SongLoop = s->loop;
    }
    return s->status == XM_STOPPED ? 1 : 0;
}

void XM_SetMasterPan(int songId, short pan)
{
    Guard g;
    if (songId < 0 || songId >= MAX_SONGS || !s_song[songId].active) return;
    s_song[songId].masterPan = pan;
}

void XM_SetMasterVol(int songId, u_char vol)
{
    Guard g;
    if (songId < 0 || songId >= MAX_SONGS || !s_song[songId].active) return;
    s_song[songId].masterVol = vol > 128 ? 128 : vol;
}

int  XM_SetSFXRange(int firstCh, int amount)    { (void)firstCh; (void)amount; return 0; }
void XM_ClearSFXRange(void)                     {}

int XM_GetSampleAddress(int vabId, int sampleNum)
{
    return ((vabId + 1) << 16) | (sampleNum & 0xffff);
}

void XM_PlaySample(int addr, int channel, int voll, int volr, int pitch)
{
    Guard g;
    int vabId = (addr >> 16) - 1, n = addr & 0xffff;
    if (channel < 0 || channel >= RAW_VOICES) return;
    if (vabId < 0 || vabId >= MAX_VABS || !s_vab[vabId].used) return;
    if (n < 1 || n > s_vab[vabId].n) return;
    Voice *v = &s_raw[channel];
    v->smp = &s_vab[vabId].s[n];
    v->pos = 0;
    v->loop = v->smp->ls >= 0;
    v->incr = ((double)pitch * 44100.0 / 4096.0) / (double)RATE;
    v->gl = (float)voll / 16383.0f * 0.4f;
    v->gr = (float)volr / 16383.0f * 0.4f;
    v->cl = v->gl; v->cr = v->gr;
    v->on = v->smp->len > 0;
}

void XM_StopSample(int channel)
{
    Guard g;
    if (channel >= 0 && channel < RAW_VOICES) silence(&s_raw[channel]);
}

void wxm_voice_volume(unsigned long voiceMask, int left, int right)
{
    Guard g;
    for (int i = 0; i < RAW_VOICES; i++)
        if (voiceMask & (1ul << i))
        {
            s_raw[i].gl = (float)left / 16383.0f * 0.4f;
            s_raw[i].gr = (float)right / 16383.0f * 0.4f;
        }
}

}   /* extern "C" */

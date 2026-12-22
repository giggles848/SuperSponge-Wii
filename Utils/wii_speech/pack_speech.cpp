/*
 * pack_speech.cpp
 *
 * Packs the English speech clips (data/Streams/Speech/Eng/NNN.wav) into one
 * SPEECH.BIN file for the Wii port. The clips are 16-bit mono PCM. They are
 * stored as 4-bit IMA ADPCM to keep the file near 16 MB instead of 64 MB.
 * The keys are the SpeechEquate values from source/sound/BankN_Speech.h.
 *
 * Build:  g++ -O2 -o pack_speech pack_speech.cpp
 * Usage:  pack_speech <source/sound dir> <Speech/Eng dir> <out SPEECH.BIN>
 *
 * File layout, all values big-endian:
 *   "SPCH", u32 count,
 *   count * { u32 key, u32 offset, u32 samples, u32 rate },
 *   clip data: s16 predictor, u8 step index, u8 0, then ceil(samples/2) bytes,
 *   low nibble first. Offsets are from the start of the file.
 */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <dirent.h>
#include <strings.h>

static const int stepTab[89] = {
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,
    143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,
    1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,
    7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767 };
static const int idxTab[16] = { -1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8 };

static std::vector<uint8_t> encode(const std::vector<int16_t> &pcm)
{
    std::vector<uint8_t> out;
    int pred = pcm.empty() ? 0 : pcm[0];
    int idx = 0;
    out.push_back((pred >> 8) & 255); out.push_back(pred & 255);
    out.push_back(0); out.push_back(0);
    int nib = -1;
    for (size_t i = 0; i < pcm.size(); i++)
    {
        int step = stepTab[idx];
        int diff = pcm[i] - pred;
        int code = 0;
        if (diff < 0) { code = 8; diff = -diff; }
        int d = step >> 3;
        if (diff >= step)      { code |= 4; diff -= step;      d += step; }
        if (diff >= step >> 1) { code |= 2; diff -= step >> 1; d += step >> 1; }
        if (diff >= step >> 2) { code |= 1;                    d += step >> 2; }
        pred += (code & 8) ? -d : d;
        if (pred > 32767) pred = 32767;
        if (pred < -32768) pred = -32768;
        idx += idxTab[code];
        if (idx < 0) idx = 0;
        if (idx > 88) idx = 88;
        if (nib < 0) nib = code;
        else { out.push_back((uint8_t)(nib | (code << 4))); nib = -1; }
    }
    if (nib >= 0) out.push_back((uint8_t)nib);
    return out;
}

static void put32(std::vector<uint8_t> &v, uint32_t x)
{
    v.push_back(x >> 24); v.push_back(x >> 16); v.push_back(x >> 8); v.push_back(x);
}

static bool readWav(const std::string &path, std::vector<int16_t> &pcm, int &rate)
{
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> b;
    uint8_t tmp[65536]; size_t n;
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) b.insert(b.end(), tmp, tmp + n);
    fclose(f);
    if (b.size() < 12 || memcmp(&b[0], "RIFF", 4) || memcmp(&b[8], "WAVE", 4)) return false;
    size_t p = 12; int ch = 0, bits = 0; rate = 0;
    while (p + 8 <= b.size())
    {
        uint32_t sz = b[p+4] | (b[p+5] << 8) | (b[p+6] << 16) | ((uint32_t)b[p+7] << 24);
        if (!memcmp(&b[p], "fmt ", 4))
        {
            ch = b[p+10] | (b[p+11] << 8);
            rate = b[p+12] | (b[p+13] << 8) | (b[p+14] << 16) | ((uint32_t)b[p+15] << 24);
            bits = b[p+22] | (b[p+23] << 8);
        }
        else if (!memcmp(&b[p], "data", 4))
        {
            if (ch != 1 || bits != 16) return false;
            size_t avail = b.size() - (p + 8);
            if (sz > avail) sz = (uint32_t)avail;
            pcm.resize(sz / 2);
            memcpy(pcm.data(), &b[p + 8], pcm.size() * 2);   /* little-endian host */
            return true;
        }
        p += 8 + sz + (sz & 1);
    }
    return false;
}

static std::string findCI(const std::string &dir, const std::string &name)
{
    DIR *d = opendir(dir.c_str());
    if (!d) return "";
    std::string r;
    while (dirent *e = readdir(d))
        if (!strcasecmp(e->d_name, name.c_str())) { r = dir + "/" + e->d_name; break; }
    closedir(d);
    return r;
}

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: pack_speech <source/sound> <Speech/Eng> <out>\n"); return 1; }
    struct Ent { uint32_t key; int num; };
    std::vector<Ent> ents;
    for (int bank = 0; bank < 6; bank++)
    {
        char p[512]; snprintf(p, sizeof p, "%s/Bank%d_Speech.h", argv[1], bank);
        FILE *f = fopen(p, "r");
        if (!f) { fprintf(stderr, "missing %s\n", p); return 1; }
        char line[512];
        while (fgets(line, sizeof line, f))
        {
            int num; unsigned key;
            if (sscanf(line, " SPEECH_%d = 0x%x", &num, &key) == 2) ents.push_back({key, num});
        }
        fclose(f);
    }
    std::vector<std::vector<uint8_t> > clips(ents.size());
    std::vector<uint32_t> samples(ents.size()), rates(ents.size());
    for (size_t i = 0; i < ents.size(); i++)
    {
        char nm[32]; snprintf(nm, sizeof nm, "%03d.wav", ents[i].num);
        std::string path = findCI(argv[2], nm);
        std::vector<int16_t> pcm; int rate = 0;
        if (path.empty() || !readWav(path, pcm, rate)) { fprintf(stderr, "bad clip %s\n", nm); return 1; }
        clips[i] = encode(pcm); samples[i] = (uint32_t)pcm.size(); rates[i] = rate;
    }
    std::vector<uint8_t> out;
    out.insert(out.end(), {'S','P','C','H'});
    put32(out, (uint32_t)ents.size());
    uint32_t off = 8 + 16 * (uint32_t)ents.size();
    for (size_t i = 0; i < ents.size(); i++)
    {
        put32(out, ents[i].key); put32(out, off); put32(out, samples[i]); put32(out, rates[i]);
        off += (uint32_t)clips[i].size();
    }
    for (size_t i = 0; i < ents.size(); i++) out.insert(out.end(), clips[i].begin(), clips[i].end());
    FILE *o = fopen(argv[3], "wb");
    if (!o) return 1;
    fwrite(out.data(), 1, out.size(), o); fclose(o);
    printf("%zu clips, %zu bytes\n", ents.size(), out.size());
    return 0;
}

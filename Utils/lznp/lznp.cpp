/*
 * lznp - LZNP compressor
 *
 * Command-line replacement for the original 16-bit lznp.exe, which no
 * longer runs on 64-bit Windows. It writes the stream format that
 * LZNP_Decode() in source/utils/lznp.cpp reads.
 *
 * Usage:   lznp [-Q] [-d] <input> <output>
 *            -Q   quiet (accepted for compatibility, nothing is printed anyway
 *                 unless -v is given)
 *            -v   print sizes
 *            -d   decompress instead of compress (used for verification)
 *
 * Stream format
 *   The stream is a series of items. Eight items share one control byte;
 *   bits are consumed from the least significant end. A clear bit means one
 *   literal byte follows. A set bit means a match follows, which has one of
 *   these shapes:
 *     - one byte b >= 0x60: copy 2 bytes from distance (0x100 - b), so the
 *       distance is 1..160;
 *     - two bytes (len << 4 | dist >> 8), (dist & 0xff) with len 0..4:
 *       copy len + 3 bytes (3..7) from distance dist (1..4095);
 *     - the same two bytes with len == 5, followed by one more byte n:
 *       copy n + 8 bytes (8..263).
 *   A match whose distance is zero (bytes 0x00 0x00) ends the stream.
 *   Matches may overlap their own output.
 *
 * Independent implementation of the format; the parse is an optimal
 * (shortest-output) path computed with dynamic programming.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

typedef unsigned char u8;

enum {
    MAX_SHORT_DIST = 160,
    MAX_DIST       = 4095,
    MIN_LONG       = 3,
    MAX_MID        = 7,        /* longest match in the two-byte form          */
    MIN_SUPER      = 8,
    MAX_SUPER      = 8 + 255,
    HASH_BITS      = 16,
    CHAIN_LIMIT    = 512
};

struct Choice {
    int len;       /* 0 = literal */
    int dist;
};

/* ---- decoder, mirrors the game's LZNP_Decode ---------------------------- */
static bool decode(const std::vector<u8> &src, std::vector<u8> &dst)
{
    size_t ip = 0;
    unsigned flags = 0;
    dst.clear();
    for (;;) {
        if (((flags >>= 1) & 0xff00) == 0) {
            if (ip >= src.size()) return false;
            flags = src[ip++] | 0xff00;
        }
        if (!(flags & 1)) {
            if (ip >= src.size()) return false;
            dst.push_back(src[ip++]);
        } else {
            if (ip >= src.size()) return false;
            int i = src[ip++], j;
            if (i >= 0x60) {
                i = 0x100 - i;
                j = 2;
            } else {
                j = i >> 4;
                if (ip >= src.size()) return false;
                i = ((i & 0x0f) << 8) | src[ip++];
                if (i == 0) return true;
                if (j != 5) {
                    j += 3;
                } else {
                    if (ip >= src.size()) return false;
                    j = 8 + src[ip++];
                }
            }
            if ((size_t)i > dst.size()) return false;
            for (; j > 0; --j) dst.push_back(dst[dst.size() - i]);
        }
    }
}

/* ---- encoder ------------------------------------------------------------ */
static void compress(const std::vector<u8> &in, std::vector<u8> &out)
{
    const int n = (int)in.size();
    std::vector<int> cost(n + 1, 0x3fffffff);
    std::vector<Choice> how(n + 1);
    std::vector<int> head(1 << HASH_BITS, -1), prev(n > 0 ? n : 1, -1);

    cost[0] = 0;

    auto hash3 = [&](int p) -> unsigned {
        return ((in[p] << 8) ^ (in[p + 1] << 4) ^ in[p + 2] ^ (in[p + 2] << 11))
               & ((1 << HASH_BITS) - 1);
    };

    /* Forward pass: cost[p] is final when the pass reaches p, because every edge
     * goes from a smaller position to a larger one. */
    for (int p = 0; p < n; ++p) {
        if (cost[p] == 0x3fffffff) continue;
        int base = cost[p];

        /* literal: 1 flag bit + 8 bits */
        if (base + 9 < cost[p + 1]) {
            cost[p + 1] = base + 9;
            how[p + 1].len = 0;
            how[p + 1].dist = 0;
        }

        /* two-byte match at short distance: 1 + 8 bits */
        if (p + 2 <= n) {
            int lim = p < MAX_SHORT_DIST ? p : MAX_SHORT_DIST;
            for (int d = 1; d <= lim; ++d) {
                if (in[p - d] == in[p] && in[p - d + 1] == in[p + 1]) {
                    if (base + 9 < cost[p + 2]) {
                        cost[p + 2] = base + 9;
                        how[p + 2].len = 2;
                        how[p + 2].dist = d;
                    }
                    break;
                }
            }
        }

        /* longer matches via the hash chain */
        if (p + 3 <= n) {
            int bestLen = 0, bestDist = 0;
            int maxLen = n - p < MAX_SUPER ? n - p : MAX_SUPER;
            int cand = head[hash3(p)];
            int steps = 0;
            while (cand >= 0 && p - cand <= MAX_DIST && steps++ < CHAIN_LIMIT) {
                int l = 0;
                while (l < maxLen && in[cand + l] == in[p + l]) ++l;
                if (l > bestLen) {
                    bestLen = l;
                    bestDist = p - cand;
                    if (l == maxLen) break;
                }
                cand = prev[cand];
            }
            if (bestLen >= MIN_LONG) {
                for (int l = MIN_LONG; l <= bestLen; ++l) {
                    int c = base + (l <= MAX_MID ? 17 : 25);
                    if (c < cost[p + l]) {
                        cost[p + l] = c;
                        how[p + l].len = l;
                        how[p + l].dist = bestDist;
                    }
                }
            }
        }

        /* insert p into the hash chains */
        if (p + 3 <= n) {
            unsigned h = hash3(p);
            prev[p] = head[h];
            head[h] = p;
        }
    }

    /* Walk back to recover the path. */
    std::vector<Choice> path;
    for (int p = n; p > 0;) {
        Choice c = how[p];
        path.push_back(c);
        p -= c.len ? c.len : 1;
    }

    /* Emit. */
    out.clear();
    size_t ctrlPos = 0;
    int bitCount = 8;       /* forces a new control byte for the first item */
    auto startItem = [&](bool isMatch) {
        if (bitCount == 8) {
            ctrlPos = out.size();
            out.push_back(0);
            bitCount = 0;
        }
        if (isMatch) out[ctrlPos] |= (u8)(1 << bitCount);
        ++bitCount;
    };

    int p = 0;
    for (size_t k = path.size(); k-- > 0;) {
        const Choice &c = path[k];
        if (c.len == 0) {
            startItem(false);
            out.push_back(in[p]);
            p += 1;
        } else {
            startItem(true);
            if (c.len == 2) {
                out.push_back((u8)(0x100 - c.dist));
            } else if (c.len <= MAX_MID) {
                out.push_back((u8)(((c.len - 3) << 4) | (c.dist >> 8)));
                out.push_back((u8)(c.dist & 0xff));
            } else {
                out.push_back((u8)((5 << 4) | (c.dist >> 8)));
                out.push_back((u8)(c.dist & 0xff));
                out.push_back((u8)(c.len - MIN_SUPER));
            }
            p += c.len;
        }
    }
    /* terminator: a match with distance zero */
    startItem(true);
    out.push_back(0);
    out.push_back(0);
}

static bool readFile(const char *name, std::vector<u8> &data)
{
    FILE *f = fopen(name, "rb");
    if (!f) return false;
    u8 buf[65536];
    size_t got;
    data.clear();
    while ((got = fread(buf, 1, sizeof buf, f)) > 0) data.insert(data.end(), buf, buf + got);
    fclose(f);
    return true;
}

static bool writeFile(const char *name, const std::vector<u8> &data)
{
    FILE *f = fopen(name, "wb");
    if (!f) return false;
    bool ok = data.empty() || fwrite(&data[0], 1, data.size(), f) == data.size();
    return fclose(f) == 0 && ok;
}

int main(int argc, char **argv)
{
    bool dec = false, verbose = false;
    const char *names[2] = { 0, 0 };
    int nn = 0;

    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] == '-' && argv[i][1] != 0) {
            if (argv[i][1] == 'd' || argv[i][1] == 'D') dec = true;
            else if (argv[i][1] == 'v' || argv[i][1] == 'V') verbose = true;
            /* -Q and anything else: accepted and ignored */
        } else if (nn < 2) {
            names[nn++] = argv[i];
        }
    }
    if (nn != 2) {
        fprintf(stderr, "usage: lznp [-Q] [-v] [-d] <input> <output>\n");
        return 1;
    }

    std::vector<u8> in, out;
    if (!readFile(names[0], in)) {
        fprintf(stderr, "lznp: cannot read %s\n", names[0]);
        return 1;
    }
    if (dec) {
        if (!decode(in, out)) {
            fprintf(stderr, "lznp: %s is not a valid LZNP stream\n", names[0]);
            return 1;
        }
    } else {
        compress(in, out);
        std::vector<u8> check;
        if (!decode(out, check) || check != in) {
            fprintf(stderr, "lznp: internal error, round trip failed for %s\n", names[0]);
            return 2;
        }
    }
    if (!writeFile(names[1], out)) {
        fprintf(stderr, "lznp: cannot write %s\n", names[1]);
        return 1;
    }
    if (verbose) printf("%s: %lu -> %lu bytes\n", names[0], (unsigned long)in.size(), (unsigned long)out.size());
    return 0;
}

/*
 * wii_memcard.cpp
 *
 * Memory card replacement. The game's save code expects a PlayStation card
 * with the asynchronous libmcrd calls, so this keeps a "card" in the folder
 * sd:/supersponge/saves/ with one file per save. Only slot 1 exists.
 *
 * Each call does its work immediately and parks the result. MemCardSync()
 * hands that result back once, the way the real library reports a command
 * that just finished, and returns -1 when nothing is pending.
 */

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>

#include <libmcrd.h>

#define SAVE_DIR   "sd:/supersponge/saves/"
#define BLOCK_SIZE 8192

namespace {

bool s_pending;
long s_pendingCmd;
long s_pendingResult;

enum { CMD_EXIST = 1, CMD_ACCEPT, CMD_READ, CMD_WRITE };

void park(long cmd, long result)
{
    s_pending = true;
    s_pendingCmd = cmd;
    s_pendingResult = result;
}

bool haveCard(long chan)
{
    return chan == 0;
}

/* FAT is picky about some characters that card file names may contain. */
void savePath(const char *name, char *out, size_t size)
{
    size_t n = snprintf(out, size, "%s", SAVE_DIR);
    for (; *name && n + 1 < size; ++name) {
        char c = *name;
        bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                  (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.';
        out[n++] = ok ? c : '_';
    }
    out[n] = 0;
}

void ensureDir(void)
{
    mkdir("sd:/supersponge", 0777);
    mkdir("sd:/supersponge/saves", 0777);
}

}   // namespace

extern "C" {

void MemCardInit(long val)  { (void)val; ensureDir(); }
void MemCardEnd(void)       {}
void MemCardStart(void)     {}
void MemCardStop(void)      {}
void MemCardClose(void)     {}

long MemCardExist(long chan)
{
    park(CMD_EXIST, haveCard(chan) ? McErrNone : McErrCardNotExist);
    return 1;
}

long MemCardAccept(long chan)
{
    park(CMD_ACCEPT, haveCard(chan) ? McErrNone : McErrCardNotExist);
    return 1;
}

long MemCardSync(long mode, long *cmds, long *rslt)
{
    (void)mode;
    if (!s_pending) {
        if (cmds) *cmds = 0;
        if (rslt) *rslt = 0;
        return -1;
    }
    s_pending = false;
    if (cmds) *cmds = s_pendingCmd;
    if (rslt) *rslt = s_pendingResult;
    return 1;
}

long MemCardOpen(long chan, char *file, long flag)
{
    (void)chan; (void)file; (void)flag;
    return McErrNone;
}

long MemCardReadData(unsigned long *adrs, long ofs, long bytes)
{
    (void)adrs; (void)ofs; (void)bytes;
    return McErrNone;
}

long MemCardReadFile(long chan, char *file, unsigned long *buf, long offset, long bytes)
{
    if (!haveCard(chan)) { park(CMD_READ, McErrCardNotExist); return 1; }

    char path[160];
    savePath(file, path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (!f) { park(CMD_READ, McErrFileNotExist); return 1; }

    memset(buf, 0, (size_t)bytes);
    fseek(f, offset, SEEK_SET);
    fread(buf, 1, (size_t)bytes, f);
    fclose(f);
    park(CMD_READ, McErrNone);
    return 1;
}

long MemCardWriteFile(long chan, char *file, unsigned long *buf, long offset, long bytes)
{
    if (!haveCard(chan)) { park(CMD_WRITE, McErrCardNotExist); return 1; }

    char path[160];
    savePath(file, path, sizeof(path));
    FILE *f = fopen(path, "r+b");
    if (!f) { park(CMD_WRITE, McErrFileNotExist); return 1; }

    fseek(f, offset, SEEK_SET);
    size_t done = fwrite(buf, 1, (size_t)bytes, f);
    fflush(f);
    fclose(f);
    park(CMD_WRITE, done == (size_t)bytes ? McErrNone : McErrBlockFull);
    return 1;
}

long MemCardCreateFile(long chan, char *file, long blocks)
{
    if (!haveCard(chan)) return McErrCardNotExist;
    ensureDir();

    char path[160];
    savePath(file, path, sizeof(path));

    FILE *f = fopen(path, "rb");
    if (f) { fclose(f); return McErrAlreadyExist; }

    f = fopen(path, "wb");
    if (!f) return McErrBlockFull;

    static unsigned char zeros[512];
    for (long i = 0; i < blocks * BLOCK_SIZE / 512; i++)
        fwrite(zeros, 1, sizeof(zeros), f);
    fclose(f);
    return McErrNone;
}

long MemCardDeleteFile(long chan, char *file)
{
    if (!haveCard(chan)) return McErrCardNotExist;
    char path[160];
    savePath(file, path, sizeof(path));
    return unlink(path) == 0 ? McErrNone : McErrFileNotExist;
}

long MemCardFormat(long chan)
{
    if (!haveCard(chan)) return McErrCardNotExist;
    ensureDir();
    return McErrNone;
}

long MemCardUnformat(long chan)
{
    return haveCard(chan) ? McErrNone : McErrCardNotExist;
}

long MemCardGetDirentry(long chan, char *name, struct DIRENTRY *dir, long *files, long ofs, long max)
{
    (void)name;
    if (files) *files = 0;
    if (!haveCard(chan)) return McErrCardNotExist;
    ensureDir();

    DIR *d = opendir(SAVE_DIR);
    if (!d) return McErrNotFormat;

    long count = 0, skipped = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && count < max) {
        if (e->d_name[0] == '.') continue;
        if (skipped++ < ofs) continue;

        char path[160];
        snprintf(path, sizeof(path), "%s%s", SAVE_DIR, e->d_name);
        struct stat st;
        if (stat(path, &st) != 0) continue;

        memset(&dir[count], 0, sizeof(dir[count]));
        strncpy(dir[count].name, e->d_name, sizeof(dir[count].name) - 1);
        dir[count].size = (long)(((st.st_size + BLOCK_SIZE - 1) / BLOCK_SIZE) * BLOCK_SIZE);
        count++;
    }
    closedir(d);
    if (files) *files = count;
    return McErrNone;
}

}   // extern "C"

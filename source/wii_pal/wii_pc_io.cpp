/*
 * wii_pc_io.cpp
 *
 * The game reads its data through the debugger's "PC file" calls (PCopen,
 * PCread, ...). Here they read from the SD card: the path the game asks for,
 * for example out\USA\DEBUG\version\PC\BigLump.Bin, is reduced to its file name
 * and looked up in sd:/supersponge/.
 */

#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

#define WII_DATA_DIR "sd:/supersponge/"

extern "C" int wii_sd_mounted(void);   /* wii_boot.cpp */

extern "C" {

int PCinit(void)
{
    return 0;
}

int PCcreat(char *name, int perms)
{
    (void)name;
    (void)perms;
    return -1;
}

int PCopen(char *name, int flags, int perms)
{
    (void)flags;
    (void)perms;

    const char *base = name;
    for (const char *p = name; *p; ++p)
        if (*p == '\\' || *p == '/')
            base = p + 1;

    char path[160];
    snprintf(path, sizeof(path), "%s%s", WII_DATA_DIR, base);

    int fd = open(path, O_RDONLY);
    if (fd < 0)
    {
        static bool s_reported;
        if (!s_reported)
        {
            s_reported = true;
            printf("Cannot open %s (SD card %s).\n"
                   "Copy BIGLUMP.BIN to sd:/supersponge/ and restart.\n",
                   path, wii_sd_mounted() ? "mounted" : "not found");
            sleep(10);
        }
    }
    return fd;
}

int PCclose(int fd)
{
    return fd < 0 ? -1 : close(fd);
}

int PCread(int fd, char *buf, int len)
{
    return fd < 0 ? -1 : (int)read(fd, buf, (size_t)len);
}

int PCwrite(int fd, char *buf, int len)
{
    (void)fd;
    (void)buf;
    (void)len;
    return -1;
}

int PClseek(int fd, int offset, int mode)
{
    if (fd < 0) return -1;
    return (int)lseek(fd, (off_t)offset, mode);
}

}   /* extern "C" */

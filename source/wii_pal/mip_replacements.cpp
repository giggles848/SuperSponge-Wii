/*
 * mip_replacements.cpp
 *
 * C++ versions of the routines the original game kept in MIPS assembly
 * (.mip files), plus the link-time data the PlayStation linker script used
 * to supply.
 */

#include <string.h>

#include "system/types.h"
#include "system/lnkopt.h"

extern "C" {

/* utils/replace.mip */
void MCmemcpy(void *Dst, void *Src, int Length)
{
    memcpy(Dst, Src, (size_t)Length);
}

/* utils/mathmip.mip: 20.12 fixed-point multiply. */
s32 FixedMul(s32 a, s32 b)
{
    return (s32)(((long long)a * (long long)b) >> 12);
}

/* system/gp.mip: the PlayStation global pointer register has no counterpart. */
void SaveGP(void)          {}
u32  ReloadGP(void)        { return 0; }
void SetGP(u32 GpVal)      { (void)GpVal; }

/* system/except_a.mip: the MIPS exception handler is not used. */
void install_exc(void)     {}
void uninstall_exc(void)   {}

}   /* extern "C" */

/* system/lnkopt.mip: memory layout. The game's allocator takes one block. */
enum { WII_GAME_HEAP_SIZE = 12 * 1024 * 1024 };
static u8 s_gameHeap[WII_GAME_HEAP_SIZE] __attribute__((aligned(32)));

LNK_OPTS OPT_LinkerOpts =
{
    WII_GAME_HEAP_SIZE,         /* RamSize          */
    16 * 1024,                  /* StackSize        */
    0,                          /* OrgAddress       */
    s_gameHeap,                 /* FreeMemAddress   */
    WII_GAME_HEAP_SIZE,         /* FreeMemSize      */
    FS_PC,                      /* FileSystem       */
    DK_CLIMAX,                  /* DevKit           */
    0,                          /* extraCtorsSize   */
    0                           /* extraCtorsAddress*/
};

/* system/except.h: the exception handler's saved-register area. Nothing fills
 * it on the Wii, but the crash screen still reads from it. */
static int s_regArea[64];
int *reg_lst = s_regArea;

/* system/<version>/<territory>/<file system>/info.mip: strings shown on the
 * debug screen. */
char INF_Version[]    = "DEBUG";
char INF_Territory[]  = "USA";
char INF_FileSystem[] = "PC";

/* Stand-in for the PlayStation's 1 KB scratchpad at 0x1f800000. The game keeps
 * transformed vertices and file-read state in it. */
extern "C" {
unsigned char g_scratchRam[65536] __attribute__((aligned(32)));
}

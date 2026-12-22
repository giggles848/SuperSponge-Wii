/*
 * wii_screens.cpp
 *
 * The screens are 512x256 RGBA images on the SD card (the game's own drawing
 * resolution), so they are scaled to the television exactly like game frames.
 * If an image is missing, the notice is skipped and HOME quits straight away.
 */

#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>

#include "gpu_gx.h"
#include "wii_screens.h"

extern "C" int wii_gpu_ready(void);     /* gpu_soft.cpp */
extern "C" void wii_rumble_off(void);   /* wii_input.cpp */

#define IMG_W 512
#define IMG_H 256

static unsigned long long s_promptUs;

enum { IN_CONFIRM = 1, IN_BACK = 2, IN_LEFT = 4, IN_RIGHT = 8, IN_HOME = 16 };

/* Buttons currently held, with the Wii remote held sideways. */
static unsigned int readInput(void)
{
    unsigned int in = 0;

    WPAD_ScanPads();
    PAD_ScanPads();
    const u32 b = WPAD_ButtonsHeld(WPAD_CHAN_0);
    const u16 g = PAD_ButtonsHeld(0);

    if ((b & (WPAD_BUTTON_2 | WPAD_CLASSIC_BUTTON_A)) || (g & PAD_BUTTON_A))  in |= IN_CONFIRM;
    if ((b & (WPAD_BUTTON_1 | WPAD_CLASSIC_BUTTON_B)) || (g & PAD_BUTTON_B))  in |= IN_BACK;
    /* Sideways grip: the pad's Up arrow points left, Down points right. */
    if ((b & (WPAD_BUTTON_UP | WPAD_CLASSIC_BUTTON_LEFT)) || (g & PAD_BUTTON_LEFT))    in |= IN_LEFT;
    if ((b & (WPAD_BUTTON_DOWN | WPAD_CLASSIC_BUTTON_RIGHT)) || (g & PAD_BUTTON_RIGHT)) in |= IN_RIGHT;
    if (b & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) in |= IN_HOME;
    return in;
}

/* Keeps a button used on one of these screens from reaching the game. */
static void waitForRelease(void)
{
    while (readInput())
        VIDEO_WaitVSync();
}

/* Reads an image and rearranges it into GX RGBA8 tiles: each 4x4 block holds
 * 16 alpha/red pairs followed by 16 green/blue pairs. */
static void *loadImage(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;

    const size_t size = IMG_W * IMG_H * 4;
    u8 *raw = (u8 *)malloc(size);
    u8 *tex = (u8 *)memalign(32, size);
    if (!raw || !tex || fread(raw, 1, size, f) != size)
    {
        free(raw);
        free(tex);
        fclose(f);
        return NULL;
    }
    fclose(f);

    u8 *out = tex;
    for (int ty = 0; ty < IMG_H; ty += 4)
        for (int tx = 0; tx < IMG_W; tx += 4, out += 64)
            for (int i = 0; i < 16; i++)
            {
                const u8 *p = raw + ((ty + i / 4) * IMG_W + tx + i % 4) * 4;
                out[i * 2]      = p[3];
                out[i * 2 + 1]  = p[0];
                out[32 + i * 2] = p[1];
                out[33 + i * 2] = p[2];
            }
    free(raw);
    DCFlushRange(tex, size);
    return tex;
}

void wii_notice_screen(void)
{
    if (!wii_gpu_ready()) return;
    void *img = loadImage("sd:/supersponge/notice.img");
    if (!img) return;

    PAD_Init();
    WPAD_Init();
    wii_take_reset();

    int quit = 0;
    for (;;)
    {
        gx_overlay(img, 0);
        VIDEO_WaitVSync();
        const unsigned int in = readInput();
        if ((in & IN_HOME) || wii_take_reset()) { quit = 1; break; }
        if (in & IN_CONFIRM) break;
    }
    if (quit) wii_return_to_menu();
    waitForRelease();
    free(img);
}

int wii_quit_prompt(void)
{
    if (!wii_gpu_ready()) return 1;
    void *no  = loadImage("sd:/supersponge/quit_no.img");
    void *yes = loadImage("sd:/supersponge/quit_yes.img");
    if (!no || !yes)
    {
        free(no);
        free(yes);
        return 1;
    }

    const u64 start = gettime();
    wii_rumble_off();
    gx_hold_frame();

    int choice = 0, answer = -1;
    unsigned int prev = readInput();    /* HOME is still down here */
    while (answer < 0)
    {
        gx_overlay(choice ? yes : no, 1);
        VIDEO_WaitVSync();
        const unsigned int in = readInput();
        const unsigned int pressed = in & ~prev;
        prev = in;

        if (pressed & IN_LEFT)    choice = 0;
        if (pressed & IN_RIGHT)   choice = 1;
        if (pressed & IN_CONFIRM) answer = choice;
        if (pressed & (IN_BACK | IN_HOME)) answer = 0;
    }

    if (!answer)
    {
        waitForRelease();
        gx_overlay(NULL, 2);            /* put the paused frame back */
        VIDEO_WaitVSync();
        wii_take_reset();
    }
    free(no);
    free(yes);
    s_promptUs += ticks_to_microsecs(gettime() - start);
    return answer;
}

unsigned long long wii_prompt_us(void)
{
    return s_promptUs;
}

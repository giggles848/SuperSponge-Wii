/*
 * wii_boot.cpp
 *
 * Console start-up for the Wii build. libogc leaves video, the SD card and the
 * controllers uninitialized, and the game's main() expects the PlayStation BIOS
 * to have done the equivalent already. This file runs before main() through a
 * constructor and sets up a text console on the framebuffer so printf() output is
 * visible and mounts the SD card. The controllers are started later, by
 * wii_pads_init().
 *
 * HOME on a Wii remote, Classic Controller or Wii U Pro Controller, or the
 * console's RESET button, asks for confirmation and then returns to the Wii
 * Menu.
 */

#include <stdio.h>
#include <stdlib.h>
#include <gccore.h>
#include <fat.h>

#include "wii_pads.h"
#include "wii_screens.h"

extern "C" void wii_rumble_off(void);       /* wii_input.cpp */
extern "C" void wii_rumble_watchdog(void);

static void          *s_xfb    = NULL;
static GXRModeObj    *s_rmode  = NULL;
static bool           s_sdOk   = false;
static volatile bool  s_resetPressed = false;

/* The reset callback runs in interrupt context, so it only raises a flag. Its
 * signature differs between libogc releases; overload resolution picks the one
 * that SYS_SetResetCallback() expects. */
static inline void onReset(void)              { s_resetPressed = true; }
static inline void onReset(u32, void *)       { s_resetPressed = true; }

static void returnToWiiMenu(void)
{
    wii_rumble_off();
    AUDIO_StopDMA();
    VIDEO_SetBlack(TRUE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    SYS_ResetSystem(SYS_RETURNTOMENU, 0, 0);
}

void wii_return_to_menu(void)
{
    returnToWiiMenu();
}

int wii_take_reset(void)
{
    const int pressed = s_resetPressed ? 1 : 0;
    s_resetPressed = false;
    return pressed;
}

static void checkExitButtons(void)
{
    const unsigned int held = wii_pads_read();
    const int reset = wii_take_reset();
    if (reset || (held & WII_PADS_HOME))
    {
        if (wii_quit_prompt())
            returnToWiiMenu();
    }
}

extern "C" {

/* Blocks until the next vertical blank. psyq_stubs.cpp calls this from VSync(). */
void wii_wait_vsync(void)
{
    VIDEO_WaitVSync();
    wii_rumble_watchdog();
    checkExitButtons();
}

void *wii_get_xfb(int *width, int *height)
{
    if (!s_xfb || !s_rmode) return NULL;
    *width  = s_rmode->fbWidth;
    *height = s_rmode->xfbHeight;
    return s_xfb;
}

void *wii_get_rmode(void)
{
    return s_rmode;
}

int wii_sd_mounted(void)
{
    return s_sdOk ? 1 : 0;
}

static void wii_boot(void) __attribute__((constructor(101)));

static void wii_boot(void)
{
    VIDEO_Init();
    // Controllers are started later by wii_pads_init().
    SYS_SetResetCallback(onReset);

    s_rmode = VIDEO_GetPreferredMode(NULL);
    s_xfb   = MEM_K0_TO_K1(SYS_AllocateFramebuffer(s_rmode));

    console_init(s_xfb, 20, 20, s_rmode->fbWidth, s_rmode->xfbHeight,
                 s_rmode->fbWidth * VI_DISPLAY_PIX_SZ);

    VIDEO_Configure(s_rmode);
    VIDEO_SetNextFramebuffer(s_xfb);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (s_rmode->viTVMode & VI_NON_INTERLACE)
        VIDEO_WaitVSync();

    printf("\x1b[2;0H");
    printf("SuperSponge Wii port\n");

    s_sdOk = fatInitDefault();
    printf("SD card: %s\n", s_sdOk ? "mounted" : "NOT FOUND");
}

}   /* extern "C" */

/*
 * wii_buttons.cpp
 *
 * Replaces the PlayStation button graphics in the game's main sprite bank with
 * Wii Remote icons, following the mapping in wii_input.cpp. The bank is patched
 * in video memory after it loads, so the game data on the SD card is unchanged.
 */

#include "system\global.h"
#include "gfx\sprbank.h"
#include <sprites.h>

#include "wii_button_art.h"

extern "C" void wii_vram_write_4bit(int tpx, int tpy, int u, int v, int slotW, int slotH,
                                    int w, int h, const unsigned char *pix,
                                    int clutX, int clutY, const unsigned short *pal);

void wii_patch_button_icons(sFrameHdr *frames)
{
    for (unsigned int i = 0; i < sizeof(kButtonArt) / sizeof(kButtonArt[0]); i++)
    {
        const ButtonArt &a = kButtonArt[i];
        sFrameHdr *f = &frames[a.frame];
        if (f->Rotated || a.w > f->W || a.h > f->H) continue;

        wii_vram_write_4bit((f->TPage & 15) * 64, ((f->TPage >> 4) & 1) * 256, f->U, f->V,
                            f->W, f->H, a.w, a.h, a.pix,
                            (f->Clut & 63) * 16, f->Clut >> 6, kButtonPalette);
        f->W = a.w;
        f->H = a.h;
        f->XOfs += a.dx;
    }
}

/*
 * gpu_gx.h
 *
 * Hardware (GX) drawing back end for the Wii build. gpu_soft.cpp keeps the
 * PlayStation drawing state and a 1024x512 VRAM image for texture data and
 * hands every primitive to these functions when GX is active.
 *
 * Screen coordinates passed in are in PlayStation pixels, relative to the
 * corner of the current draw area.
 */

#ifndef GPU_GX_H
#define GPU_GX_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GxVtx
{
    int x, y;
    int u, v;
    int r, g, b;
} GxVtx;

/* Returns 1 when GX is ready. vram is the 1024x512 16-bit texture memory. */
int  gx_init(const unsigned short *vram);

/* Size of the visible PlayStation screen, e.g. 320x240. */
void gx_set_screen(int w, int h);

/* Clip rectangle (inclusive), relative to the draw area corner. */
void gx_set_clip(int x0, int y0, int x1, int y1);

/* Triangle (n = 3) or quad (n = 4, PlayStation vertex order). abr is the
 * semi-transparency mode 0..3. */
void gx_poly(const GxVtx *v, int n, int textured, int semi, int raw, int abr,
             unsigned int tpage, int clutX, int clutY);

void gx_line(int x0, int y0, int r0, int g0, int b0,
             int x1, int y1, int r1, int g1, int b1, int semi, int abr);

void gx_flat_rect(int x, int y, int w, int h, int r, int g, int b);

/* A VRAM rectangle was written; cached textures that overlap it are dropped. */
void gx_vram_dirty(int x, int y, int w, int h);

/* Draw VRAM pixels (vx, vy, w, h) as an opaque image at screen (sx, sy). */
void gx_blit(int vx, int vy, int w, int h, int sx, int sy);

/* Draw a movie frame (GX_TF_RGB565, 4x4 tiled, 32-byte aligned) over the whole screen. */
void gx_video_frame(const unsigned short *tiled, int w, int h);

/* Full-screen Wii-only images (512x256, GX RGBA8). mode 0: the image alone;
 * 1: over a dimmed copy of the held frame; 2: the held frame alone. */
void gx_hold_frame(void);
void gx_overlay(const void *tex, int mode);

/* Copy the finished frame to the video output. */
void gx_present(int dispOn);

#ifdef __cplusplus
}
#endif

#endif

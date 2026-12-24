/*
 * Ra OS — HDMI 32-bpp Framebuffer Driver (via VideoCore Mailbox)
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_FB_H
#define RA_FB_H

#include "ra/types.h"

/* Default MVP HDMI resolution (1024x768 @ 32 bpp) */
#define RA_FB_DEFAULT_WIDTH  1024U
#define RA_FB_DEFAULT_HEIGHT 768U

typedef struct {
    uint32_t *pixels;       /* ARM physical pointer to linear framebuffer */
    uint32_t  width;
    uint32_t  height;
    uint32_t  pitch_bytes;
    uint32_t  pitch_pixels;
    uint32_t  size_bytes;
    bool      is_rgb;       /* true = RGB, false = BGR */
    bool      ready;
} ra_fb_info_t;

/* Initialize HDMI framebuffer at requested resolution (32 bpp) */
bool fb_init(uint32_t width, uint32_t height);

/* Access active framebuffer descriptor */
const ra_fb_info_t *fb_get_info(void);

/* Convert 8-bit R,G,B components to the active framebuffer pixel format */
uint32_t fb_rgb(uint8_t r, uint8_t g, uint8_t b);

/* Low-level pixel and shape drawing primitives */
void     fb_put_pixel(int32_t x, int32_t y, uint32_t color);
uint32_t fb_get_pixel(int32_t x, int32_t y);
void     fb_fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
void     fb_draw_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
void     fb_draw_hline(int32_t x, int32_t y, int32_t w, uint32_t color);
void     fb_draw_vline(int32_t x, int32_t y, int32_t h, uint32_t color);
void     fb_clear(uint32_t color);

#endif /* RA_FB_H */

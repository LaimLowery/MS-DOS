/*
 * Ra OS — HDMI 32-bpp Framebuffer Driver (VideoCore IV Mailbox)
 * Target: Raspberry Pi 3 Model B+ (BCM2837B0)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Didactic notes:
 * - VideoCore returns the framebuffer address in GPU bus space (usually with
 *   bits [31:30] set to 0xC0000000 or 0x40000000). Masking with 0x3FFFFFFF
 *   converts it to the ARM physical address mapped in our MMU's Normal
 *   Non-Cacheable region (0x38000000..0x3EFFFFFF) for zero-tearing writes.
 */

#include "ra/fb.h"
#include "ra/mailbox.h"

static ra_fb_info_t g_fb;

bool fb_init(uint32_t width, uint32_t height)
{
    g_fb.ready = false;

    mbox_buffer[0]  = 35 * 4;
    mbox_buffer[1]  = MBOX_REQUEST;

    /* Tag 1: Set physical display width & height */
    mbox_buffer[2]  = MBOX_TAG_SET_PHYS_WH;
    mbox_buffer[3]  = 8;
    mbox_buffer[4]  = 8;
    mbox_buffer[5]  = width;
    mbox_buffer[6]  = height;

    /* Tag 2: Set virtual buffer width & height */
    mbox_buffer[7]  = MBOX_TAG_SET_VIRT_WH;
    mbox_buffer[8]  = 8;
    mbox_buffer[9]  = 8;
    mbox_buffer[10] = width;
    mbox_buffer[11] = height;

    /* Tag 3: Set virtual offset (0, 0) */
    mbox_buffer[12] = MBOX_TAG_SET_VIRT_OFFSET;
    mbox_buffer[13] = 8;
    mbox_buffer[14] = 8;
    mbox_buffer[15] = 0;
    mbox_buffer[16] = 0;

    /* Tag 4: Set color depth to 32 bits per pixel */
    mbox_buffer[17] = MBOX_TAG_SET_DEPTH;
    mbox_buffer[18] = 4;
    mbox_buffer[19] = 4;
    mbox_buffer[20] = 32;

    /* Tag 5: Request RGB pixel order (1 = RGB, 0 = BGR) */
    mbox_buffer[21] = MBOX_TAG_SET_PIXEL_ORDER;
    mbox_buffer[22] = 4;
    mbox_buffer[23] = 4;
    mbox_buffer[24] = 1;

    /* Tag 6: Allocate framebuffer aligned to 4096 bytes */
    mbox_buffer[25] = MBOX_TAG_ALLOC_FB;
    mbox_buffer[26] = 8;
    mbox_buffer[27] = 8;
    mbox_buffer[28] = 4096; /* Request: alignment; Response: GPU bus address */
    mbox_buffer[29] = 0;    /* Response: buffer size in bytes */

    /* Tag 7: Query line pitch in bytes */
    mbox_buffer[30] = MBOX_TAG_GET_PITCH;
    mbox_buffer[31] = 4;
    mbox_buffer[32] = 4;
    mbox_buffer[33] = 0;

    mbox_buffer[34] = MBOX_TAG_END;

    if (!mailbox_call(MBOX_CH_PROP)) {
        return false;
    }

    uint32_t gpu_addr = mbox_buffer[28];
    uint32_t fb_size  = mbox_buffer[29];
    uint32_t pitch    = mbox_buffer[33];

    if (gpu_addr == 0 || pitch == 0 || mbox_buffer[20] != 32) {
        return false;
    }

    /* Translate VideoCore bus address to ARM physical address */
    uintptr_t phys_addr = (uintptr_t)(gpu_addr & 0x3FFFFFFFU);

    g_fb.pixels       = (uint32_t *)phys_addr;
    g_fb.width        = mbox_buffer[5];
    g_fb.height       = mbox_buffer[6];
    g_fb.pitch_bytes  = pitch;
    g_fb.pitch_pixels = pitch / 4U;
    g_fb.size_bytes   = fb_size;
    g_fb.is_rgb       = (mbox_buffer[24] == 1U);
    g_fb.ready        = true;
    return true;
}

const ra_fb_info_t *fb_get_info(void)
{
    return &g_fb;
}

uint32_t fb_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    if (g_fb.is_rgb) {
        /* Little-endian memory layout [R, G, B, 0xFF] -> 0xFFBBGGRR */
        return 0xFF000000U | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
    }
    /* Little-endian BGR layout [B, G, R, 0xFF] -> 0xFFRRGGBB */
    return 0xFF000000U | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

void fb_put_pixel(int32_t x, int32_t y, uint32_t color)
{
    if (!g_fb.ready) {
        return;
    }
    if (x < 0 || y < 0 || (uint32_t)x >= g_fb.width || (uint32_t)y >= g_fb.height) {
        return;
    }
    g_fb.pixels[(uint32_t)y * g_fb.pitch_pixels + (uint32_t)x] = color;
}

uint32_t fb_get_pixel(int32_t x, int32_t y)
{
    if (!g_fb.ready) {
        return 0;
    }
    if (x < 0 || y < 0 || (uint32_t)x >= g_fb.width || (uint32_t)y >= g_fb.height) {
        return 0;
    }
    return g_fb.pixels[(uint32_t)y * g_fb.pitch_pixels + (uint32_t)x];
}

void fb_fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color)
{
    if (!g_fb.ready || w <= 0 || h <= 0) {
        return;
    }

    int32_t x0 = RA_MAX(x, 0);
    int32_t y0 = RA_MAX(y, 0);
    int32_t x1 = RA_MIN(x + w, (int32_t)g_fb.width);
    int32_t y1 = RA_MIN(y + h, (int32_t)g_fb.height);

    if (x0 >= x1 || y0 >= y1) {
        return;
    }

    for (int32_t py = y0; py < y1; py++) {
        uint32_t *row = g_fb.pixels + (uint32_t)py * g_fb.pitch_pixels + (uint32_t)x0;
        int32_t count = x1 - x0;
        for (int32_t i = 0; i < count; i++) {
            row[i] = color;
        }
    }
}

void fb_draw_hline(int32_t x, int32_t y, int32_t w, uint32_t color)
{
    fb_fill_rect(x, y, w, 1, color);
}

void fb_draw_vline(int32_t x, int32_t y, int32_t h, uint32_t color)
{
    fb_fill_rect(x, y, 1, h, color);
}

void fb_draw_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    fb_draw_hline(x, y, w, color);
    fb_draw_hline(x, y + h - 1, w, color);
    fb_draw_vline(x, y, h, color);
    fb_draw_vline(x + w - 1, y, h, color);
}

void fb_clear(uint32_t color)
{
    if (!g_fb.ready) {
        return;
    }
    fb_fill_rect(0, 0, (int32_t)g_fb.width, (int32_t)g_fb.height, color);
}

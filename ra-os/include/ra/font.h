/*
 * Ra OS — Embedded 8x16 Monospace Bitmap Font (Zero External Dependencies)
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_FONT_H
#define RA_FONT_H

#include "ra/types.h"

#define RA_FONT_WIDTH  8U
#define RA_FONT_HEIGHT 16U

/* Return pointer to 16-byte glyph bitmap for ASCII character c */
const uint8_t *font8x16_glyph(char c);

/* Draw a single character at pixel coordinates (x, y) */
void font8x16_draw_char(int32_t x, int32_t y, char c, uint32_t fg, uint32_t bg, bool opaque_bg);

/* Draw a NUL-terminated string at pixel coordinates (x, y) */
void font8x16_draw_string(int32_t x, int32_t y, const char *s, uint32_t fg, uint32_t bg, bool opaque_bg);

#endif /* RA_FONT_H */

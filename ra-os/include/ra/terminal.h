/*
 * Ra OS — Native Terminal Emulator (Konsole / xfce4-terminal Inspired)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Features:
 *   - In-memory cell matrix (character + foreground color + background color + attrs)
 *   - ANSI / VT100 CSI escape sequence parser (16-color SGR, bold, cursor motion,
 *     clear screen / clear line)
 *   - Circular scrollback buffer preserving command history
 *   - Zero external dependencies (renders directly to the HDMI framebuffer)
 */

#ifndef RA_TERMINAL_H
#define RA_TERMINAL_H

#include "ra/types.h"

#define TERM_MAX_COLS         120U
#define TERM_SCROLLBACK_LINES 256U

#define TERM_ATTR_BOLD        (1U << 0)

typedef struct {
    char     ch;
    uint8_t  attrs;
    uint32_t fg;
    uint32_t bg;
} term_cell_t;

/* Initialize terminal viewport inside the desktop window */
void term_init(int32_t x, int32_t y, uint32_t width_px, uint32_t height_px);

/* Output characters/strings (with full ANSI/VT100 escape processing) */
void term_putc(char c);
void term_puts(const char *s);
void term_printf(const char *fmt, ...);

/* Clear visible screen and reset cursor */
void term_clear(void);

/* Scrollback history navigation */
void     term_scroll_up(uint32_t lines);
void     term_scroll_down(uint32_t lines);
uint32_t term_get_scroll_offset(void);
uint32_t term_get_history_lines(void);

/* Redraw visible viewport cells and cursor onto the framebuffer */
void term_render(void);

#endif /* RA_TERMINAL_H */

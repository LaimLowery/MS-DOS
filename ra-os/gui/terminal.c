/*
 * Ra OS — Native Terminal Emulator Implementation
 * Inspired by KDE Konsole & xfce4-terminal (zero Qt/GTK/X11 dependencies)
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#include "ra/terminal.h"
#include "ra/fb.h"
#include "ra/font.h"
#include "ra/string.h"

typedef enum {
    PARSER_NORMAL = 0,
    PARSER_ESC,
    PARSER_CSI
} parser_state_t;

#define CSI_MAX_PARAMS 8

static term_cell_t g_lines[TERM_SCROLLBACK_LINES][TERM_MAX_COLS];

static int32_t  g_view_x = 0;
static int32_t  g_view_y = 0;
static uint32_t g_view_w = 0;
static uint32_t g_view_h = 0;
static uint32_t g_cols   = 80;
static uint32_t g_rows   = 25;

/*
 * Ring-buffer geometry:
 *   g_head_line  = index of the top-most line of the live viewport
 *   g_history    = how many archived lines sit above g_head_line
 *   g_scroll_off = how many lines the user has scrolled back into history
 *   g_cur_row    = cursor row inside the live viewport (0 .. g_rows - 1)
 *   g_cur_col    = cursor column (0 .. g_cols - 1)
 */
static uint32_t g_head_line  = 0;
static uint32_t g_history    = 0;
static uint32_t g_scroll_off = 0;
static uint32_t g_cur_row    = 0;
static uint32_t g_cur_col    = 0;

/* Current text attributes (Breeze/Konsole dark theme defaults) */
static uint32_t g_default_fg = 0;
static uint32_t g_default_bg = 0;
static uint32_t g_cur_fg     = 0;
static uint32_t g_cur_bg     = 0;
static uint8_t  g_cur_attrs  = 0;
static uint32_t g_palette[16];

/* ANSI/VT100 CSI parser state */
static parser_state_t g_state = PARSER_NORMAL;
static int32_t        g_csi_params[CSI_MAX_PARAMS];
static uint32_t       g_csi_count = 0;
static bool           g_csi_has_digit = false;

static bool g_ready = false;

static uint32_t ring_idx(uint32_t base, int32_t delta)
{
    int32_t idx = ((int32_t)base + delta) % (int32_t)TERM_SCROLLBACK_LINES;
    if (idx < 0) {
        idx += (int32_t)TERM_SCROLLBACK_LINES;
    }
    return (uint32_t)idx;
}

static void clear_line_cells(uint32_t line_idx)
{
    for (uint32_t c = 0; c < TERM_MAX_COLS; c++) {
        g_lines[line_idx][c].ch    = ' ';
        g_lines[line_idx][c].fg    = g_default_fg;
        g_lines[line_idx][c].bg    = g_default_bg;
        g_lines[line_idx][c].attrs = 0;
    }
}

static void init_palette(void)
{
    /* Modern Konsole/Breeze-inspired 16-color ANSI palette */
    g_default_fg = fb_rgb(230, 237, 243); /* Crisp off-white */
    g_default_bg = fb_rgb(23,  27,  34);  /* Deep slate charcoal */

    /* Standard 8 colors (SGR 30..37 / 40..47) */
    g_palette[0]  = fb_rgb(33,  38,  45);  /* Black */
    g_palette[1]  = fb_rgb(237, 85,  101); /* Red */
    g_palette[2]  = fb_rgb(72,  207, 134); /* Green */
    g_palette[3]  = fb_rgb(246, 187, 66);  /* Yellow */
    g_palette[4]  = fb_rgb(79,  157, 245); /* Blue */
    g_palette[5]  = fb_rgb(172, 146, 236); /* Magenta */
    g_palette[6]  = fb_rgb(79,  193, 233); /* Cyan */
    g_palette[7]  = fb_rgb(205, 214, 224); /* White */

    /* Bright 8 colors (SGR 90..97 / 100..107 or bold) */
    g_palette[8]  = fb_rgb(110, 118, 129); /* Bright Black (Gray) */
    g_palette[9]  = fb_rgb(255, 117, 127); /* Bright Red */
    g_palette[10] = fb_rgb(110, 231, 162); /* Bright Green */
    g_palette[11] = fb_rgb(255, 214, 102); /* Bright Yellow */
    g_palette[12] = fb_rgb(121, 192, 255); /* Bright Blue */
    g_palette[13] = fb_rgb(210, 168, 255); /* Bright Magenta */
    g_palette[14] = fb_rgb(118, 228, 247); /* Bright Cyan */
    g_palette[15] = fb_rgb(255, 255, 255); /* Bright White */
}

void term_init(int32_t x, int32_t y, uint32_t width_px, uint32_t height_px)
{
    g_view_x = x;
    g_view_y = y;
    g_view_w = width_px;
    g_view_h = height_px;

    g_cols = width_px / RA_FONT_WIDTH;
    g_rows = height_px / RA_FONT_HEIGHT;
    if (g_cols > TERM_MAX_COLS) {
        g_cols = TERM_MAX_COLS;
    }
    if (g_rows > TERM_SCROLLBACK_LINES - 1U) {
        g_rows = TERM_SCROLLBACK_LINES - 1U;
    }
    if (g_cols == 0) {
        g_cols = 1;
    }
    if (g_rows == 0) {
        g_rows = 1;
    }

    init_palette();
    g_cur_fg    = g_default_fg;
    g_cur_bg    = g_default_bg;
    g_cur_attrs = 0;

    g_head_line  = 0;
    g_history    = 0;
    g_scroll_off = 0;
    g_cur_row    = 0;
    g_cur_col    = 0;
    g_state      = PARSER_NORMAL;
    g_ready      = true;

    for (uint32_t i = 0; i < TERM_SCROLLBACK_LINES; i++) {
        clear_line_cells(i);
    }

    term_render();
}

static void scroll_one_line(void)
{
    g_head_line = ring_idx(g_head_line, 1);
    uint32_t max_hist = TERM_SCROLLBACK_LINES - g_rows;
    if (g_history < max_hist) {
        g_history++;
    }
    uint32_t new_bottom = ring_idx(g_head_line, (int32_t)(g_rows - 1U));
    clear_line_cells(new_bottom);
}

static void newline(void)
{
    g_cur_col = 0;
    if (g_cur_row + 1U < g_rows) {
        g_cur_row++;
    } else {
        scroll_one_line();
    }
}

static void apply_sgr(void)
{
    if (g_csi_count == 0) {
        g_cur_fg = g_default_fg;
        g_cur_bg = g_default_bg;
        g_cur_attrs = 0;
        return;
    }

    for (uint32_t i = 0; i < g_csi_count; i++) {
        int32_t p = g_csi_params[i];
        if (p == 0) {
            g_cur_fg    = g_default_fg;
            g_cur_bg    = g_default_bg;
            g_cur_attrs = 0;
        } else if (p == 1) {
            g_cur_attrs |= TERM_ATTR_BOLD;
        } else if (p == 22) {
            g_cur_attrs &= (uint8_t)~TERM_ATTR_BOLD;
        } else if (p >= 30 && p <= 37) {
            uint32_t idx = (uint32_t)(p - 30) + ((g_cur_attrs & TERM_ATTR_BOLD) ? 8U : 0U);
            g_cur_fg = g_palette[idx];
        } else if (p == 39) {
            g_cur_fg = g_default_fg;
        } else if (p >= 40 && p <= 47) {
            g_cur_bg = g_palette[(uint32_t)(p - 40)];
        } else if (p == 49) {
            g_cur_bg = g_default_bg;
        } else if (p >= 90 && p <= 97) {
            g_cur_fg = g_palette[(uint32_t)(p - 90) + 8U];
        } else if (p >= 100 && p <= 107) {
            g_cur_bg = g_palette[(uint32_t)(p - 100) + 8U];
        }
    }
}

static void handle_csi_command(char cmd)
{
    int32_t p0 = (g_csi_count > 0) ? g_csi_params[0] : 0;
    int32_t p1 = (g_csi_count > 1) ? g_csi_params[1] : 0;

    switch (cmd) {
    case 'm': /* Select Graphic Rendition (colors & bold) */
        apply_sgr();
        break;

    case 'J': /* Erase in Display */
        if (p0 == 2 || p0 == 3) {
            for (uint32_t r = 0; r < g_rows; r++) {
                clear_line_cells(ring_idx(g_head_line, (int32_t)r));
            }
            g_cur_row = 0;
            g_cur_col = 0;
        } else if (p0 == 0) {
            uint32_t line = ring_idx(g_head_line, (int32_t)g_cur_row);
            for (uint32_t c = g_cur_col; c < g_cols; c++) {
                g_lines[line][c].ch = ' ';
                g_lines[line][c].fg = g_default_fg;
                g_lines[line][c].bg = g_default_bg;
            }
            for (uint32_t r = g_cur_row + 1U; r < g_rows; r++) {
                clear_line_cells(ring_idx(g_head_line, (int32_t)r));
            }
        }
        break;

    case 'K': { /* Erase in Line */
        uint32_t line = ring_idx(g_head_line, (int32_t)g_cur_row);
        uint32_t start_c = (p0 == 2) ? 0U : g_cur_col;
        for (uint32_t c = start_c; c < g_cols; c++) {
            g_lines[line][c].ch = ' ';
            g_lines[line][c].fg = g_default_fg;
            g_lines[line][c].bg = g_default_bg;
        }
        break;
    }

    case 'H':
    case 'f': { /* Cursor Position (1-based row;col) */
        uint32_t row = (p0 > 0) ? (uint32_t)(p0 - 1) : 0U;
        uint32_t col = (p1 > 0) ? (uint32_t)(p1 - 1) : 0U;
        g_cur_row = RA_MIN(row, g_rows - 1U);
        g_cur_col = RA_MIN(col, g_cols - 1U);
        break;
    }

    case 'A': { /* Cursor Up */
        uint32_t n = (p0 > 0) ? (uint32_t)p0 : 1U;
        g_cur_row = (g_cur_row > n) ? (g_cur_row - n) : 0U;
        break;
    }
    case 'B': { /* Cursor Down */
        uint32_t n = (p0 > 0) ? (uint32_t)p0 : 1U;
        g_cur_row = RA_MIN(g_cur_row + n, g_rows - 1U);
        break;
    }
    case 'C': { /* Cursor Forward */
        uint32_t n = (p0 > 0) ? (uint32_t)p0 : 1U;
        g_cur_col = RA_MIN(g_cur_col + n, g_cols - 1U);
        break;
    }
    case 'D': { /* Cursor Back */
        uint32_t n = (p0 > 0) ? (uint32_t)p0 : 1U;
        g_cur_col = (g_cur_col > n) ? (g_cur_col - n) : 0U;
        break;
    }
    default:
        break;
    }
}

void term_putc(char c)
{
    if (!g_ready) {
        return;
    }

    /* Snap back to live bottom when new output arrives */
    g_scroll_off = 0;

    if (g_state == PARSER_ESC) {
        if (c == '[') {
            g_state = PARSER_CSI;
            g_csi_count = 0;
            g_csi_has_digit = false;
            g_csi_params[0] = 0;
        } else {
            g_state = PARSER_NORMAL;
        }
        return;
    }

    if (g_state == PARSER_CSI) {
        if (c >= '0' && c <= '9') {
            if (!g_csi_has_digit) {
                if (g_csi_count < CSI_MAX_PARAMS) {
                    g_csi_params[g_csi_count] = 0;
                }
                g_csi_has_digit = true;
            }
            if (g_csi_count < CSI_MAX_PARAMS) {
                g_csi_params[g_csi_count] = g_csi_params[g_csi_count] * 10 + (c - '0');
            }
            return;
        }
        if (c == ';') {
            if (g_csi_count < CSI_MAX_PARAMS) {
                if (!g_csi_has_digit) {
                    g_csi_params[g_csi_count] = 0;
                }
                g_csi_count++;
            }
            g_csi_has_digit = false;
            return;
        }
        if (g_csi_has_digit && g_csi_count < CSI_MAX_PARAMS) {
            g_csi_count++;
        }
        handle_csi_command(c);
        g_state = PARSER_NORMAL;
        return;
    }

    /* Normal character processing */
    if (c == '\x1b') {
        g_state = PARSER_ESC;
        return;
    }
    if (c == '\r') {
        g_cur_col = 0;
        return;
    }
    if (c == '\n') {
        newline();
        return;
    }
    if (c == '\b' || c == 0x7F) {
        if (g_cur_col > 0) {
            g_cur_col--;
            uint32_t line = ring_idx(g_head_line, (int32_t)g_cur_row);
            g_lines[line][g_cur_col].ch = ' ';
            g_lines[line][g_cur_col].fg = g_cur_fg;
            g_lines[line][g_cur_col].bg = g_cur_bg;
        }
        return;
    }
    if (c == '\t') {
        uint32_t next_tab = (g_cur_col + 4U) & ~3U;
        while (g_cur_col < next_tab && g_cur_col < g_cols) {
            term_putc(' ');
        }
        return;
    }

    if ((uint8_t)c < 0x20U) {
        return; /* Ignore other control bytes */
    }

    uint32_t line = ring_idx(g_head_line, (int32_t)g_cur_row);
    g_lines[line][g_cur_col].ch    = c;
    g_lines[line][g_cur_col].fg    = g_cur_fg;
    g_lines[line][g_cur_col].bg    = g_cur_bg;
    g_lines[line][g_cur_col].attrs = g_cur_attrs;

    g_cur_col++;
    if (g_cur_col >= g_cols) {
        newline();
    }
}

void term_puts(const char *s)
{
    while (*s) {
        term_putc(*s++);
    }
}

void term_printf(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    k_vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    term_puts(buf);
}

void term_clear(void)
{
    term_puts("\x1b[2J\x1b[H");
    term_render();
}

void term_scroll_up(uint32_t lines)
{
    g_scroll_off = RA_MIN(g_scroll_off + lines, g_history);
    term_render();
}

void term_scroll_down(uint32_t lines)
{
    g_scroll_off = (g_scroll_off > lines) ? (g_scroll_off - lines) : 0U;
    term_render();
}

uint32_t term_get_scroll_offset(void)
{
    return g_scroll_off;
}

uint32_t term_get_history_lines(void)
{
    return g_history;
}

void term_render(void)
{
    if (!g_ready || !fb_get_info()->ready) {
        return;
    }

    /* Fill terminal viewport background cleanly */
    fb_fill_rect(g_view_x, g_view_y, (int32_t)g_view_w, (int32_t)g_view_h, g_default_bg);

    uint32_t first_visible = ring_idx(g_head_line, -(int32_t)g_scroll_off);

    for (uint32_t r = 0; r < g_rows; r++) {
        uint32_t line = ring_idx(first_visible, (int32_t)r);
        int32_t py = g_view_y + (int32_t)(r * RA_FONT_HEIGHT);

        for (uint32_t c = 0; c < g_cols; c++) {
            const term_cell_t *cell = &g_lines[line][c];
            int32_t px = g_view_x + (int32_t)(c * RA_FONT_WIDTH);
            bool is_cursor = (g_scroll_off == 0 && r == g_cur_row && c == g_cur_col);

            if (is_cursor) {
                /* Modern high-contrast block cursor */
                uint32_t cursor_bg = fb_rgb(79, 193, 233);
                uint32_t cursor_fg = fb_rgb(15, 20, 28);
                font8x16_draw_char(px, py, cell->ch, cursor_fg, cursor_bg, true);
            } else if (cell->ch != ' ' || cell->bg != g_default_bg) {
                font8x16_draw_char(px, py, cell->ch, cell->fg, cell->bg, true);
            }
        }
    }
}

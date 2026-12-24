/*
 * Ra OS — Lightweight XFCE-Style Desktop Environment
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Draws directly to the 32-bpp HDMI framebuffer:
 *   - Smooth slate-blue desktop wallpaper
 *   - Top XFCE-style taskbar panel with "Ra OS" branding, active window tab,
 *     SMP core badge, SD/FAT32 status, and live uptime clock
 *   - Framed modern terminal window (title bar + window controls + scrollbar)
 *   - Bitmap arrow mouse cursor with save-under pixel restoration
 */

#include "ra/desktop.h"
#include "ra/fat32.h"
#include "ra/fb.h"
#include "ra/font.h"
#include "ra/smp.h"
#include "ra/string.h"
#include "ra/terminal.h"
#include "ra/uart.h"

#define PANEL_HEIGHT     32
#define TITLEBAR_HEIGHT  28
#define SCROLLBAR_WIDTH  10
#define CURSOR_W         12
#define CURSOR_H         18

/* Crisp 12x18 arrow cursor: 0 = transparent, 1 = black outline, 2 = white fill */
static const uint8_t cursor_sprite[CURSOR_H][CURSOR_W] = {
    {1,0,0,0,0,0,0,0,0,0,0,0},
    {1,1,0,0,0,0,0,0,0,0,0,0},
    {1,2,1,0,0,0,0,0,0,0,0,0},
    {1,2,2,1,0,0,0,0,0,0,0,0},
    {1,2,2,2,1,0,0,0,0,0,0,0},
    {1,2,2,2,2,1,0,0,0,0,0,0},
    {1,2,2,2,2,2,1,0,0,0,0,0},
    {1,2,2,2,2,2,2,1,0,0,0,0},
    {1,2,2,2,2,2,2,2,1,0,0,0},
    {1,2,2,2,2,2,2,2,2,1,0,0},
    {1,2,2,2,2,2,2,2,2,2,1,0},
    {1,2,2,2,2,2,1,1,1,1,1,1},
    {1,2,2,1,2,2,1,0,0,0,0,0},
    {1,2,1,0,1,2,2,1,0,0,0,0},
    {1,1,0,0,1,2,2,1,0,0,0,0},
    {1,0,0,0,0,1,2,2,1,0,0,0},
    {0,0,0,0,0,1,2,2,1,0,0,0},
    {0,0,0,0,0,0,1,1,0,0,0,0}
};

static bool     g_desktop_ready = false;
static int32_t  g_win_x = 0, g_win_y = 0, g_win_w = 0, g_win_h = 0;
static int32_t  g_cursor_x = 0, g_cursor_y = 0;
static bool     g_cursor_visible = false;
static uint32_t g_cursor_saved[CURSOR_H][CURSOR_W];
static uint64_t g_last_clock_sec = (uint64_t)-1;

static void cursor_hide(void)
{
    if (!g_cursor_visible) {
        return;
    }
    for (int32_t r = 0; r < CURSOR_H; r++) {
        for (int32_t c = 0; c < CURSOR_W; c++) {
            if (cursor_sprite[r][c] != 0) {
                fb_put_pixel(g_cursor_x + c, g_cursor_y + r, g_cursor_saved[r][c]);
            }
        }
    }
    g_cursor_visible = false;
}

static void cursor_show(void)
{
    if (g_cursor_visible) {
        return;
    }
    uint32_t col_black = fb_rgb(10, 12, 16);
    uint32_t col_white = fb_rgb(248, 250, 252);

    for (int32_t r = 0; r < CURSOR_H; r++) {
        for (int32_t c = 0; c < CURSOR_W; c++) {
            uint8_t p = cursor_sprite[r][c];
            if (p != 0) {
                g_cursor_saved[r][c] = fb_get_pixel(g_cursor_x + c, g_cursor_y + r);
                fb_put_pixel(g_cursor_x + c, g_cursor_y + r,
                             (p == 1) ? col_black : col_white);
            }
        }
    }
    g_cursor_visible = true;
}

static void draw_wallpaper(uint32_t w, uint32_t h)
{
    /* Smooth vertical gradient from deep midnight blue to ocean slate */
    for (uint32_t y = PANEL_HEIGHT; y < h; y++) {
        uint32_t t = ((y - PANEL_HEIGHT) * 255U) / (h - PANEL_HEIGHT);
        uint8_t r = (uint8_t)(18 + (t * 14U) / 255U);
        uint8_t g = (uint8_t)(34 + (t * 32U) / 255U);
        uint8_t b = (uint8_t)(58 + (t * 42U) / 255U);
        fb_draw_hline(0, (int32_t)y, (int32_t)w, fb_rgb(r, g, b));
    }
}

static void draw_panel(uint32_t w, uint64_t uptime_sec)
{
    uint32_t panel_bg     = fb_rgb(20, 25, 33);
    uint32_t panel_border = fb_rgb(47, 129, 247);
    uint32_t brand_bg     = fb_rgb(31, 111, 235);
    uint32_t tab_bg       = fb_rgb(36, 44, 56);
    uint32_t tab_border   = fb_rgb(79, 157, 245);
    uint32_t badge_bg     = fb_rgb(30, 37, 48);
    uint32_t text_bright  = fb_rgb(240, 246, 252);
    uint32_t text_cyan    = fb_rgb(118, 228, 247);
    uint32_t text_green   = fb_rgb(110, 231, 162);
    uint32_t text_muted   = fb_rgb(158, 170, 184);

    /* Main top panel background and accent bottom edge */
    fb_fill_rect(0, 0, (int32_t)w, PANEL_HEIGHT - 1, panel_bg);
    fb_draw_hline(0, PANEL_HEIGHT - 1, (int32_t)w, panel_border);

    /* Left: "Ra OS" application menu pill */
    fb_fill_rect(6, 4, 82, 23, brand_bg);
    font8x16_draw_string(24, 8, "Ra OS", text_bright, brand_bg, false);

    /* Active window button in taskbar (XFCE window-buttons style) */
    fb_fill_rect(98, 4, 154, 23, tab_bg);
    fb_draw_rect(98, 4, 154, 23, tab_border);
    font8x16_draw_string(108, 8, "> Ra Terminal", text_bright, tab_bg, false);

    /* Right system tray: SMP cores + FAT32 status + Uptime clock */
    uint32_t hrs = (uint32_t)((uptime_sec / 3600ULL) % 100ULL);
    uint32_t min = (uint32_t)((uptime_sec / 60ULL) % 60ULL);
    uint32_t sec = (uint32_t)(uptime_sec % 60ULL);

    char tray_smp[24];
    char tray_sd[16];
    char tray_clk[16];
    k_snprintf(tray_smp, sizeof(tray_smp), "%ux A53", smp_online_count());
    k_snprintf(tray_sd, sizeof(tray_sd), "%s", fat32_is_mounted() ? "FAT32" : "NO-SD");
    k_snprintf(tray_clk, sizeof(tray_clk), "%02u:%02u:%02u", hrs, min, sec);

    int32_t right_x = (int32_t)w - 8;

    /* Clock pill */
    int32_t clk_w = 78;
    right_x -= clk_w;
    fb_fill_rect(right_x, 4, clk_w, 23, badge_bg);
    font8x16_draw_string(right_x + 7, 8, tray_clk, text_bright, badge_bg, false);

    /* SD / FAT32 badge */
    right_x -= 64;
    fb_fill_rect(right_x, 4, 58, 23, badge_bg);
    font8x16_draw_string(right_x + 9, 8, tray_sd,
                         fat32_is_mounted() ? text_green : text_muted,
                         badge_bg, false);

    /* SMP cores badge */
    right_x -= 70;
    fb_fill_rect(right_x, 4, 64, 23, badge_bg);
    font8x16_draw_string(right_x + 8, 8, tray_smp, text_cyan, badge_bg, false);
}

static void draw_terminal_scrollbar(void)
{
    int32_t sb_x = g_win_x + g_win_w - SCROLLBAR_WIDTH - 2;
    int32_t sb_y = g_win_y + TITLEBAR_HEIGHT + 2;
    int32_t sb_h = g_win_h - TITLEBAR_HEIGHT - 4;

    uint32_t track_col = fb_rgb(28, 33, 41);
    uint32_t thumb_col = fb_rgb(76, 92, 114);
    fb_fill_rect(sb_x, sb_y, SCROLLBAR_WIDTH, sb_h, track_col);

    uint32_t hist = term_get_history_lines();
    uint32_t off  = term_get_scroll_offset();
    int32_t thumb_h = (hist == 0) ? sb_h : RA_MAX(28, (int32_t)(sb_h * 24U / (hist + 24U)));
    int32_t travel  = sb_h - thumb_h;
    int32_t thumb_y = sb_y + travel;
    if (hist > 0 && travel > 0) {
        thumb_y = sb_y + travel - (int32_t)((off * (uint32_t)travel) / hist);
    }
    fb_fill_rect(sb_x + 2, thumb_y, SCROLLBAR_WIDTH - 4, thumb_h, thumb_col);
}

static void draw_terminal_window_frame(void)
{
    uint32_t shadow_col = fb_rgb(10, 14, 22);
    uint32_t border_col = fb_rgb(56, 68, 84);
    uint32_t title_bg   = fb_rgb(33, 39, 49);
    uint32_t title_fg   = fb_rgb(230, 237, 243);
    uint32_t btn_min    = fb_rgb(246, 187, 66);
    uint32_t btn_max    = fb_rgb(72, 207, 134);
    uint32_t btn_close  = fb_rgb(237, 85, 101);

    /* Subtle drop shadow */
    fb_fill_rect(g_win_x + 6, g_win_y + 6, g_win_w, g_win_h, shadow_col);

    /* Window title bar */
    fb_fill_rect(g_win_x, g_win_y, g_win_w, TITLEBAR_HEIGHT, title_bg);
    font8x16_draw_string(g_win_x + 12, g_win_y + 6,
                         "Ra Terminal  -  BCM2837 AArch64 (Konsole / XFCE Style)",
                         title_fg, title_bg, false);

    /* Window control buttons on top-right */
    int32_t bx = g_win_x + g_win_w - 22;
    int32_t by = g_win_y + 8;
    fb_fill_rect(bx,      by, 12, 12, btn_close);
    fb_fill_rect(bx - 20, by, 12, 12, btn_max);
    fb_fill_rect(bx - 40, by, 12, 12, btn_min);

    /* Crisp window outline and title-bar separator */
    fb_draw_rect(g_win_x, g_win_y, g_win_w, g_win_h, border_col);
    fb_draw_hline(g_win_x, g_win_y + TITLEBAR_HEIGHT, g_win_w, border_col);
}

bool desktop_init(void)
{
    const ra_fb_info_t *fb = fb_get_info();
    if (!fb->ready) {
        return false;
    }

    draw_wallpaper(fb->width, fb->height);

    uint64_t up_sec = timer_get_us() / 1000000ULL;
    g_last_clock_sec = up_sec;
    draw_panel(fb->width, up_sec);

    /* Center the integrated terminal window inside the desktop area */
    int32_t margin_x = 48;
    int32_t margin_y = 32;
    g_win_x = margin_x;
    g_win_y = PANEL_HEIGHT + margin_y;
    g_win_w = (int32_t)fb->width - margin_x * 2;
    g_win_h = (int32_t)fb->height - PANEL_HEIGHT - margin_y * 2;

    draw_terminal_window_frame();

    /* Initialize embedded terminal inside the window client area */
    int32_t pad = 8;
    int32_t client_x = g_win_x + pad;
    int32_t client_y = g_win_y + TITLEBAR_HEIGHT + pad;
    uint32_t client_w = (uint32_t)(g_win_w - pad * 2 - SCROLLBAR_WIDTH - 4);
    uint32_t client_h = (uint32_t)(g_win_h - TITLEBAR_HEIGHT - pad * 2);

    /* Fill inner padding behind terminal cells with terminal background */
    fb_fill_rect(g_win_x + 1, g_win_y + TITLEBAR_HEIGHT + 1,
                 g_win_w - SCROLLBAR_WIDTH - 3, g_win_h - TITLEBAR_HEIGHT - 2,
                 fb_rgb(23, 27, 34));

    term_init(client_x, client_y, client_w, client_h);
    draw_terminal_scrollbar();

    /* Place mouse cursor visibly near the right side of the desktop */
    g_cursor_x = (int32_t)fb->width - 96;
    g_cursor_y = PANEL_HEIGHT + 64;
    g_cursor_visible = false;
    cursor_show();

    g_desktop_ready = true;
    return true;
}

void desktop_refresh_terminal(void)
{
    if (!g_desktop_ready) {
        return;
    }
    cursor_hide();
    term_render();
    draw_terminal_scrollbar();
    cursor_show();
}

void desktop_tick(void)
{
    if (!g_desktop_ready) {
        return;
    }
    uint64_t up_sec = timer_get_us() / 1000000ULL;
    if (up_sec != g_last_clock_sec) {
        g_last_clock_sec = up_sec;
        cursor_hide();
        draw_panel(fb_get_info()->width, up_sec);
        cursor_show();
    }
}

void desktop_move_cursor(int32_t dx, int32_t dy)
{
    if (!g_desktop_ready || (dx == 0 && dy == 0)) {
        return;
    }
    const ra_fb_info_t *fb = fb_get_info();
    cursor_hide();
    g_cursor_x += dx;
    g_cursor_y += dy;
    if (g_cursor_x < 0) {
        g_cursor_x = 0;
    }
    if (g_cursor_y < 0) {
        g_cursor_y = 0;
    }
    if (g_cursor_x > (int32_t)fb->width - 2) {
        g_cursor_x = (int32_t)fb->width - 2;
    }
    if (g_cursor_y > (int32_t)fb->height - 2) {
        g_cursor_y = (int32_t)fb->height - 2;
    }
    cursor_show();
}

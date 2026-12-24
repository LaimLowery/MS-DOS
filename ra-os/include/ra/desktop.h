/*
 * Ra OS — Lightweight XFCE-Style Desktop Manager (Direct HDMI Framebuffer)
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_DESKTOP_H
#define RA_DESKTOP_H

#include "ra/types.h"

/* Initialize desktop wallpaper, top taskbar, terminal window, and mouse cursor */
bool desktop_init(void);

/* Refresh terminal viewport and scrollbar safely underneath the mouse cursor */
void desktop_refresh_terminal(void);

/* Update top taskbar clock and system badges (safe to call from main loop) */
void desktop_tick(void);

/* Move the software mouse cursor by relative delta (dx, dy) */
void desktop_move_cursor(int32_t dx, int32_t dy);

#endif /* RA_DESKTOP_H */

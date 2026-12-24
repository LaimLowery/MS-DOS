/*
 * Ra OS — BCM2837 USB Host Controller (DWC2 OTG) & HID Event Queue API
 * Target: Raspberry Pi 3 Model B+ (BCM2837B0 + LAN7515 USB Hub)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Phase 1 status:
 *   Implements VideoCore USB power-on, DWC2 hardware register probe/reset,
 *   root-port status inspection, and lock-safe HID keyboard/mouse event queues
 *   ready for Phase 2 full USB host-channel scheduling and HID enumeration.
 */

#ifndef RA_USB_H
#define RA_USB_H

#include "ra/types.h"

typedef struct {
    char    ascii;
    uint8_t scancode;
    uint8_t modifiers;
    bool    pressed;
} usb_key_event_t;

typedef struct {
    int16_t dx;
    int16_t dy;
    uint8_t buttons; /* bit 0 = left, bit 1 = right, bit 2 = middle */
} usb_mouse_event_t;

typedef struct {
    bool     powered_on;
    bool     controller_detected;
    bool     port_connected;
    uint32_t snps_id;  /* Expected 0x4F54280A on BCM2837 DWC2 */
    uint32_t hwcfg2;
    uint32_t hprt0;
    uint32_t host_channels;
} usb_info_t;

/* Power on USB HCD via VideoCore Mailbox and probe DWC2 OTG controller */
int usb_init(void);

/* Periodic polling hook (Phase 2: polls HID interrupt endpoints) */
void usb_poll(void);

/* Keyboard and mouse HID event queue API */
bool usb_push_key_event(const usb_key_event_t *ev);
bool usb_pop_key_event(usb_key_event_t *out);
bool usb_push_mouse_event(const usb_mouse_event_t *ev);
bool usb_pop_mouse_event(usb_mouse_event_t *out);

const usb_info_t *usb_get_info(void);

#endif /* RA_USB_H */

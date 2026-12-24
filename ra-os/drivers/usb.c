/*
 * Ra OS — BCM2837 Synopsys DWC2 USB OTG Base Driver & HID Event Queues
 * Target: Raspberry Pi 3 Model B+ (BCM2837B0, DWC2 at 0x3F980000)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Didactic notes:
 * - On Raspberry Pi 3 Model B+, USB devices (keyboard & mouse) connect through
 *   an onboard Microchip LAN7515 USB 2.0 Hub wired directly to the BCM2837's
 *   single Synopsys DesignWare OTG (DWC2) host controller at 0x3F980000.
 * - Full bare-metal USB HID support requires:
 *     (a) powering on the USB block via VideoCore Mailbox (implemented here),
 *     (b) probing & soft-resetting DWC2 in Host mode (implemented here),
 *     (c) host-channel DMA scheduling, hub enumeration, and HID boot-protocol
 *         report parsing (Phase 2 roadmap).
 * - To keep the desktop and terminal responsive immediately in Phase 1, the
 *   HID event queues are already wired into the desktop/terminal input loop.
 */

#include "ra/usb.h"
#include "ra/bcm2837.h"
#include "ra/mailbox.h"
#include "ra/string.h"
#include "ra/uart.h"

#define USB_KEY_QUEUE_SIZE   64U
#define USB_MOUSE_QUEUE_SIZE 64U

#define DWC2_GRSTCTL_CSRST   (1U << 0)  /* Core Soft Reset */
#define DWC2_GRSTCTL_AHBIDLE (1U << 31) /* AHB Master Idle */
#define DWC2_HPRT0_PRTCONN   (1U << 0)  /* Port Connect Status */

static usb_info_t g_usb;

static usb_key_event_t   key_queue[USB_KEY_QUEUE_SIZE];
static uint32_t          key_head = 0, key_tail = 0;

static usb_mouse_event_t mouse_queue[USB_MOUSE_QUEUE_SIZE];
static uint32_t          mouse_head = 0, mouse_tail = 0;

int usb_init(void)
{
    memset(&g_usb, 0, sizeof(g_usb));
    key_head = key_tail = 0;
    mouse_head = mouse_tail = 0;

    /* 1. Ask VideoCore to power on the BCM2837 USB HCD domain */
    g_usb.powered_on = mailbox_set_power(MBOX_DEV_USB_HCD, true);
    timer_delay_ms(10);

    /* 2. Probe Synopsys DWC2 Core ID register (GSNPSID) */
    g_usb.snps_id = mmio_read(DWC2_GSNPSID);
    g_usb.hwcfg2  = mmio_read(DWC2_GHWCFG2);

    /* Authentic DWC2 cores start with 0x4F54xxxx ("OT" = OTG) */
    if ((g_usb.snps_id & 0xFFFF0000U) == 0x4F540000U) {
        g_usb.controller_detected = true;
        g_usb.host_channels = ((g_usb.hwcfg2 >> 14) & 0xFU) + 1U;

        /* Perform a safe core soft-reset once AHB is idle */
        uint64_t start = timer_get_us();
        while (!(mmio_read(DWC2_GRSTCTL) & DWC2_GRSTCTL_AHBIDLE)) {
            if ((timer_get_us() - start) > 50000U) {
                break;
            }
        }
        mmio_write(DWC2_GRSTCTL, DWC2_GRSTCTL_CSRST);
        start = timer_get_us();
        while (mmio_read(DWC2_GRSTCTL) & DWC2_GRSTCTL_CSRST) {
            if ((timer_get_us() - start) > 50000U) {
                break;
            }
        }

        /* Inspect Host Port 0 status (root hub connection) */
        g_usb.hprt0 = mmio_read(DWC2_HPRT0);
        g_usb.port_connected = (g_usb.hprt0 & DWC2_HPRT0_PRTCONN) != 0;
        return RA_OK;
    }

    return RA_ERR_NOTFOUND;
}

void usb_poll(void)
{
    /*
     * Phase 2 extension point:
     *   Poll DWC2 host channels for HID keyboard (usage page 0x07) and
     *   HID mouse (boot protocol 3/4-byte relative packets), then push
     *   translated events via usb_push_key_event() / usb_push_mouse_event().
     */
    if (g_usb.controller_detected) {
        g_usb.hprt0 = mmio_read(DWC2_HPRT0);
        g_usb.port_connected = (g_usb.hprt0 & DWC2_HPRT0_PRTCONN) != 0;
    }
}

bool usb_push_key_event(const usb_key_event_t *ev)
{
    uint32_t next = (key_head + 1U) % USB_KEY_QUEUE_SIZE;
    if (next == key_tail) {
        return false;
    }
    key_queue[key_head] = *ev;
    key_head = next;
    return true;
}

bool usb_pop_key_event(usb_key_event_t *out)
{
    if (key_head == key_tail) {
        return false;
    }
    *out = key_queue[key_tail];
    key_tail = (key_tail + 1U) % USB_KEY_QUEUE_SIZE;
    return true;
}

bool usb_push_mouse_event(const usb_mouse_event_t *ev)
{
    uint32_t next = (mouse_head + 1U) % USB_MOUSE_QUEUE_SIZE;
    if (next == mouse_tail) {
        return false;
    }
    mouse_queue[mouse_head] = *ev;
    mouse_head = next;
    return true;
}

bool usb_pop_mouse_event(usb_mouse_event_t *out)
{
    if (mouse_head == mouse_tail) {
        return false;
    }
    *out = mouse_queue[mouse_tail];
    mouse_tail = (mouse_tail + 1U) % USB_MOUSE_QUEUE_SIZE;
    return true;
}

const usb_info_t *usb_get_info(void)
{
    return &g_usb;
}

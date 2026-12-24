/*
 * Ra OS — VideoCore IV Property Mailbox Interface
 * Target: Raspberry Pi 3 Model B+ (BCM2837B0)
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_MAILBOX_H
#define RA_MAILBOX_H

#include "ra/types.h"

/* Mailbox channels */
#define MBOX_CH_POWER   0U
#define MBOX_CH_FB      1U
#define MBOX_CH_PROP    8U /* Property tags (ARM -> VideoCore) */

/* Property request/response codes */
#define MBOX_REQUEST    0x00000000U
#define MBOX_RESP_OK    0x80000000U
#define MBOX_TAG_END    0x00000000U

/* Common property tags */
#define MBOX_TAG_GET_BOARD_REV   0x00010002U
#define MBOX_TAG_GET_ARM_MEM     0x00010005U
#define MBOX_TAG_SET_POWER_STATE 0x00028001U
#define MBOX_TAG_ALLOC_FB        0x00040001U
#define MBOX_TAG_GET_PITCH       0x00040008U
#define MBOX_TAG_SET_PHYS_WH     0x00048003U
#define MBOX_TAG_SET_VIRT_WH     0x00048004U
#define MBOX_TAG_SET_DEPTH       0x00048005U
#define MBOX_TAG_SET_PIXEL_ORDER 0x00048006U
#define MBOX_TAG_SET_VIRT_OFFSET 0x00048009U

/* Power device IDs for MBOX_TAG_SET_POWER_STATE */
#define MBOX_DEV_SDCARD  0U
#define MBOX_DEV_USB_HCD 3U

/* Shared 64-byte aligned mailbox message buffer */
extern volatile uint32_t mbox_buffer[64];

/* Send mbox_buffer on the given channel and wait for VideoCore response */
bool mailbox_call(uint8_t channel);

/* Power on/off a VideoCore-managed peripheral (e.g. USB HCD) */
bool mailbox_set_power(uint32_t device_id, bool on);

/* Query board revision (returns 0 on failure) */
uint32_t mailbox_get_board_revision(void);

#endif /* RA_MAILBOX_H */

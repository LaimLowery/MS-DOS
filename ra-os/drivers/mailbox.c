/*
 * Ra OS — VideoCore IV Property Mailbox Driver
 * Target: Raspberry Pi 3 Model B+ (BCM2837B0)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Didactic notes:
 * - VideoCore (the Raspberry Pi GPU) manages display modes, clocks, and power
 *   domains. The ARM cores communicate with it via a 32-bit Mailbox register:
 *     bits [31:4] = 16-byte aligned physical address of the message buffer
 *     bits  [3:0] = channel number (channel 8 = Property Tags)
 * - Because our ARM cores run with MMU + D-cache enabled, we clean/invalidate
 *   the cache lines covering mbox_buffer before and after the transaction so
 *   VideoCore DMA and the CPU always see coherent data.
 */

#include "ra/mailbox.h"
#include "ra/bcm2837.h"
#include "ra/mmu.h"

volatile uint32_t mbox_buffer[64] RA_ALIGNED(64);

bool mailbox_call(uint8_t channel)
{
    uintptr_t addr = (uintptr_t)mbox_buffer;
    uint32_t msg = ((uint32_t)(addr & ~0xFUL)) | (uint32_t)(channel & 0xFU);

    /* Flush request buffer from ARM D-cache to SDRAM for VideoCore DMA */
    mmu_clean_invalidate_range(addr, sizeof(mbox_buffer));

    /* Wait until Mailbox write queue has space */
    uint32_t timeout = 1000000U;
    while ((mmio_read(MBOX_STATUS) & MBOX_FULL) != 0) {
        if (--timeout == 0) {
            return false;
        }
    }

    /* Post message to VideoCore */
    mmio_write(MBOX_WRITE, msg);
    ra_dsb();

    /* Wait for matching response on the same channel */
    for (;;) {
        timeout = 1000000U;
        while ((mmio_read(MBOX_STATUS) & MBOX_EMPTY) != 0) {
            if (--timeout == 0) {
                return false;
            }
        }
        uint32_t resp = mmio_read(MBOX_READ);
        if (resp == msg) {
            /* Invalidate ARM D-cache so we read VideoCore's reply from SDRAM */
            mmu_clean_invalidate_range(addr, sizeof(mbox_buffer));
            return (mbox_buffer[1] == MBOX_RESP_OK);
        }
    }
}

bool mailbox_set_power(uint32_t device_id, bool on)
{
    mbox_buffer[0] = 8 * 4;
    mbox_buffer[1] = MBOX_REQUEST;
    mbox_buffer[2] = MBOX_TAG_SET_POWER_STATE;
    mbox_buffer[3] = 8;
    mbox_buffer[4] = 8;
    mbox_buffer[5] = device_id;
    mbox_buffer[6] = (on ? 1U : 0U) | (1U << 1); /* bit 0 = ON, bit 1 = wait */
    mbox_buffer[7] = MBOX_TAG_END;

    if (!mailbox_call(MBOX_CH_PROP)) {
        return false;
    }
    return (mbox_buffer[6] & 1U) == (on ? 1U : 0U);
}

uint32_t mailbox_get_board_revision(void)
{
    mbox_buffer[0] = 7 * 4;
    mbox_buffer[1] = MBOX_REQUEST;
    mbox_buffer[2] = MBOX_TAG_GET_BOARD_REV;
    mbox_buffer[3] = 4;
    mbox_buffer[4] = 0;
    mbox_buffer[5] = 0;
    mbox_buffer[6] = MBOX_TAG_END;

    if (!mailbox_call(MBOX_CH_PROP)) {
        return 0;
    }
    return mbox_buffer[5];
}

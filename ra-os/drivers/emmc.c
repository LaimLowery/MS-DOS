/*
 * Ra OS — BCM2837 EMMC / SDHCI MicroSD Block Driver
 * Target: Raspberry Pi 3 Model B+ (BCM2837B0, EMMC at 0x3F300000)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Didactic notes:
 * - Raspberry Pi 3B+ exposes the microSD card through the Arasan SDHCI
 *   compatible EMMC controller at 0x3F300000.
 * - Initialization follows the SD Physical Layer Specification v2.0+:
 *     1. Reset controller and enable 400 kHz identification clock.
 *     2. CMD0  (GO_IDLE_STATE) -> place card in idle state.
 *     3. CMD8  (SEND_IF_COND, 0x1AA) -> verify SDv2 3.3V support.
 *     4. CMD55 + ACMD41 (SD_SEND_OP_COND) -> wait for card ready & check CCS.
 *     5. CMD2  (ALL_SEND_CID) & CMD3 (SEND_RELATIVE_ADDR) -> obtain RCA.
 *     6. CMD7  (SELECT_CARD) -> transition card to transfer state.
 *     7. CMD16 (SET_BLOCKLEN = 512) -> ensure 512-byte block transfers.
 * - Every wait loop is bounded by a timeout so booting without a microSD card
 *   (or under QEMU without -sd) degrades gracefully without hanging.
 */

#include "ra/sd.h"
#include "ra/bcm2837.h"
#include "ra/uart.h"

/* EMMC_CONTROL1 bits */
#define C1_CLK_INTLEN   (1U << 0)
#define C1_CLK_STABLE   (1U << 1)
#define C1_CLK_EN       (1U << 2)
#define C1_SRST_HC      (1U << 24)
#define C1_TOUNIT_MAX   (0xEU << 16)

/* EMMC_STATUS bits */
#define SR_CMD_INHIBIT  (1U << 0)
#define SR_DAT_INHIBIT  (1U << 1)
#define SR_READ_READY   (1U << 11)

/* EMMC_INTERRUPT bits */
#define INT_CMD_DONE    (1U << 0)
#define INT_DATA_DONE   (1U << 1)
#define INT_READ_RDY    (1U << 5)
#define INT_ERR_MASK    0xFFFF8000U

/* EMMC_CMDTM flags */
#define CMD_NEED_APP    0x80000000U
#define CMD_RSP_NONE    (0U << 16)
#define CMD_RSP_136     (1U << 16)
#define CMD_RSP_48      (2U << 16)
#define CMD_RSP_48B     (3U << 16)
#define CMD_CRC_CHK     (1U << 19)
#define CMD_IX_CHK      (1U << 20)
#define CMD_IS_DATA     (1U << 21)
#define TM_DAT_READ     (1U << 4)

#define SD_CMD(idx)     (((uint32_t)(idx)) << 24)

#define CMD_GO_IDLE     (SD_CMD(0)  | CMD_RSP_NONE)
#define CMD_ALL_CID     (SD_CMD(2)  | CMD_RSP_136 | CMD_CRC_CHK)
#define CMD_SEND_RCA    (SD_CMD(3)  | CMD_RSP_48  | CMD_CRC_CHK | CMD_IX_CHK)
#define CMD_SELECT_CARD (SD_CMD(7)  | CMD_RSP_48B | CMD_CRC_CHK | CMD_IX_CHK)
#define CMD_SEND_IF     (SD_CMD(8)  | CMD_RSP_48  | CMD_CRC_CHK | CMD_IX_CHK)
#define CMD_SET_BLKLEN  (SD_CMD(16) | CMD_RSP_48  | CMD_CRC_CHK | CMD_IX_CHK)
#define CMD_READ_SINGLE (SD_CMD(17) | CMD_RSP_48  | CMD_CRC_CHK | CMD_IX_CHK | CMD_IS_DATA | TM_DAT_READ)
#define CMD_APP_CMD     (SD_CMD(55) | CMD_RSP_48  | CMD_CRC_CHK | CMD_IX_CHK)
#define ACMD_SEND_OP    (SD_CMD(41) | CMD_RSP_48  | CMD_NEED_APP)

static sd_info_t g_sd;

static bool wait_mask_clear(uintptr_t reg, uint32_t mask, uint32_t timeout_us)
{
    uint64_t start = timer_get_us();
    while (mmio_read(reg) & mask) {
        if ((timer_get_us() - start) > timeout_us) {
            return false;
        }
    }
    return true;
}

static bool wait_interrupt(uint32_t mask, uint32_t timeout_us)
{
    uint64_t start = timer_get_us();
    for (;;) {
        uint32_t irpt = mmio_read(EMMC_INTERRUPT);
        if (irpt & INT_ERR_MASK) {
            mmio_write(EMMC_INTERRUPT, irpt);
            return false;
        }
        if (irpt & mask) {
            mmio_write(EMMC_INTERRUPT, mask);
            return true;
        }
        if ((timer_get_us() - start) > timeout_us) {
            return false;
        }
    }
}

static int sd_send_cmd(uint32_t cmd, uint32_t arg, uint32_t *resp0)
{
    if (cmd & CMD_NEED_APP) {
        int rc = sd_send_cmd(CMD_APP_CMD, g_sd.rca, NULL);
        if (rc != RA_OK) {
            return rc;
        }
        cmd &= ~CMD_NEED_APP;
    }

    if (!wait_mask_clear(EMMC_STATUS, SR_CMD_INHIBIT, 50000U)) {
        return RA_ERR_TIMEOUT;
    }
    if ((cmd & CMD_IS_DATA) && !wait_mask_clear(EMMC_STATUS, SR_DAT_INHIBIT, 50000U)) {
        return RA_ERR_TIMEOUT;
    }

    /* Clear stale interrupt flags */
    mmio_write(EMMC_INTERRUPT, 0xFFFFFFFFU);
    mmio_write(EMMC_ARG1, arg);
    mmio_write(EMMC_CMDTM, cmd);
    ra_dsb();

    if (!wait_interrupt(INT_CMD_DONE, 100000U)) {
        return RA_ERR_IO;
    }

    if (resp0) {
        *resp0 = mmio_read(EMMC_RESP0);
    }
    return RA_OK;
}

static bool sd_set_clock(uint32_t divisor)
{
    if (!wait_mask_clear(EMMC_STATUS, SR_CMD_INHIBIT | SR_DAT_INHIBIT, 50000U)) {
        return false;
    }

    uint32_t c1 = mmio_read(EMMC_CONTROL1);
    c1 &= ~C1_CLK_EN;
    mmio_write(EMMC_CONTROL1, c1);
    timer_delay_ms(2);

    /* Pack 10-bit divider into SDHCI CONTROL1 bits [15:8] (low) and [7:6] (hi) */
    uint32_t div_lo = (divisor & 0xFFU) << 8;
    uint32_t div_hi = ((divisor >> 8) & 0x3U) << 6;

    c1 &= ~0x0000FFC0U;
    c1 |= div_lo | div_hi | C1_CLK_INTLEN | C1_TOUNIT_MAX;
    mmio_write(EMMC_CONTROL1, c1);

    uint64_t start = timer_get_us();
    while (!(mmio_read(EMMC_CONTROL1) & C1_CLK_STABLE)) {
        if ((timer_get_us() - start) > 50000U) {
            return false;
        }
    }

    mmio_write(EMMC_CONTROL1, c1 | C1_CLK_EN);
    timer_delay_ms(2);
    return true;
}

int sd_init(void)
{
    g_sd.initialized  = false;
    g_sd.is_sdhc      = false;
    g_sd.rca          = 0;
    g_sd.ocr          = 0;
    g_sd.host_version = mmio_read(EMMC_SLOTISR_VER);

    /* 1. Reset EMMC host controller */
    mmio_write(EMMC_CONTROL0, 0);
    mmio_write(EMMC_CONTROL2, 0);
    mmio_write(EMMC_CONTROL1, C1_SRST_HC);
    if (!wait_mask_clear(EMMC_CONTROL1, C1_SRST_HC, 100000U)) {
        return RA_ERR_TIMEOUT;
    }

    /* 2. Enable internal & identification clock (~400 kHz) */
    if (!sd_set_clock(0x80U)) {
        return RA_ERR_TIMEOUT;
    }

    /* Enable all status flags in EMMC_INTERRUPT (polled, not routed to IRQ) */
    mmio_write(EMMC_IRPT_EN, 0);
    mmio_write(EMMC_IRPT_MASK, 0xFFFFFFFFU);
    mmio_write(EMMC_INTERRUPT, 0xFFFFFFFFU);

    /* 3. CMD0: Reset card to idle state */
    if (sd_send_cmd(CMD_GO_IDLE, 0, NULL) != RA_OK) {
        return RA_ERR_IO;
    }

    /* 4. CMD8: Check SDv2 voltage range (2.7-3.6V, check pattern 0xAA) */
    uint32_t resp = 0;
    bool v2_card = false;
    if (sd_send_cmd(CMD_SEND_IF, 0x000001AAU, &resp) == RA_OK) {
        if ((resp & 0xFFFU) == 0x1AAU) {
            v2_card = true;
        }
    }

    /* 5. ACMD41: Wait for card initialization to complete (HCS=1 for SDv2) */
    uint32_t acmd41_arg = 0x00FF8000U | (v2_card ? (1U << 30) : 0U);
    bool ready = false;
    for (uint32_t tries = 0; tries < 50; tries++) {
        if (sd_send_cmd(ACMD_SEND_OP, acmd41_arg, &resp) != RA_OK) {
            return RA_ERR_IO;
        }
        if (resp & (1U << 31)) { /* Card power-up complete */
            g_sd.ocr = resp;
            g_sd.is_sdhc = (resp & (1U << 30)) != 0;
            ready = true;
            break;
        }
        timer_delay_ms(10);
    }
    if (!ready) {
        return RA_ERR_TIMEOUT;
    }

    /* 6. Raise SD clock for normal data transfer (~25 MHz) */
    sd_set_clock(0x02U);

    /* 7. CMD2: Read Card Identification (CID) */
    if (sd_send_cmd(CMD_ALL_CID, 0, NULL) != RA_OK) {
        return RA_ERR_IO;
    }

    /* 8. CMD3: Request Relative Card Address (RCA) */
    if (sd_send_cmd(CMD_SEND_RCA, 0, &resp) != RA_OK) {
        return RA_ERR_IO;
    }
    g_sd.rca = resp & 0xFFFF0000U;

    /* 9. CMD7: Select the card into transfer state */
    if (sd_send_cmd(CMD_SELECT_CARD, g_sd.rca, NULL) != RA_OK) {
        return RA_ERR_IO;
    }

    /* 10. CMD16: Force 512-byte block length for standard-capacity cards */
    if (!g_sd.is_sdhc) {
        if (sd_send_cmd(CMD_SET_BLKLEN, SD_BLOCK_SIZE, NULL) != RA_OK) {
            return RA_ERR_IO;
        }
    }

    g_sd.initialized = true;
    return RA_OK;
}

static int sd_read_single_block(uint32_t lba, uint8_t *dst)
{
    if (!g_sd.initialized || !dst) {
        return RA_ERR_INVALID;
    }

    uint32_t addr = g_sd.is_sdhc ? lba : (lba * SD_BLOCK_SIZE);

    /* 1 block of 512 bytes */
    mmio_write(EMMC_BLKSIZECNT, (1U << 16) | SD_BLOCK_SIZE);

    int rc = sd_send_cmd(CMD_READ_SINGLE, addr, NULL);
    if (rc != RA_OK) {
        return rc;
    }

    if (!wait_interrupt(INT_READ_RDY, 200000U)) {
        return RA_ERR_TIMEOUT;
    }

    /* Read 128 x 32-bit words (512 bytes) from EMMC_DATA FIFO */
    for (uint32_t i = 0; i < (SD_BLOCK_SIZE / 4U); i++) {
        uint32_t word = mmio_read(EMMC_DATA);
        dst[i * 4 + 0] = (uint8_t)(word & 0xFFU);
        dst[i * 4 + 1] = (uint8_t)((word >> 8) & 0xFFU);
        dst[i * 4 + 2] = (uint8_t)((word >> 16) & 0xFFU);
        dst[i * 4 + 3] = (uint8_t)((word >> 24) & 0xFFU);
    }

    /* Wait for transfer complete */
    wait_interrupt(INT_DATA_DONE, 100000U);
    return RA_OK;
}

int sd_read_blocks(uint32_t lba, uint32_t count, void *buf)
{
    if (!g_sd.initialized || !buf) {
        return RA_ERR_INVALID;
    }

    uint8_t *out = (uint8_t *)buf;
    for (uint32_t i = 0; i < count; i++) {
        int rc = sd_read_single_block(lba + i, out + i * SD_BLOCK_SIZE);
        if (rc != RA_OK) {
            return rc;
        }
    }
    return RA_OK;
}

const sd_info_t *sd_get_info(void)
{
    return &g_sd;
}

/*
 * Ra OS — BCM2837 EMMC / SDHCI MicroSD Block Driver Interface
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_SD_H
#define RA_SD_H

#include "ra/types.h"

#define SD_BLOCK_SIZE 512U

typedef struct {
    bool     initialized;
    bool     is_sdhc;      /* true = block-addressed (SDHC/SDXC), false = byte-addressed */
    uint32_t rca;          /* Relative Card Address */
    uint32_t host_version; /* EMMC_SLOTISR_VER value */
    uint32_t ocr;          /* Operating Conditions Register */
} sd_info_t;

/* Initialize BCM2837 EMMC controller and probe microSD card */
int sd_init(void);

/* Read `count` 512-byte sectors starting at `lba` into `buf` */
int sd_read_blocks(uint32_t lba, uint32_t count, void *buf);

/* Query current SD card state */
const sd_info_t *sd_get_info(void);

#endif /* RA_SD_H */

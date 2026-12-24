/*
 * Ra OS — AArch64 Memory Management Unit (MMU) & Cache Maintenance
 * Target: ARM Cortex-A53 (BCM2837B0, 4 KiB granule, 39-bit VA space)
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_MMU_H
#define RA_MMU_H

#include "ra/types.h"

/* Build identity-mapped L1/L2 page tables and enable MMU on Core 0 */
void mmu_init(void);

/* Enable the already-built shared page tables on the calling core */
void mmu_enable_current_core(void);

/* Query whether MMU is currently enabled on the calling core */
bool mmu_is_enabled(void);

/* Cache maintenance helpers (required for DMA / VideoCore Mailbox on real Pi) */
void mmu_clean_invalidate_range(uintptr_t start, size_t size);

#endif /* RA_MMU_H */

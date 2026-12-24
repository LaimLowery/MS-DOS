/*
 * Ra OS — Symmetric Multi-Processing (SMP) Coordinator & Spinlocks
 * Target: 4x ARM Cortex-A53 (BCM2837B0)
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_SMP_H
#define RA_SMP_H

#include "ra/types.h"

#define RA_MAX_CORES 4U

typedef struct {
    volatile uint32_t locked;
} ra_spinlock_t;

#define RA_SPINLOCK_INIT { 0U }

/* Spinlock primitives (safe to use once MMU & Inner Shareable cache are active) */
void ra_spin_lock(ra_spinlock_t *lock);
void ra_spin_unlock(ra_spinlock_t *lock);

/* Release secondary cores 1..3 from firmware spin-table and wait for check-in */
uint32_t smp_init(void);

/* Signal secondary cores to enable the shared MMU page tables */
uint32_t smp_enable_secondary_mmu(void);

/* Query counts/masks of online cores and MMU-active cores */
uint32_t smp_online_count(void);
uint32_t smp_online_mask(void);
uint32_t smp_mmu_count(void);

/* Entry point called from boot.S on cores 1..3 */
void smp_secondary_main(uint32_t core_id);

#endif /* RA_SMP_H */

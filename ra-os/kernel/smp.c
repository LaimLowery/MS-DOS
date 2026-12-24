/*
 * Ra OS — Symmetric Multi-Processing (SMP) Bring-Up & Spinlocks
 * Target: Raspberry Pi 3 Model B+ (4x ARM Cortex-A53)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Didactic notes:
 * - Before the MMU is enabled, ARMv8 exclusive instructions (LDAXR/STLXR)
 *   cannot be relied upon on real BCM2837 silicon because the global monitor
 *   expects Inner-Shareable Normal Cacheable memory. Therefore, early core
 *   bring-up uses independent per-core state slots (core_online[id]) separated
 *   by DSB barriers and SEV/WFE wakeups.
 * - Once the MMU is enabled across all cores, ra_spin_lock/ra_spin_unlock use
 *   hardware-atomic LDAXR/STLXR instructions.
 */

#include "ra/smp.h"
#include "ra/bcm2837.h"
#include "ra/mmu.h"
#include "ra/uart.h"

extern void _secondary_entry(void);
extern volatile uint32_t smp_boot_gate;

/* Per-core status slots to avoid data races before MMU/atomics are active */
static volatile uint32_t core_online[RA_MAX_CORES];
static volatile uint32_t core_mmu_active[RA_MAX_CORES];
static volatile uint32_t mmu_release_flag = 0;

void ra_spin_lock(ra_spinlock_t *lock)
{
    uint32_t status, val;
    __asm__ volatile(
        "1:\n"
        "   ldaxr   %w0, [%2]\n"
        "   cbnz    %w0, 2f\n"
        "   mov     %w1, #1\n"
        "   stlxr   %w0, %w1, [%2]\n"
        "   cbnz    %w0, 1b\n"
        "   b       3f\n"
        "2:\n"
        "   wfe\n"
        "   b       1b\n"
        "3:\n"
        : "=&r"(status), "=&r"(val)
        : "r"(&lock->locked)
        : "memory"
    );
}

void ra_spin_unlock(ra_spinlock_t *lock)
{
    __asm__ volatile(
        "stlr   wzr, [%0]\n"
        "sev\n"
        :
        : "r"(&lock->locked)
        : "memory"
    );
}

static inline void write_spin_table_slot(uintptr_t phys_addr, uint64_t target)
{
    /* Use inline assembly to write low physical addresses (0xE0..0xF0) cleanly */
    __asm__ volatile("str %0, [%1]" :: "r"(target), "r"(phys_addr) : "memory");
}

uint32_t smp_init(void)
{
    /* Core 0 is obviously already executing */
    core_online[0] = 1;
    core_online[1] = 0;
    core_online[2] = 0;
    core_online[3] = 0;

    /*
     * Write the 64-bit physical address of _secondary_entry into the
     * Raspberry Pi 3 AArch64 firmware spin-table slots for cores 1, 2, and 3.
     */
    uint64_t entry_addr = (uint64_t)(uintptr_t)&_secondary_entry;
    write_spin_table_slot(RPI3_SPIN_TABLE_CORE1, entry_addr);
    write_spin_table_slot(RPI3_SPIN_TABLE_CORE2, entry_addr);
    write_spin_table_slot(RPI3_SPIN_TABLE_CORE3, entry_addr);

    /* Also release any secondary core waiting at our defensive boot.S gate */
    smp_boot_gate = 1;

    /* Make spin-table writes globally observable, then wake all cores via SEV */
    ra_dsb();
    ra_sev();

    /* Wait up to ~100 ms for cores 1..3 to check in */
    uint64_t start_us = timer_get_us();
    while ((timer_get_us() - start_us) < 100000ULL) {
        if (core_online[1] && core_online[2] && core_online[3]) {
            break;
        }
        ra_sev();
        cpu_delay_cycles(200);
    }

    return smp_online_count();
}

uint32_t smp_enable_secondary_mmu(void)
{
    core_mmu_active[0] = 1;
    mmu_release_flag = 1;

    /*
     * Clean cache lines for mmu_release_flag so secondary cores (whose MMU &
     * caches are still disabled) immediately see the updated value in RAM.
     */
    __asm__ volatile("dc cvac, %0" :: "r"(&mmu_release_flag) : "memory");
    ra_dsb();
    ra_sev();

    uint64_t start_us = timer_get_us();
    while ((timer_get_us() - start_us) < 100000ULL) {
        /* Invalidate our cache view while secondary cores finish turning MMU on */
        if (smp_mmu_count() >= smp_online_count()) {
            break;
        }
        ra_sev();
        cpu_delay_cycles(200);
    }
    return smp_mmu_count();
}

uint32_t smp_online_count(void)
{
    uint32_t count = 0;
    for (uint32_t i = 0; i < RA_MAX_CORES; i++) {
        if (core_online[i]) {
            count++;
        }
    }
    return count;
}

uint32_t smp_online_mask(void)
{
    uint32_t mask = 0;
    for (uint32_t i = 0; i < RA_MAX_CORES; i++) {
        if (core_online[i]) {
            mask |= (1U << i);
        }
    }
    return mask;
}

uint32_t smp_mmu_count(void)
{
    uint32_t count = 0;
    for (uint32_t i = 0; i < RA_MAX_CORES; i++) {
        if (core_mmu_active[i]) {
            count++;
        }
    }
    return count;
}

void smp_secondary_main(uint32_t core_id)
{
    if (core_id == 0 || core_id >= RA_MAX_CORES) {
        for (;;) {
            ra_wfe();
        }
    }

    /* Announce that this secondary core reached EL1 with its private stack */
    core_online[core_id] = 1;
    ra_dsb();
    ra_sev();

    /* Wait until Core 0 has initialized the shared AArch64 MMU page tables */
    while (!mmu_release_flag) {
        ra_wfe();
    }

    /* Enable the same identity-mapped MMU configuration on this core */
    mmu_enable_current_core();
    core_mmu_active[core_id] = 1;
    ra_dsb();
    ra_sev();

    /*
     * Phase 1 MVP: Secondary cores are now online in EL1 with MMU & caches
     * active, parked in low-power WFE ready for Phase 2 SMP scheduler / IPIs.
     */
    for (;;) {
        ra_wfe();
    }
}

/*
 * Ra OS — AArch64 64-bit MMU Initialization (4 KiB Granule, L1/L2 Tables)
 * Target: Raspberry Pi 3 Model B+ (BCM2837B0, ARM Cortex-A53)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Didactic explanation of the page-table layout:
 *   We configure TCR_EL1 with T0SZ = 25 (39-bit virtual address space = 512 GiB)
 *   and a 4 KiB translation granule (TG0 = 0b00). With 39-bit VAs, hardware
 *   translation walks start directly at Level 1:
 *
 *   L1 Table (512 entries x 1 GiB each):
 *     - L1[0] (0x00000000 - 0x3FFFFFFF) -> Points to L2 Table (512 x 2 MiB):
 *         * 0x00000000 - 0x37FFFFFF (896 MiB): Normal Write-Back Cacheable RAM
 *           (Inner Shareable for SMP coherency across all 4 Cortex-A53 cores)
 *         * 0x38000000 - 0x3EFFFFFF (112 MiB): Normal Non-Cacheable RAM
 *           (Covers the VideoCore GPU split & HDMI framebuffer region so pixel
 *            writes are immediately visible on real hardware without flushes)
 *         * 0x3F000000 - 0x3FFFFFFF ( 16 MiB): Device-nGnRnE (BCM2837 MMIO)
 *     - L1[1] (0x40000000 - 0x7FFFFFFF) -> 1 GiB Device-nGnRnE Block
 *           (Covers ARM Local Peripherals at 0x40000000)
 *
 *   Why build tables BEFORE enabling MMU?
 *     Writing descriptors while caches are off guarantees they land directly
 *     in physical SDRAM so Core 0 and secondary Cores 1..3 immediately see
 *     consistent page tables when enabling SCTLR_EL1.M.
 */

#include "ra/mmu.h"
#include "ra/bcm2837.h"

/* MAIR_EL1 attribute indices */
#define MAIR_IDX_NORMAL_WB    0ULL /* Normal, Inner/Outer Write-Back RW-Alloc */
#define MAIR_IDX_DEVICE_nGnRnE 1ULL /* Device non-Gathering, non-Reordering, non-Early-Write-Ack */
#define MAIR_IDX_NORMAL_NC    2ULL /* Normal, Inner/Outer Non-Cacheable */

#define MAIR_VALUE ( \
    (0xFFULL << (MAIR_IDX_NORMAL_WB * 8))     | \
    (0x00ULL << (MAIR_IDX_DEVICE_nGnRnE * 8)) | \
    (0x44ULL << (MAIR_IDX_NORMAL_NC * 8))       \
)

/* ARMv8 Stage-1 descriptor flags */
#define PTE_BLOCK             (1ULL << 0)  /* Valid block descriptor (L1/L2) */
#define PTE_TABLE             (3ULL << 0)  /* Valid table descriptor */
#define PTE_ATTR_IDX(i)       ((i) << 2)
#define PTE_AP_RW_EL1         (0ULL << 6)  /* EL1 Read/Write, EL0 no access */
#define PTE_SH_OUTER          (2ULL << 8)  /* Outer Shareable */
#define PTE_SH_INNER          (3ULL << 8)  /* Inner Shareable (SMP coherent) */
#define PTE_AF                (1ULL << 10) /* Access Flag (must be 1) */
#define PTE_PXN               (1ULL << 53) /* Privileged Execute Never */
#define PTE_UXN               (1ULL << 54) /* Unprivileged Execute Never */

#define BLOCK_NORMAL_WB (PTE_BLOCK | PTE_ATTR_IDX(MAIR_IDX_NORMAL_WB) | \
                         PTE_AP_RW_EL1 | PTE_SH_INNER | PTE_AF)

#define BLOCK_NORMAL_NC (PTE_BLOCK | PTE_ATTR_IDX(MAIR_IDX_NORMAL_NC) | \
                         PTE_AP_RW_EL1 | PTE_SH_OUTER | PTE_AF | PTE_PXN | PTE_UXN)

#define BLOCK_DEVICE    (PTE_BLOCK | PTE_ATTR_IDX(MAIR_IDX_DEVICE_nGnRnE) | \
                         PTE_AP_RW_EL1 | PTE_SH_OUTER | PTE_AF | PTE_PXN | PTE_UXN)

/* 4 KiB-aligned page tables in .bss */
static uint64_t l1_table[512] RA_ALIGNED(4096);
static uint64_t l2_table_0[512] RA_ALIGNED(4096);

void mmu_enable_current_core(void)
{
    /* 1. Program Memory Attribute Indirection Register (MAIR_EL1) */
    __asm__ volatile("msr mair_el1, %0" :: "r"(MAIR_VALUE));

    /*
     * 2. Configure Translation Control Register (TCR_EL1):
     *    - T0SZ = 25 (39-bit VA space -> starts at L1)
     *    - IRGN0/ORGN0 = 0b01 (Write-Back Read/Write-Allocate for table walks)
     *    - SH0 = 0b11 (Inner Shareable table walks)
     *    - TG0 = 0b00 (4 KiB granule)
     *    - EPD1 = 1 (Disable upper VA half TTBR1_EL1 for Phase 1)
     *    - IPS = hardware PARange from ID_AA64MMFR0_EL1[3:0]
     */
    uint64_t mmfr0;
    __asm__ volatile("mrs %0, id_aa64mmfr0_el1" : "=r"(mmfr0));
    uint64_t pa_range = mmfr0 & 0x7ULL;

    uint64_t tcr =
        (25ULL << 0)      | /* T0SZ  = 25 (39-bit VA) */
        (1ULL  << 8)      | /* IRGN0 = WB WA */
        (1ULL  << 10)     | /* ORGN0 = WB WA */
        (3ULL  << 12)     | /* SH0   = Inner Shareable */
        (0ULL  << 14)     | /* TG0   = 4 KiB */
        (1ULL  << 23)     | /* EPD1  = Disable TTBR1_EL1 */
        (pa_range << 32);   /* IPS   = Physical Address size */

    __asm__ volatile("msr tcr_el1, %0" :: "r"(tcr));

    /* 3. Load physical base address of L1 page table into TTBR0_EL1 */
    uint64_t ttbr0 = (uint64_t)(uintptr_t)l1_table;
    __asm__ volatile("msr ttbr0_el1, %0" :: "r"(ttbr0));
    ra_isb();

    /* 4. Invalidate any stale TLB entries before turning on the MMU */
    __asm__ volatile(
        "tlbi vmalle1\n"
        "dsb  ish\n"
        "isb\n"
        ::: "memory"
    );

    /* 5. Enable MMU (M=bit 0), Data Cache (C=bit 2), Instruction Cache (I=bit 12) */
    uint64_t sctlr;
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    sctlr |= (1ULL << 0) | (1ULL << 2) | (1ULL << 12);
    sctlr &= ~((1ULL << 1) | (1ULL << 19)); /* Clear strict alignment & WXN */
    __asm__ volatile(
        "msr sctlr_el1, %0\n"
        "dsb sy\n"
        "isb\n"
        :: "r"(sctlr) : "memory"
    );
}

void mmu_init(void)
{
    /* Zero both tables */
    for (uint32_t i = 0; i < 512; i++) {
        l1_table[i] = 0;
        l2_table_0[i] = 0;
    }

    /* Populate L2 Table for the first 1 GiB (512 blocks of 2 MiB each) */
    for (uint32_t i = 0; i < 512; i++) {
        uint64_t phys = (uint64_t)i * 0x200000ULL; /* i * 2 MiB */

        if (phys < 0x38000000ULL) {
            /* 0x00000000 - 0x37FFFFFF: Main kernel & user SDRAM (cached) */
            l2_table_0[i] = phys | BLOCK_NORMAL_WB;
        } else if (phys < 0x3F000000ULL) {
            /* 0x38000000 - 0x3EFFFFFF: GPU split / HDMI framebuffer (non-cached) */
            l2_table_0[i] = phys | BLOCK_NORMAL_NC;
        } else {
            /* 0x3F000000 - 0x3FFFFFFF: BCM2837 peripheral MMIO registers */
            l2_table_0[i] = phys | BLOCK_DEVICE;
        }
    }

    /* L1[0]: 0x00000000 - 0x3FFFFFFF via L2 table */
    l1_table[0] = ((uint64_t)(uintptr_t)l2_table_0) | PTE_TABLE;

    /* L1[1]: 0x40000000 - 0x7FFFFFFF (ARM Local Peripherals) as 1 GiB Device block */
    l1_table[1] = 0x40000000ULL | BLOCK_DEVICE;

    /* Ensure all descriptor writes reach SDRAM before enabling MMU */
    ra_dsb();
    ra_isb();

    /* Activate MMU on Core 0 */
    mmu_enable_current_core();
}

bool mmu_is_enabled(void)
{
    uint64_t sctlr;
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    return (sctlr & 1ULL) != 0;
}

void mmu_clean_invalidate_range(uintptr_t start, size_t size)
{
    /* Cortex-A53 data cache line size is 64 bytes */
    const uintptr_t line_size = 64;
    uintptr_t addr = start & ~(line_size - 1);
    uintptr_t end  = start + size;

    ra_dsb();
    while (addr < end) {
        __asm__ volatile("dc civac, %0" :: "r"(addr) : "memory");
        addr += line_size;
    }
    ra_dsb();
    ra_isb();
}

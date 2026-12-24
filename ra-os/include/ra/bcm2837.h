/*
 * Ra OS — BCM2837B0 Hardware Register Map & Low-Level MMIO Helpers
 * Target: Raspberry Pi 3 Model B+ (1 GB RAM, MMIO Base 0x3F000000)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Didactic overview of the Raspberry Pi 3 physical address space:
 *   0x00000000 - 0x3EFFFFFF : SDRAM (1008 MiB usable + GPU split at top)
 *   0x3F000000 - 0x3FFFFFFF : VideoCore / BCM2837 Peripheral MMIO registers
 *   0x40000000 - 0x4003FFFF : ARM Local Peripherals (core timers, mailboxes)
 *
 * Note on memory barriers:
 *   On ARMv8 (Cortex-A53), peripheral accesses can be reordered relative to
 *   normal RAM accesses unless separated by Data Synchronization Barriers
 *   (dsb) or mapped as Device-nGnRnE in the MMU page tables.
 */

#ifndef RA_BCM2837_H
#define RA_BCM2837_H

#include "ra/types.h"

/* Base physical address of BCM2837B0 peripherals on Raspberry Pi 3B+ */
#define BCM2837_PERIPH_BASE      0x3F000000UL
#define BCM2837_ARM_LOCAL_BASE   0x40000000UL

/* Total physical RAM on Raspberry Pi 3 Model B+ (1 GiB) */
#define BCM2837_RAM_SIZE         0x40000000UL

/* ============================================================================
 * System Timer (1 MHz free-running 64-bit counter)
 * ============================================================================ */
#define SYSTIMER_BASE            (BCM2837_PERIPH_BASE + 0x00003000UL)
#define SYSTIMER_CS              (SYSTIMER_BASE + 0x00UL)
#define SYSTIMER_CLO             (SYSTIMER_BASE + 0x04UL) /* Lower 32 bits */
#define SYSTIMER_CHI             (SYSTIMER_BASE + 0x08UL) /* Upper 32 bits */
#define SYSTIMER_C0              (SYSTIMER_BASE + 0x0CUL)
#define SYSTIMER_C1              (SYSTIMER_BASE + 0x10UL)
#define SYSTIMER_C2              (SYSTIMER_BASE + 0x14UL)
#define SYSTIMER_C3              (SYSTIMER_BASE + 0x18UL)

/* ============================================================================
 * VideoCore IV Mailbox (ARM <-> GPU communication channel)
 * ============================================================================ */
#define MBOX_BASE                (BCM2837_PERIPH_BASE + 0x0000B880UL)
#define MBOX_READ                (MBOX_BASE + 0x00UL)
#define MBOX_STATUS              (MBOX_BASE + 0x18UL)
#define MBOX_WRITE               (MBOX_BASE + 0x20UL)
#define MBOX_FULL                0x80000000U
#define MBOX_EMPTY               0x40000000U

/* ============================================================================
 * GPIO Controller (pins 0..53)
 * ============================================================================ */
#define GPIO_BASE                (BCM2837_PERIPH_BASE + 0x00200000UL)
#define GPFSEL0                  (GPIO_BASE + 0x00UL)
#define GPFSEL1                  (GPIO_BASE + 0x04UL)
#define GPFSEL2                  (GPIO_BASE + 0x08UL)
#define GPFSEL3                  (GPIO_BASE + 0x0CUL)
#define GPFSEL4                  (GPIO_BASE + 0x10UL)
#define GPFSEL5                  (GPIO_BASE + 0x14UL)
#define GPSET0                   (GPIO_BASE + 0x1CUL)
#define GPCLR0                   (GPIO_BASE + 0x28UL)
#define GPPUD                    (GPIO_BASE + 0x94UL)
#define GPPUDCLK0                (GPIO_BASE + 0x98UL)
#define GPPUDCLK1                (GPIO_BASE + 0x9CUL)

/* ============================================================================
 * PL011 UART0 (Primary hardware UART; mapped to -serial stdio in QEMU raspi3b)
 * ============================================================================ */
#define UART0_BASE               (BCM2837_PERIPH_BASE + 0x00201000UL)
#define UART0_DR                 (UART0_BASE + 0x00UL) /* Data register */
#define UART0_FR                 (UART0_BASE + 0x18UL) /* Flag register */
#define UART0_IBRD               (UART0_BASE + 0x24UL) /* Integer baud divisor */
#define UART0_FBRD               (UART0_BASE + 0x28UL) /* Fractional baud divisor */
#define UART0_LCRH               (UART0_BASE + 0x2CUL) /* Line control */
#define UART0_CR                 (UART0_BASE + 0x30UL) /* Control register */
#define UART0_IMSC               (UART0_BASE + 0x38UL) /* Interrupt mask */
#define UART0_ICR                (UART0_BASE + 0x44UL) /* Interrupt clear */

/* ============================================================================
 * EMMC / SDHCI Controller (microSD card slot)
 * ============================================================================ */
#define EMMC_BASE                (BCM2837_PERIPH_BASE + 0x00300000UL)
#define EMMC_ARG2                (EMMC_BASE + 0x00UL)
#define EMMC_BLKSIZECNT          (EMMC_BASE + 0x04UL)
#define EMMC_ARG1                (EMMC_BASE + 0x08UL)
#define EMMC_CMDTM               (EMMC_BASE + 0x0CUL)
#define EMMC_RESP0               (EMMC_BASE + 0x10UL)
#define EMMC_RESP1               (EMMC_BASE + 0x14UL)
#define EMMC_RESP2               (EMMC_BASE + 0x18UL)
#define EMMC_RESP3               (EMMC_BASE + 0x1CUL)
#define EMMC_DATA                (EMMC_BASE + 0x20UL)
#define EMMC_STATUS              (EMMC_BASE + 0x24UL)
#define EMMC_CONTROL0            (EMMC_BASE + 0x28UL)
#define EMMC_CONTROL1            (EMMC_BASE + 0x2CUL)
#define EMMC_INTERRUPT           (EMMC_BASE + 0x30UL)
#define EMMC_IRPT_MASK           (EMMC_BASE + 0x34UL)
#define EMMC_IRPT_EN             (EMMC_BASE + 0x38UL)
#define EMMC_CONTROL2            (EMMC_BASE + 0x3CUL)
#define EMMC_SLOTISR_VER         (EMMC_BASE + 0xFCUL)

/* ============================================================================
 * Synopsys DesignWare USB 2.0 OTG Controller (DWC2)
 * On Raspberry Pi 3B+, this single OTG host feeds the onboard LAN7515 USB hub
 * providing the 4 physical USB-A ports and Ethernet.
 * ============================================================================ */
#define USB_DWC2_BASE            (BCM2837_PERIPH_BASE + 0x00980000UL)
#define DWC2_GOTGCTL             (USB_DWC2_BASE + 0x000UL)
#define DWC2_GAHBCFG             (USB_DWC2_BASE + 0x008UL)
#define DWC2_GUSBCFG             (USB_DWC2_BASE + 0x00CUL)
#define DWC2_GRSTCTL             (USB_DWC2_BASE + 0x010UL)
#define DWC2_GINTSTS             (USB_DWC2_BASE + 0x014UL)
#define DWC2_GINTMSK             (USB_DWC2_BASE + 0x018UL)
#define DWC2_GSNPSID             (USB_DWC2_BASE + 0x040UL) /* Synopsys Core ID */
#define DWC2_GHWCFG1             (USB_DWC2_BASE + 0x044UL)
#define DWC2_GHWCFG2             (USB_DWC2_BASE + 0x048UL)
#define DWC2_GHWCFG3             (USB_DWC2_BASE + 0x04CUL)
#define DWC2_GHWCFG4             (USB_DWC2_BASE + 0x050UL)
#define DWC2_HCFG                (USB_DWC2_BASE + 0x400UL)
#define DWC2_HPRT0               (USB_DWC2_BASE + 0x440UL) /* Host port status */

/* ============================================================================
 * Raspberry Pi 3 AArch64 Firmware Spin-Table (secondary cores 1..3)
 * Writing a function address here and executing SEV wakes secondary cores.
 * ============================================================================ */
#define RPI3_SPIN_TABLE_CORE1    0x000000E0UL
#define RPI3_SPIN_TABLE_CORE2    0x000000E8UL
#define RPI3_SPIN_TABLE_CORE3    0x000000F0UL

/* ============================================================================
 * Inline MMIO accessors and ARMv8 architectural barriers
 * ============================================================================ */
static inline void ra_dsb(void)
{
    __asm__ volatile("dsb sy" ::: "memory");
}

static inline void ra_dmb(void)
{
    __asm__ volatile("dmb sy" ::: "memory");
}

static inline void ra_isb(void)
{
    __asm__ volatile("isb" ::: "memory");
}

static inline void ra_sev(void)
{
    __asm__ volatile("sev" ::: "memory");
}

static inline void ra_wfe(void)
{
    __asm__ volatile("wfe" ::: "memory");
}

static inline void mmio_write(uintptr_t reg, uint32_t data)
{
    *(volatile uint32_t *)reg = data;
}

static inline uint32_t mmio_read(uintptr_t reg)
{
    return *(volatile uint32_t *)reg;
}

static inline void cpu_delay_cycles(uint64_t cycles)
{
    while (cycles--) {
        __asm__ volatile("nop");
    }
}

/* Read current ARMv8 CPU core ID (0..3 on Cortex-A53 quad-core) */
static inline uint32_t ra_cpu_id(void)
{
    uint64_t mpidr;
    __asm__ volatile("mrs %0, mpidr_el1" : "=r"(mpidr));
    return (uint32_t)(mpidr & 0x3UL);
}

/* Read current Exception Level (0..3) */
static inline uint32_t ra_current_el(void)
{
    uint64_t el;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    return (uint32_t)((el >> 2) & 0x3UL);
}

#endif /* RA_BCM2837_H */

/*
 * Ra OS — AArch64 Startup & Multi-Core (SMP) Bootstrap
 * Target: Raspberry Pi 3 Model B+ (BCM2837B0, 4x ARM Cortex-A53)
 * Load address: 0x00080000 (kernel8.img)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Didactic walkthrough of the boot sequence:
 * 1. The GPU firmware (start.elf with arm_64bit=1) loads kernel8.img at
 *    0x80000 and starts Core 0 here in EL2 (or occasionally EL3/EL1 depending
 *    on firmware/hypervisor). Cores 1..3 are parked in firmware's spin-table
 *    at physical addresses 0xE0, 0xE8, 0xF0 waiting for a non-zero jump address
 *    and a SEV event.
 * 2. Both Core 0 (_start) and secondary cores (_secondary_entry) drop down to
 *    EL1 (AArch64 kernel privilege level) with interrupts masked and a clean
 *    SCTLR_EL1.
 * 3. Each core receives its own 64 KiB stack defined in boot/linker.ld and
 *    installs the EL1 exception vector table (VBAR_EL1).
 * 4. Core 0 zeroes the .bss section and jumps into C at kernel_main().
 * 5. When kernel_main() calls smp_init(), Cores 1..3 wake up at
 *    _secondary_entry and enter smp_secondary_main(core_id).
 */

.section ".text.boot"
.global _start
.global _secondary_entry

_start:
    /* Identify which Cortex-A53 core is running (MPIDR_EL1 bits [1:0]) */
    mrs     x0, mpidr_el1
    and     x0, x0, #0x3
    cbz     x0, .Lcore0_drop_el

    /*
     * Defensive path: if a secondary core entered _start directly instead of
     * being parked in the firmware spin-table, wait here until Core 0 clears
     * .bss and signals smp_boot_gate = 1.
     */
.Lwait_gate:
    adrp    x1, smp_boot_gate
    add     x1, x1, :lo12:smp_boot_gate
    ldr     w2, [x1]
    cbnz    w2, _secondary_entry
    wfe
    b       .Lwait_gate

/* ============================================================================
 * Core 0 primary boot path
 * ============================================================================ */
.Lcore0_drop_el:
    bl      .Ldrop_to_el1

    /* Install EL1 exception vector table */
    adrp    x0, ra_exception_vectors
    add     x0, x0, :lo12:ra_exception_vectors
    msr     vbar_el1, x0
    isb

    /* Assign Core 0 dedicated stack (__stack_core0_top) */
    adrp    x0, __stack_core0_top
    add     x0, x0, :lo12:__stack_core0_top
    mov     sp, x0

    /* Clear the .bss section (zero-initialized globals) in 8-byte chunks */
    adrp    x0, __bss_start
    add     x0, x0, :lo12:__bss_start
    adrp    x1, __bss_end
    add     x1, x1, :lo12:__bss_end
.Lbss_loop:
    cmp     x0, x1
    b.hs    .Lbss_done
    str     xzr, [x0], #8
    b       .Lbss_loop
.Lbss_done:

    /* Ensure .bss writes are visible before entering C code */
    dsb     sy
    isb

    /* Transfer control to the C kernel entry point */
    bl      kernel_main

    /* kernel_main should never return; halt safely if it does */
.Lhalt:
    wfe
    b       .Lhalt

/* ============================================================================
 * Secondary cores (1, 2, 3) entry point
 * Written to firmware spin-table slots 0xE0, 0xE8, 0xF0 by smp_init().
 * ============================================================================ */
_secondary_entry:
    bl      .Ldrop_to_el1

    /* Install EL1 exception vector table on this secondary core */
    adrp    x0, ra_exception_vectors
    add     x0, x0, :lo12:ra_exception_vectors
    msr     vbar_el1, x0
    isb

    /* Select this core's private 64 KiB stack based on MPIDR_EL1[1:0] */
    mrs     x0, mpidr_el1
    and     x0, x0, #0x3

    cmp     x0, #1
    b.eq    .Lstack_c1
    cmp     x0, #2
    b.eq    .Lstack_c2
    cmp     x0, #3
    b.eq    .Lstack_c3
    b       .Lhalt

.Lstack_c1:
    adrp    x1, __stack_core1_top
    add     x1, x1, :lo12:__stack_core1_top
    b       .Lstack_ready
.Lstack_c2:
    adrp    x1, __stack_core2_top
    add     x1, x1, :lo12:__stack_core2_top
    b       .Lstack_ready
.Lstack_c3:
    adrp    x1, __stack_core3_top
    add     x1, x1, :lo12:__stack_core3_top

.Lstack_ready:
    mov     sp, x1
    /* Pass core_id in x0 to C handler smp_secondary_main(uint32_t core_id) */
    bl      smp_secondary_main
    b       .Lhalt

/* ============================================================================
 * Helper: .Ldrop_to_el1
 * Transitions from EL3 -> EL2 -> EL1 (or directly EL2 -> EL1) in AArch64.
 * Preserves x30 (link register) so it can be called with `bl`.
 * ============================================================================ */
.Ldrop_to_el1:
    mov     x9, x30                 /* Save caller return address */

    mrs     x0, CurrentEL
    lsr     x0, x0, #2
    and     x0, x0, #0x3

    cmp     x0, #3
    b.eq    .Lfrom_el3
    cmp     x0, #2
    b.eq    .Lfrom_el2
    b       .Lin_el1                /* Already running at EL1 */

.Lfrom_el3:
    /*
     * SCR_EL3:
     *   bit 10 (RW)  = 1 -> Lower level (EL2) is AArch64
     *   bit  8 (HCE) = 1 -> Enable HVC instructions
     *   bit  7 (SMD) = 0 -> SMC enabled
     *   bit  0 (NS)  = 1 -> Non-secure state for EL2/EL1
     */
    mov     x0, #0x5b1
    msr     scr_el3, x0

    /* SPSR_EL3: mask DAIF (0x3C0) and target EL2h (0x9) */
    mov     x0, #0x3c9
    msr     spsr_el3, x0

    adr     x0, .Lfrom_el2
    msr     elr_el3, x0
    eret

.Lfrom_el2:
    /* Allow EL1 to read the ARM generic physical timer/counter */
    mrs     x0, cnthctl_el2
    orr     x0, x0, #0x3            /* EL1PCTEN | EL1PCEN */
    msr     cnthctl_el2, x0
    msr     cntvoff_el2, xzr        /* Zero virtual offset */

    /*
     * HCR_EL2:
     *   bit 31 (RW) = 1 -> EL1 executes in 64-bit AArch64 state
     */
    mov     x0, #(1 << 31)
    msr     hcr_el2, x0

    /*
     * SCTLR_EL1: known clean reset state (MMU=0, D-cache=0, I-cache=0,
     * little-endian, mandatory RES1 bits set per ARMv8-A ARM).
     */
    ldr     x0, =0x30d00800
    msr     sctlr_el1, x0

    /* Disable trapping of FP/SIMD instructions at EL1/EL0 */
    mov     x0, #(3 << 20)
    msr     cpacr_el1, x0

    /* SPSR_EL2: mask DAIF (0x3C0) and target EL1h (0x5 -> uses SP_EL1) */
    mov     x0, #0x3c5
    msr     spsr_el2, x0

    adr     x0, .Lin_el1
    msr     elr_el2, x0
    eret

.Lin_el1:
    /* Ensure FP/SIMD is also untrapped if firmware entered directly in EL1 */
    mov     x0, #(3 << 20)
    msr     cpacr_el1, x0
    isb
    mov     x30, x9
    ret

/* Non-BSS gate variable so secondary cores waiting in .Lwait_gate don't race .bss */
.section ".data"
.align 4
.global smp_boot_gate
smp_boot_gate:
    .word 0

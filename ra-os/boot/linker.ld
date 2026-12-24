/* ============================================================================
 * Ra OS — Linker Script for Raspberry Pi 3 Model B+ (BCM2837B0, AArch64)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * The Raspberry Pi 3 firmware (start.elf with arm_64bit=1 in config.txt) and
 * QEMU (-M raspi3b) load kernel8.img at physical address 0x00080000 and jump
 * to it on all four Cortex-A53 cores (with secondary cores parked by firmware
 * at spin-table addresses 0xE0, 0xE8, 0xF0).
 * ============================================================================ */

ENTRY(_start)

PHDRS
{
    text   PT_LOAD FLAGS(5); /* R | X */
    rodata PT_LOAD FLAGS(4); /* R */
    data   PT_LOAD FLAGS(6); /* R | W */
}

SECTIONS
{
    /* Standard AArch64 kernel load address on Raspberry Pi 3 */
    . = 0x00080000;
    __kernel_start = .;

    /* Executable code: .text.boot MUST come first at exact 0x80000 */
    .text : ALIGN(4096)
    {
        __text_start = .;
        KEEP(*(.text.boot))
        *(.text .text.*)
        . = ALIGN(4096);
        __text_end = .;
    } :text

    /* Read-only data (strings, embedded 8x16 bitmap font, lookup tables) */
    .rodata : ALIGN(4096)
    {
        __rodata_start = .;
        *(.rodata .rodata.*)
        . = ALIGN(4096);
        __rodata_end = .;
    } :rodata

    /* Initialized mutable data */
    .data : ALIGN(4096)
    {
        __data_start = .;
        *(.data .data.*)
        . = ALIGN(4096);
        __data_end = .;
    } :data

    /* Uninitialized zero-filled data (cleared by core 0 in boot.S) */
    .bss (NOLOAD) : ALIGN(4096)
    {
        __bss_start = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(16);
        __bss_end = .;
    } :data

    /* Dedicated 64 KiB kernel stack per Cortex-A53 core (4 cores = 256 KiB) */
    .stacks (NOLOAD) : ALIGN(4096)
    {
        __stacks_start = .;
        . += 0x10000;
        __stack_core0_top = .;
        . += 0x10000;
        __stack_core1_top = .;
        . += 0x10000;
        __stack_core2_top = .;
        . += 0x10000;
        __stack_core3_top = .;
        __stacks_end = .;
    } :data

    . = ALIGN(4096);
    __kernel_end = .;

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}

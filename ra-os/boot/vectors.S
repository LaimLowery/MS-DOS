/*
 * Ra OS — AArch64 EL1 Exception Vector Table
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * ARMv8 requires VBAR_EL1 to be 2048-byte (2^11) aligned, with 16 entries of
 * 128 bytes (0x80) each covering Synchronous, IRQ, FIQ, and SError across:
 *   - Current EL with SP0
 *   - Current EL with SPx (used by Ra OS kernel in EL1h)
 *   - Lower EL using AArch64 (future user space EL0)
 *   - Lower EL using AArch32
 */

.section ".text"
.align 11
.global ra_exception_vectors

.macro VECTOR_ENTRY handler_id
    .align 7
    mov     x0, #\handler_id
    mrs     x1, esr_el1
    mrs     x2, elr_el1
    mrs     x3, far_el1
    b       ra_exception_common
.endm

ra_exception_vectors:
    /* Current EL with SP0 */
    VECTOR_ENTRY 0
    VECTOR_ENTRY 1
    VECTOR_ENTRY 2
    VECTOR_ENTRY 3

    /* Current EL with SPx (EL1h — kernel exceptions) */
    VECTOR_ENTRY 4
    VECTOR_ENTRY 5
    VECTOR_ENTRY 6
    VECTOR_ENTRY 7

    /* Lower EL using AArch64 (EL0 — future user applications / DOS layer) */
    VECTOR_ENTRY 8
    VECTOR_ENTRY 9
    VECTOR_ENTRY 10
    VECTOR_ENTRY 11

    /* Lower EL using AArch32 */
    VECTOR_ENTRY 12
    VECTOR_ENTRY 13
    VECTOR_ENTRY 14
    VECTOR_ENTRY 15

ra_exception_common:
    /* Call C diagnostic handler; it reports fault registers and halts core */
    bl      ra_handle_exception
1:
    wfe
    b       1b

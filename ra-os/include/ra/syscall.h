/*
 * Ra OS — System Call Abstraction Layer (Inspired by MS-DOS 4.0 INT 21h)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Conceptual lineage:
 *   In MS-DOS 4.0 (see v4.0/src/DOS/DISPATCH.ASM), user programs invoke OS
 *   services via software interrupt INT 21h with the function code in AH.
 *   Ra OS adapts this clean service-table model to 64-bit AArch64 (ready to
 *   back SVC #0x21 traps from EL0 user-mode programs in Phase 2).
 */

#ifndef RA_SYSCALL_H
#define RA_SYSCALL_H

#include "ra/types.h"

/* Classic MS-DOS INT 21h function numbers (AH) */
#define DOS_FN_WRITE_CHAR     0x02U /* DL = character to output */
#define DOS_FN_WRITE_STRING   0x09U /* ptr = '$'-terminated string */
#define DOS_FN_GET_VERSION    0x30U /* Returns major/minor + Ra signature */
#define DOS_FN_OPEN_FILE      0x3DU /* ptr = filename, AL = mode -> handle */
#define DOS_FN_CLOSE_FILE     0x3EU /* BX = file handle */
#define DOS_FN_READ_FILE      0x3FU /* BX = handle, CX = count, ptr = buf */
#define DOS_FN_WRITE_FILE     0x40U /* BX = handle, CX = count, ptr = buf */
#define DOS_FN_ALLOC_MEM      0x48U /* BX = paragraphs (16B units) -> ptr */
#define DOS_FN_FREE_MEM       0x49U /* ptr = block to release */
#define DOS_FN_EXIT           0x4CU /* AL = exit status code */

/* Standard DOS error codes (returned in ret_ax when carry_flag == 1) */
#define DOS_ERR_INVALID_FUNC  0x01U
#define DOS_ERR_FILE_NOTFOUND 0x02U
#define DOS_ERR_TOO_MANY_OPEN 0x04U
#define DOS_ERR_ACCESS_DENIED 0x05U
#define DOS_ERR_INVALID_HDL   0x06U
#define DOS_ERR_NO_MEMORY     0x08U

typedef struct {
    uint8_t  ah;         /* Service selector (INT 21h function code) */
    uint8_t  al;         /* Sub-function / exit code / open mode */
    uint32_t bx;         /* Handle or paragraph count */
    uint32_t cx;         /* Byte count */
    uint32_t dx;         /* Character or auxiliary parameter */
    void    *ptr;        /* 64-bit buffer/string pointer (modern DS:DX) */
    uint32_t ret_ax;     /* Return value (or error code if carry_flag != 0) */
    uint32_t ret_bx;     /* Secondary return value */
    uint8_t  carry_flag; /* 0 = success, 1 = error (classic x86 CF semantics) */
} ra_dos_regs_t;

typedef void (*ra_console_putc_fn)(char c);

/* Initialize the syscall table and file-handle pool */
void syscall_init(void);

/* Attach a console output callback (e.g. GUI terminal + UART) */
void syscall_set_console_sink(ra_console_putc_fn fn);

/* Dispatch a DOS-style service call */
void ra_dos_syscall(ra_dos_regs_t *regs);

#endif /* RA_SYSCALL_H */

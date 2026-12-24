/*
 * Ra OS — System Call Dispatcher (INT 21h Conceptual Evolution)
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#include "ra/syscall.h"
#include "ra/fat32.h"
#include "ra/mm.h"
#include "ra/string.h"
#include "ra/uart.h"

#define DOS_MAX_HANDLES 16U
#define DOS_FIRST_FILE_HANDLE 3U /* 0=STDIN, 1=STDOUT, 2=STDERR */

typedef struct {
    bool         in_use;
    fat32_file_t file;
    uint32_t     offset;
} dos_handle_t;

static dos_handle_t       handle_table[DOS_MAX_HANDLES];
static ra_console_putc_fn console_sink = NULL;
static uint8_t            last_exit_code = 0;

static void emit_console_char(char c)
{
    if (console_sink) {
        console_sink(c);
    } else {
        uart_putc(c);
    }
}

void syscall_init(void)
{
    memset(handle_table, 0, sizeof(handle_table));
    last_exit_code = 0;
}

void syscall_set_console_sink(ra_console_putc_fn fn)
{
    console_sink = fn;
}

void ra_dos_syscall(ra_dos_regs_t *regs)
{
    if (!regs) {
        return;
    }

    regs->carry_flag = 0;
    regs->ret_ax = 0;
    regs->ret_bx = 0;

    switch (regs->ah) {
    case DOS_FN_WRITE_CHAR:
        emit_console_char((char)(regs->dx & 0xFFU));
        regs->ret_ax = regs->dx & 0xFFU;
        break;

    case DOS_FN_WRITE_STRING: {
        /* Classic MS-DOS INT 21h AH=09h: print until '$' terminator */
        const char *s = (const char *)regs->ptr;
        if (!s) {
            regs->carry_flag = 1;
            regs->ret_ax = DOS_ERR_ACCESS_DENIED;
            break;
        }
        while (*s && *s != '$') {
            emit_console_char(*s++);
        }
        regs->ret_ax = '$';
        break;
    }

    case DOS_FN_GET_VERSION:
        /*
         * AL = 4, AH = 0 -> conceptual MS-DOS 4.00 compatibility level.
         * BX = 0x5241 ("RA") -> identifies Ra OS 64-bit native kernel.
         */
        regs->ret_ax = 0x0004U; /* Major=4 (low byte), Minor=0 (high byte) */
        regs->ret_bx = 0x5241U; /* "RA" */
        break;

    case DOS_FN_OPEN_FILE: {
        const char *path = (const char *)regs->ptr;
        if (!path || !fat32_is_mounted()) {
            regs->carry_flag = 1;
            regs->ret_ax = DOS_ERR_FILE_NOTFOUND;
            break;
        }
        uint32_t slot = DOS_MAX_HANDLES;
        for (uint32_t i = DOS_FIRST_FILE_HANDLE; i < DOS_MAX_HANDLES; i++) {
            if (!handle_table[i].in_use) {
                slot = i;
                break;
            }
        }
        if (slot == DOS_MAX_HANDLES) {
            regs->carry_flag = 1;
            regs->ret_ax = DOS_ERR_TOO_MANY_OPEN;
            break;
        }
        if (fat32_open(path, &handle_table[slot].file) != RA_OK) {
            regs->carry_flag = 1;
            regs->ret_ax = DOS_ERR_FILE_NOTFOUND;
            break;
        }
        handle_table[slot].in_use = true;
        handle_table[slot].offset = 0;
        regs->ret_ax = slot;
        break;
    }

    case DOS_FN_CLOSE_FILE:
        if (regs->bx < DOS_FIRST_FILE_HANDLE || regs->bx >= DOS_MAX_HANDLES ||
            !handle_table[regs->bx].in_use) {
            regs->carry_flag = 1;
            regs->ret_ax = DOS_ERR_INVALID_HDL;
            break;
        }
        handle_table[regs->bx].in_use = false;
        break;

    case DOS_FN_READ_FILE: {
        if (regs->bx < DOS_FIRST_FILE_HANDLE || regs->bx >= DOS_MAX_HANDLES ||
            !handle_table[regs->bx].in_use || !regs->ptr) {
            regs->carry_flag = 1;
            regs->ret_ax = DOS_ERR_INVALID_HDL;
            break;
        }
        dos_handle_t *h = &handle_table[regs->bx];
        int32_t n = fat32_read(&h->file, h->offset, regs->ptr, regs->cx);
        if (n < 0) {
            regs->carry_flag = 1;
            regs->ret_ax = DOS_ERR_ACCESS_DENIED;
            break;
        }
        h->offset += (uint32_t)n;
        regs->ret_ax = (uint32_t)n;
        break;
    }

    case DOS_FN_WRITE_FILE: {
        if ((regs->bx == 1 || regs->bx == 2) && regs->ptr) {
            const char *buf = (const char *)regs->ptr;
            for (uint32_t i = 0; i < regs->cx; i++) {
                emit_console_char(buf[i]);
            }
            regs->ret_ax = regs->cx;
        } else {
            regs->carry_flag = 1;
            regs->ret_ax = DOS_ERR_ACCESS_DENIED;
        }
        break;
    }

    case DOS_FN_ALLOC_MEM: {
        /* Allocate BX paragraphs (16 bytes each), matching DOS memory units */
        size_t bytes = (size_t)regs->bx * 16UL;
        void *mem = kmalloc(bytes);
        if (!mem) {
            regs->carry_flag = 1;
            regs->ret_ax = DOS_ERR_NO_MEMORY;
            break;
        }
        regs->ptr = mem;
        regs->ret_ax = (uint32_t)((uintptr_t)mem & 0xFFFFFFFFUL);
        break;
    }

    case DOS_FN_FREE_MEM:
        if (!regs->ptr) {
            regs->carry_flag = 1;
            regs->ret_ax = DOS_ERR_NO_MEMORY;
            break;
        }
        kfree(regs->ptr);
        break;

    case DOS_FN_EXIT:
        last_exit_code = regs->al;
        regs->ret_ax = last_exit_code;
        break;

    default:
        regs->carry_flag = 1;
        regs->ret_ax = DOS_ERR_INVALID_FUNC;
        break;
    }
}

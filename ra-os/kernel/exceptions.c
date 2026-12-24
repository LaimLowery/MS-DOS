/*
 * Ra OS — EL1 Exception Diagnostic Handler
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#include "ra/bcm2837.h"
#include "ra/types.h"
#include "ra/uart.h"

static const char *const exception_names[16] = {
    "Sync (EL1t)",  "IRQ (EL1t)",  "FIQ (EL1t)",  "SError (EL1t)",
    "Sync (EL1h)",  "IRQ (EL1h)",  "FIQ (EL1h)",  "SError (EL1h)",
    "Sync (EL0-64)","IRQ (EL0-64)","FIQ (EL0-64)","SError (EL0-64)",
    "Sync (EL0-32)","IRQ (EL0-32)","FIQ (EL0-32)","SError (EL0-32)"
};

void ra_handle_exception(uint64_t vector_id, uint64_t esr,
                         uint64_t elr, uint64_t far)
{
    const char *name = (vector_id < 16) ? exception_names[vector_id] : "Unknown";
    uint32_t ec = (uint32_t)((esr >> 26) & 0x3FUL);

    uart_printf("\r\n[RA PANIC] CPU%u Exception: %s (EC=0x%02x)\r\n",
                ra_cpu_id(), name, ec);
    uart_printf("  ESR_EL1 = 0x%016lx\r\n", esr);
    uart_printf("  ELR_EL1 = 0x%016lx\r\n", elr);
    uart_printf("  FAR_EL1 = 0x%016lx\r\n", far);
    uart_puts("  Core halted.\r\n");

    for (;;) {
        ra_wfe();
    }
}

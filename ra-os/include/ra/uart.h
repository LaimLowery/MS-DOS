/*
 * Ra OS — PL011 UART0 Serial Console & BCM2837 System Timer
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_UART_H
#define RA_UART_H

#include "ra/types.h"

/* Initialize PL011 UART0 on GPIO 14/15 at 115200 8N1 */
void uart_init(void);

/* Blocking transmit of one byte or NUL-terminated string */
void uart_putc(char c);
void uart_puts(const char *s);
void uart_printf(const char *fmt, ...);

/* Non-blocking receive; returns true if a character was read into *out */
bool uart_try_getc(char *out);

/* BCM2837 1 MHz free-running System Timer helpers */
uint64_t timer_get_us(void);
void     timer_delay_us(uint64_t us);
void     timer_delay_ms(uint32_t ms);

#endif /* RA_UART_H */

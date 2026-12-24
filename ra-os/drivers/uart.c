/*
 * Ra OS — PL011 UART0 Driver & BCM2837 1 MHz System Timer
 * Target: Raspberry Pi 3 Model B+ (BCM2837B0)
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Didactic notes:
 * - BCM2837 provides two UARTs: PL011 (UART0, full-featured, 0x3F201000) and
 *   Mini UART (UART1). On Raspberry Pi 3B+, adding `dtoverlay=disable-bt` and
 *   `enable_uart=1` in config.txt maps PL011 UART0 onto GPIO pins 14/15;
 *   QEMU's `-M raspi3b -serial stdio` also attaches directly to PL011 UART0.
 * - The System Timer at 0x3F003000 ticks at exactly 1 MHz (1 tick = 1 us),
 *   giving a reliable hardware timebase independent of CPU clock scaling.
 */

#include "ra/uart.h"
#include "ra/bcm2837.h"
#include "ra/string.h"

/* UART0 Flag Register (UART0_FR) bits */
#define UART_FR_TXFF (1U << 5) /* Transmit FIFO full */
#define UART_FR_RXFE (1U << 4) /* Receive FIFO empty */
#define UART_FR_BUSY (1U << 3) /* UART busy transmitting */

void uart_init(void)
{
    /* 1. Disable UART0 before reconfiguring */
    mmio_write(UART0_CR, 0);
    ra_dsb();

    /* 2. Configure GPIO 14 (TXD0) and GPIO 15 (RXD0) to ALT0 (binary 100) */
    uint32_t sel = mmio_read(GPFSEL1);
    sel &= ~((7U << 12) | (7U << 15));
    sel |=  ((4U << 12) | (4U << 15));
    mmio_write(GPFSEL1, sel);

    /* 3. Disable GPIO pull-up/down on pins 14 & 15 per BCM2835/2837 datasheet */
    mmio_write(GPPUD, 0);
    cpu_delay_cycles(150);
    mmio_write(GPPUDCLK0, (1U << 14) | (1U << 15));
    cpu_delay_cycles(150);
    mmio_write(GPPUDCLK0, 0);

    /* 4. Clear all pending UART interrupts */
    mmio_write(UART0_ICR, 0x7FFU);

    /*
     * 5. Configure baud rate to 115200 assuming default 48 MHz UART clock:
     *    BAUDDIV = 48,000,000 / (16 * 115200) = 26.041666...
     *    IBRD = 26, FBRD = round(0.041666 * 64) = 3
     */
    mmio_write(UART0_IBRD, 26U);
    mmio_write(UART0_FBRD, 3U);

    /* 6. Enable FIFO (bit 4) and 8-bit word length (bits 6:5 = 11 -> 8N1) */
    mmio_write(UART0_LCRH, (1U << 4) | (3U << 5));

    /* 7. Mask all UART interrupts (polling mode for Phase 1 MVP) */
    mmio_write(UART0_IMSC, 0);

    /* 8. Enable UART0 (bit 0), Transmit (bit 8), and Receive (bit 9) */
    mmio_write(UART0_CR, (1U << 0) | (1U << 8) | (1U << 9));
    ra_dsb();
}

void uart_putc(char c)
{
    while (mmio_read(UART0_FR) & UART_FR_TXFF) {
        /* Wait for space in TX FIFO */
    }
    mmio_write(UART0_DR, (uint32_t)(uint8_t)c);
}

void uart_puts(const char *s)
{
    while (*s) {
        if (*s == '\n') {
            uart_putc('\r');
        }
        uart_putc(*s++);
    }
}

void uart_printf(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    k_vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    uart_puts(buf);
}

bool uart_try_getc(char *out)
{
    if (mmio_read(UART0_FR) & UART_FR_RXFE) {
        return false;
    }
    *out = (char)(mmio_read(UART0_DR) & 0xFFU);
    return true;
}

uint64_t timer_get_us(void)
{
    /*
     * Safely read the 64-bit System Timer counter by checking that the upper
     * 32-bit half did not roll over while reading the lower 32-bit half.
     */
    uint32_t hi1, lo, hi2;
    do {
        hi1 = mmio_read(SYSTIMER_CHI);
        lo  = mmio_read(SYSTIMER_CLO);
        hi2 = mmio_read(SYSTIMER_CHI);
    } while (hi1 != hi2);

    return ((uint64_t)hi1 << 32) | (uint64_t)lo;
}

void timer_delay_us(uint64_t us)
{
    uint64_t start = timer_get_us();
    while ((timer_get_us() - start) < us) {
        __asm__ volatile("nop");
    }
}

void timer_delay_ms(uint32_t ms)
{
    timer_delay_us((uint64_t)ms * 1000ULL);
}

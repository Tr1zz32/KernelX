#include <stdint.h>
#define UART0_BASE 0x09000000UL

#define UART_DR     (*(volatile uint32_t *)(UART0_BASE + 0x000))
#define UART_FR     (*(volatile uint32_t *)(UART0_BASE + 0x018))
#define UART_IBRD   (*(volatile uint32_t *)(UART0_BASE + 0x024))
#define UART_FBRD   (*(volatile uint32_t *)(UART0_BASE + 0x028))
#define UART_LCR_H  (*(volatile uint32_t *)(UART0_BASE + 0x02C))
#define UART_CR     (*(volatile uint32_t *)(UART0_BASE + 0x030))
#define UART_ICR    (*(volatile uint32_t *)(UART0_BASE + 0x044))

#define UART_FR_TXFF (1U << 5)

void uart_init(void)
{
    UART_CR = 0;

    UART_ICR = 0x7FF;

    /* 24 MHz, 115200 baud */
    UART_IBRD = 13;
    UART_FBRD = 1;

    /* 8 bits, FIFO enabled */
    UART_LCR_H = (3U << 5) | (1U << 4);

    /* UART, TX and RX enabled */
    UART_CR = (1U << 0) | (1U << 8) | (1U << 9);
}
static volatile int g;
void uart_putc(char c) {
    if (g == 0) {
         uart_init();
         g = 1;
    }
    while (UART_FR & UART_FR_TXFF)
        ;
    UART_DR = (uint32_t)c;
}
void uart_puts(const char *str) {
    while (*str) {
        uart_putc(*str++);
    }
}

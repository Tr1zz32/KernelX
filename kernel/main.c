#include <pl011.h>
#ifndef PL011_DRIVER_H
void uart_putc(char);
void uart_puts(const char *);
#endif
void kernel_main(void) {
    uart_puts("Welcome to microkernel!");
    for (;;)
        __asm__ volatile("wfe");
}

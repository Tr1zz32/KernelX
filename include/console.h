#ifndef PL011_DRIVER_H
#define PL011_DRIVER_H
#include <stdint.h>
void console_init(void);
void con_putc(char c);
void con_puts(const char *str);
void print_u64(uint64_t);
#endif

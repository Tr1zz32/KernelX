#include <console.h>   /* con_putc, con_puts */
#include <stdarg.h>
#include <stdint.h>

static void pad(char c, int n)
{
    while (n-- > 0)
        con_putc(c);
}

static void num(uint64_t v, unsigned base, int neg, int width,
                char fill, int left, const char *digits)
{
    char tmp[20];
    int n = 0;

    do {
        tmp[n++] = digits[v % base];
        v /= base;
    } while (v);

    width -= n + neg;
    if (!left && fill == ' ')
        pad(' ', width);
    if (neg)
        con_putc('-');
    if (!left && fill == '0')
        pad('0', width);
    while (n)
        con_putc(tmp[--n]);
    if (left)
        pad(' ', width);
}

static void vprintk(const char *f, va_list ap)
{
    for (; *f; f++) {
        if (*f != '%') {
            con_putc(*f);
            continue;
        }
        int left = 0, width = 0, lng = 0;
        char fill = ' ';

        for (f++; *f == '-' || *f == '0'; f++) {
            if (*f == '-')
                left = 1;
            else
                fill = '0';
        }
        for (; *f >= '0' && *f <= '9'; f++)
            width = width * 10 + (*f - '0');
        for (; *f == 'l' || *f == 'z'; f++)
            lng = 1;

        const char *dg = *f == 'X' ? "0123456789ABCDEF"
                                   : "0123456789abcdef";
        switch (*f) {
        case 'd':
        case 'i': {
            int64_t v = lng ? va_arg(ap, long) : va_arg(ap, int);
            uint64_t u = v < 0 ? -(uint64_t)v : (uint64_t)v;
            num(u, 10, v < 0, width, fill, left, dg);
            break;
        }
        case 'u':
        case 'x':
        case 'X': {
            uint64_t u = lng ? va_arg(ap, unsigned long)
                             : va_arg(ap, unsigned int);
            num(u, *f == 'u' ? 10 : 16, 0, width, fill, left, dg);
            break;
        }
        case 'p':
            con_putc('0');
            con_putc('x');
            num((uintptr_t)va_arg(ap, void *), 16, 0, 16, '0', 0, dg);
            break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s)
                s = "(null)";
            int n = 0;
            while (s[n])
                n++;
            if (!left)
                pad(' ', width - n);
            while (*s)
                con_putc(*s++);
            if (left)
                pad(' ', width - n);
            break;
        }
        case 'c':
            con_putc((char)va_arg(ap, int));
            break;
        case '%':
            con_putc('%');
            break;
        case '\0':
            return;
        default:
            con_putc('%');
            con_putc(*f);
        }
    }
}

__attribute__((format(printf, 1, 2)))
void printk(const char *f, ...)
{
    uint64_t flags;
    va_list ap;

    __asm__ volatile("mrs %0, daif\n"
                     "msr daifset, #3" : "=r"(flags) :: "memory");
    va_start(ap, f);
    vprintk(f, ap);
    va_end(ap);
    __asm__ volatile("msr daif, %0" :: "r"(flags) : "memory");
}

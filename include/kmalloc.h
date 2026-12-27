#ifndef KMALLOC_H
#define KMALLOC_H
#include <stddef.h>
void  kheap_init(void);
void *kmalloc(size_t n);   /* NULL si no hay memoria */
void  kfree(void *p);
void *memcpy(void *restrict dst, const void *restrict src, size_t n);
void *memset(void *s, int c, size_t n);
#endif

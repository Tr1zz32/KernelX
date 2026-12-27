#include <stddef.h>
#include <stdint.h>

#define HEAP_SIZE (1024 * 1024)

typedef struct {
    size_t size;   /* bytes útiles */
    size_t used;
} Block;           /* 16 bytes */

__attribute__((aligned(16))) static uint8_t heap[HEAP_SIZE];
#define END ((Block *)(heap + HEAP_SIZE))

static Block *next(Block *b)
{
    return (Block *)((uint8_t *)(b + 1) + b->size);
}

void kheap_init(void)   /* llamar antes de kmalloc */
{
    Block *b = (Block *)heap;
    b->size = HEAP_SIZE - sizeof(Block);
    b->used = 0;
}

void *kmalloc(size_t n)
{
    if (n == 0 || n > HEAP_SIZE)
        return NULL;
    n = (n + 15) & ~(size_t)15;

    for (Block *b = (Block *)heap; b < END; b = next(b)) {
        if (b->used || b->size < n)
            continue;
        if (b->size >= n + sizeof(Block) + 16) {  /* partir */
            size_t resto = b->size - n - sizeof(Block);
            b->size = n;
            next(b)->size = resto;
            next(b)->used = 0;
        }
        b->used = 1;
        return b + 1;
    }
    return NULL;
}

void kfree(void *p)
{
    if (!p)
        return;
    ((Block *)p - 1)->used = 0;

    for (Block *b = (Block *)heap; b < END; ) {  /* fusionar libres */
        Block *s = next(b);
        if (s < END && !b->used && !s->used)
            b->size += sizeof(Block) + s->size;
        else
            b = s;
    }
}

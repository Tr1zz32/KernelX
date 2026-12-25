#ifndef FDT_H
#define FDT_H

#include <stddef.h>
#include <stdint.h>

void fdt_init(const void *dtb);
int fdt_find_virtio_mmio(uint64_t *addr_out, uint64_t *size_out);
int fdt_find_virtio_mmio_n(uint64_t *addr_out, uint64_t *size_out, unsigned want_index);
void fdt_debug_dump(void);

#endif

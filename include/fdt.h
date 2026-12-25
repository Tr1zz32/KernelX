#ifndef FDT_H
#define FDT_H

#include <stddef.h>
#include <stdint.h>

void fdt_init(const void *dtb);
int fdt_find_virtio_mmio(uint64_t *addr_out, uint64_t *size_out);
void fdt_debug_dump(void);

#endif

#ifndef VIRTIO_BLK_H
#define VIRTIO_BLK_H

#include <stdint.h>

int virtio_blk_init(uint64_t mmio_base);
int virtio_blk_probe(uint64_t mmio_base);
int virtio_blk_read(uint64_t sector, void *buf);
int virtio_blk_write(uint64_t sector, const void *buf);
uint64_t virtio_blk_capacity_sectors(void);
uint8_t virtio_blk_last_status(void);

#endif

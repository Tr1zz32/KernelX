#ifndef VIRTIO_BLK_H
#define VIRTIO_BLK_H

#include <stdint.h>
#include <vfs/vfsdef.h>
int virtio_blk_init(uint64_t mmio_base);
int virtio_blk_probe(uint64_t mmio_base);
int virtio_blk_read(blkdev *, uint64_t sector, void *buf);
int virtio_blk_write(blkdev *, uint64_t sector, const void *buf);
uint64_t virtio_blk_capacity_sectors(void);
uint8_t virtio_blk_last_status(void);
uint32_t virtio_blk_dbg_version(void);
uint32_t virtio_blk_dbg_status(void);
uint32_t virtio_blk_dbg_queue_max(void);
uint16_t virtio_blk_dbg_used_idx(void);
uint32_t virtio_blk_dbg_used_len(void);
uint32_t virtio_blk_dbg_queue_pfn(void);
uint32_t virtio_blk_dbg_queue_num(void);
uint64_t virtio_blk_dbg_vq_addr(void);
uint16_t virtio_blk_dbg_avail_idx(void);
uint32_t virtio_blk_dbg_magic(void);
uint32_t virtio_blk_dbg_devid(void);
uint32_t virtio_blk_dbg_devfeat(void);

#endif

#include <vfs/vfsdef.h>
#include <console.h>
#include <stdint.h>
#include <kmalloc.h>
#include <stddef.h>
#include <printk.h>
#include <kfs/kfsdef.h>
#define KFS_OK_VERIFY 0U
#define KFS_ENULL 30U
#define KFS_EBAD_MAGIC 31U
#define KFS_EBAD_GEOM 32U
#define KFS_EBAD_LAYOUT 33U
#define KFS_EOVERFLOW 34U

_Static_assert(sizeof(KFSSuperBlock) <= 512, "el superbloque debe caber en un sector");

/* Valida geometria y layout usando solo el superbloque (antes de reservar el bitmap). */
static uint8_t kfs1_sbverify(const blkdev *dev, const KFSSuperBlock *sb)
{
    if (dev->sectors == 0ULL || dev->sector_size < 512U ||
        (dev->sector_size & (dev->sector_size - 1U)) != 0U) {
        return KFS_EBAD_GEOM;
    }
    if (dev->sectors > (UINT64_MAX / dev->sector_size)) {
        return KFS_EOVERFLOW;
    }
    if (sb->magic != KFS1_MAGIC) {
        return KFS_EBAD_MAGIC;
    }
    if (sb->sectors == 0U || (uint64_t)sb->sectors > dev->sectors) {
        return KFS_EBAD_GEOM;
    }
    uint64_t expected_bmp_bytes = ((uint64_t)sb->sectors + 7ULL) / 8ULL;
    if (sb->bitmap_sectors == 0U ||
        (uint64_t)sb->bitmap_sectors * dev->sector_size < expected_bmp_bytes) {
        return KFS_EBAD_LAYOUT;
    }
    /* El sector 0 es del superbloque */
    if (sb->bitmap_start == 0U || sb->data_start == 0U ||
        (sb->table_sectors > 0U && sb->table_start == 0U)) {
        return KFS_EBAD_LAYOUT;
    }
    uint64_t bmp_end = (uint64_t)sb->bitmap_start + sb->bitmap_sectors;
    uint64_t tbl_end = (uint64_t)sb->table_start + sb->table_sectors;
    if ((uint64_t)sb->bitmap_start >= sb->sectors || bmp_end > sb->sectors) {
        return KFS_EBAD_LAYOUT;
    }
    if ((uint64_t)sb->table_start >= sb->sectors || tbl_end > sb->sectors) {
        return KFS_EBAD_LAYOUT;
    }
    if ((uint64_t)sb->data_start >= sb->sectors) {
        return KFS_EBAD_LAYOUT;
    }
    if (sb->table_sectors > 0U && !(bmp_end <= sb->table_start || tbl_end <= sb->bitmap_start)) {
        return KFS_EBAD_LAYOUT;
    }
    if (sb->data_start >= sb->table_start && (uint64_t)sb->data_start < tbl_end) {
        return KFS_EBAD_LAYOUT;
    }
    if (sb->data_start >= sb->bitmap_start && (uint64_t)sb->data_start < bmp_end) {
        return KFS_EBAD_LAYOUT;
    }
    return KFS_OK_VERIFY;
}
uint8_t kfs1_fsverify(const KFSData *d)
{
    if (!d || !d->dev || !d->bitmap) {
        return KFS_ENULL;
    }
    uint8_t err = kfs1_sbverify(d->dev, &d->superblock);
    if (err != KFS_OK_VERIFY) {
        return err;
    }
    uint64_t expected_bmp_bytes = ((uint64_t)d->superblock.sectors + 7ULL) / 8ULL;
    if (d->bitmap_bytes < expected_bmp_bytes) {
        return KFS_EBAD_LAYOUT;
    }
    return KFS_OK_VERIFY;
}
int kfs1_mount(struct BlockDev *dev, void **fs_data)
{
    if (!dev || !fs_data || !dev->read) {
        return VFS_INVALID;
    }
    if (dev->sector_size < 512U || (dev->sector_size & (dev->sector_size - 1U)) != 0U) {
        printk("kfs1-driver: Device %s has an unsupported sector size\n", dev->name);
        return VFS_INVALID;
    }
    KFSData *data = kmalloc(sizeof(KFSData));
    if (!data) {
        return VFS_NO_MEMORY;
    }
    data->dev = dev;
    data->bitmap = NULL;
    data->bitmap_bytes = 0;

    /* dev->read escribe un sector completo: no leer directo sobre el struct */
    uint8_t *sector = kmalloc(dev->sector_size);
    if (!sector) {
        kfree(data);
        return VFS_NO_MEMORY;
    }
    if (dev->read(dev, 0, sector) < 0) {
        kfree(sector);
        kfree(data);
        return VFS_IO_ERROR;
    }
    for (size_t i = 0; i < sizeof(KFSSuperBlock); i++) {
        ((uint8_t *)&data->superblock)[i] = sector[i];
    }
    kfree(sector);

    uint8_t err = kfs1_sbverify(dev, &data->superblock);
    if (err != KFS_OK_VERIFY) {
        kfree(data);
        return err == KFS_EBAD_MAGIC ? VFS_NOTFS : VFS_INVALID;
    }
    uint64_t bitmap_length = (uint64_t)data->superblock.bitmap_sectors * dev->sector_size;
    data->bitmap = kmalloc(bitmap_length);
    if (!data->bitmap) {
        kfree(data);
        return VFS_NO_MEMORY;
    }
    for (uint32_t i = 0; i < data->superblock.bitmap_sectors; i++) {
        if (dev->read(dev, (uint64_t)data->superblock.bitmap_start + i,
                      data->bitmap + ((uint64_t)i * dev->sector_size)) < 0) {
            kfree(data->bitmap);
            kfree(data);
            return VFS_IO_ERROR;
        }
    }
    data->bitmap_bytes = bitmap_length;
    if (kfs1_fsverify(data) != KFS_OK_VERIFY) {
        kfree(data->bitmap);
        kfree(data);
        return VFS_INVALID;
    }
    *fs_data = data;
    return VFS_OK;
}
int kfs1_unmount(void *fs_data)
{
    if (!fs_data) {
        return VFS_INVALID;
    }
    KFSData *data = fs_data;
    kfree(data->bitmap);
    kfree(data);
    return VFS_OK;
}
int kfs_bitmap_get(const uint8_t *bitmap, uint64_t sector)
{
    return (bitmap[sector / 8] >> (sector % 8)) & 1;
}
void kfs_bitmap_set(uint8_t *bitmap, uint64_t sector)
{
    bitmap[sector / 8] |= (uint8_t)(1U << (sector % 8));
}
void kfs_bitmap_clear(uint8_t *bitmap, uint64_t sector)
{
    bitmap[sector / 8] &= (uint8_t)~(1U << (sector % 8));
}


#ifndef KFSDEF_H
#define KFSDEF_H
#define KFS1_MAGIC 0xFE17EF71U
#define KFS1_FILE 0xF001U
#define KFS1_DIRECTORY 0xF020U
#define KFS1_UNDETERMINATED_ENTRY 0xF040U
#define KFS1_FLAG_SYSTEM_MASK 0x0001U
#define KFS1_FLAG_INMUTA_MASK 0x0002U
#define KFS1_FLAG_EXECUT_MASK 0x0004U
#define KFS1_FLAG_ONLYIN_MASK 0x0008U
#define KFS1_INODE_ON 1
#define KFS1_INODE_OFF 0
#include <stdint.h>
#include <vfs/vfsdef.h>
typedef struct {
    uint32_t magic;
    uint32_t sectors;
    uint32_t bitmap_start;
    uint32_t bitmap_sectors;
    uint32_t table_start;
    uint32_t table_sectors;
    uint32_t data_start;
    uint8_t reserved[512 - 7 * sizeof(uint32_t)];
} KFSSuperBlock;
_Static_assert(sizeof(KFSSuperBlock) == 512, "SuperBlock != 1 sector");
typedef struct {
    KFSSuperBlock superblock;
    blkdev *dev;
    uint8_t *bitmap;
    uint64_t bitmap_bytes;
} KFSData;

typedef struct {
    char name[64];
    uint8_t on;
    uint32_t id;
    uint16_t type;
    uint16_t flags;
    uint64_t sector;
    uint64_t sector_count;
    uint32_t parent_id;
    uint64_t kOSmetadata;
    uint8_t reserved[400];
} KFSinode;
_Static_assert(sizeof(KFSinode) == 512, "KFSinode != 512 bytes");

uint8_t kfs1_fsverify(const KFSData *d);
int kfs1_mount(struct BlockDev *dev, void **fs_data);
int kfs1_unmount(void *fs_data);
int kfs_bitmap_get(const uint8_t *bitmap, uint64_t sector);
void kfs_bitmap_set(uint8_t *bitmap, uint64_t sector);
void kfs_bitmap_clear(uint8_t *bitmap, uint64_t sector);
#endif


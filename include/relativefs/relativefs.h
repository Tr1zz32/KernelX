#ifndef RELATIVEFS_H
#define RELATIVEFS_H
/*
 * RelativeFS on-disk format, shared by the kernel and mkfs.
 * Little-endian, 512-byte sectors:
 * | superblock | block bitmap | inode table | data |
 *
 * RelativeFS is the only component of this project designed and written
 * entirely by Claude.
 *
 * Relative better than 'Quantic', fs isn't ' OS '
 */
#include <stdint.h>
#define RFS_MAGIC 0x56544C52U /* "RLTV" */
#define RFS_VERSION 1U
#define RFS_BSIZE 512U
#define RFS_ROOT_INO 1U /* inode 0 is never used */
#define RFS_EXTENTS 14
#define RFS_NAME_MAX 60 /* includes the terminating NUL */

typedef struct {
    uint32_t magic, version, features, total;
    uint32_t bitmap_start, bitmap_sectors;
    uint32_t inode_start, inode_sectors;
    uint32_t data_start;
    uint32_t journal_start, journal_sectors; /* 0 = no journal */
    uint32_t checksum;
    uint8_t reserved[RFS_BSIZE - 12 * sizeof(uint32_t)];
} RfsSuper;

typedef struct {
    uint32_t start, count;
} RfsExtent;

typedef struct {
    uint16_t type; /* 0 = free, VFS_FILE or VFS_DIR */
    uint16_t flags;
    uint32_t reserved;
    uint64_t size;
    RfsExtent ext[RFS_EXTENTS];
} RfsInode;

typedef struct {
    uint32_t ino; /* 0 = free entry */
    char name[RFS_NAME_MAX];
} RfsDirent;

struct FilesystemOps;
extern const struct FilesystemOps _relativefs_ops;

_Static_assert(sizeof(RfsSuper) == 512, "superblock size");
_Static_assert(sizeof(RfsInode) == 128, "inode size");
_Static_assert(sizeof(RfsDirent) == 64, "dirent size");

/* FNV-1a over the superblock, treating the checksum field as zero. */
static inline uint32_t _relativefs_checksum(const RfsSuper *sb)
{
    const uint8_t *p = (const uint8_t *)sb;
    uint32_t h = 2166136261U;
    for (uint32_t i = 0; i < sizeof(*sb); i++) {
        uint32_t off = (uint32_t)__builtin_offsetof(RfsSuper, checksum);
        uint8_t b = (i >= off && i < off + 4) ? 0 : p[i];
        h = (h ^ b) * 16777619U;
    }
    return h;
}
#endif


/*
 * mkfs.relativefs <image>: formats an existing image. Destroys its contents.
 *
 * RelativeFS is the only component of this project designed and written
 * entirely by Claude.
 *
 * Relative better than 'Quantic', fs isn't ' OS '
 */
#include <relativefs/relativefs.h>
#include <stdio.h>
#include <string.h>

#define INODE_SECTORS 32U
#define TYPE_DIR 2U /* VFS_DIR */

static int put(FILE *f, uint32_t lba, const void *p)
{
    return fseek(f, (long)lba * RFS_BSIZE, SEEK_SET) || fwrite(p, RFS_BSIZE, 1, f) != 1;
}
int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <image>\n", argv[0]);
        return 1;
    }
    FILE *f = fopen(argv[1], "r+b");
    if (!f || fseek(f, 0, SEEK_END)) {
        perror(argv[1]);
        return 1;
    }
    long bytes = ftell(f);
    RfsSuper sb = {.magic = RFS_MAGIC, .version = RFS_VERSION, .bitmap_start = 1,
                     .inode_sectors = INODE_SECTORS};
    sb.total = (uint32_t)(bytes / RFS_BSIZE);
    sb.bitmap_sectors = (sb.total + 4095) / 4096;
    sb.inode_start = 1 + sb.bitmap_sectors;
    sb.data_start = sb.inode_start + INODE_SECTORS;
    if (bytes < 0 || sb.total < sb.data_start + 8) {
        fprintf(stderr, "image too small\n");
        fclose(f);
        return 1;
    }
    sb.checksum = _relativefs_checksum(&sb);

    int bad = put(f, 0, &sb);
    for (uint32_t s = 0; s < sb.bitmap_sectors; s++) {
        uint8_t map[RFS_BSIZE] = {0};
        for (uint32_t i = 0; i < RFS_BSIZE * 8; i++) {
            if (s * RFS_BSIZE * 8 + i < sb.data_start) {
                map[i / 8] |= (uint8_t)(1U << (i % 8));
            }
        }
        bad |= put(f, 1 + s, map);
    }
    for (uint32_t s = 0; s < INODE_SECTORS; s++) {
        RfsInode table[RFS_BSIZE / sizeof(RfsInode)];
        memset(table, 0, sizeof(table));
        if (s == 0) {
            table[RFS_ROOT_INO].type = TYPE_DIR;
        }
        bad |= put(f, sb.inode_start + s, table);
    }
    bad |= fclose(f) != 0;
    if (bad) {
        fprintf(stderr, "write error\n");
    }
    return bad;
}


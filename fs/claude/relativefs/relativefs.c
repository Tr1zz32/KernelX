/*
 * RelativeFS driver: extent-based files, separate directory entries and a
 * checksummed superblock. No locking or journaling yet.
 *
 * RelativeFS is the only component of this project designed and written
 * entirely by Claude.
 *
 * Relative better than 'Quantic', fs isn't ' OS '
 */
#include <vfs/vfsdef.h>
#include <relativefs/relativefs.h>
#include <kmalloc.h>
#define PER_SECTOR (RFS_BSIZE / sizeof(RfsInode))

/* Per-mount state. There is no locking: callers must serialize access. */
typedef struct {
    blkdev *dev;
    RfsSuper sb;
    uint8_t *bitmap;
    uint8_t *buf; /* one-sector I/O buffer */
    struct VfsNode **nodes; /* node cache, one slot per inode */
    uint32_t ninodes;
} Rfs;

static int rd(Rfs *fs, uint64_t lba, void *p)
{
    return fs->dev->read(fs->dev, lba, p) < 0 ? VFS_IO_ERROR : VFS_OK;
}
static int wr(Rfs *fs, uint64_t lba, const void *p)
{
    return fs->dev->write(fs->dev, lba, p) < 0 ? VFS_IO_ERROR : VFS_OK;
}
static int iload(Rfs *fs, uint32_t ino, RfsInode *in)
{
    if (ino == 0 || ino >= fs->ninodes || rd(fs, fs->sb.inode_start + ino / PER_SECTOR, fs->buf)) {
        return VFS_IO_ERROR;
    }
    memcpy(in, fs->buf + (ino % PER_SECTOR) * sizeof(*in), sizeof(*in));
    return VFS_OK;
}
static int istore(Rfs *fs, uint32_t ino, const RfsInode *in)
{
    uint64_t lba = fs->sb.inode_start + ino / PER_SECTOR;
    if (rd(fs, lba, fs->buf)) {
        return VFS_IO_ERROR;
    }
    memcpy(fs->buf + (ino % PER_SECTOR) * sizeof(*in), in, sizeof(*in));
    return wr(fs, lba, fs->buf);
}
/* Returns the disk sector of file block n, or 0 if it is not mapped. */
static uint32_t bmap(const Rfs *fs, const RfsInode *in, uint64_t n)
{
    for (int i = 0; i < RFS_EXTENTS; i++) {
        if (n < in->ext[i].count) {
            uint64_t lba = in->ext[i].start + n;
            return (lba >= fs->sb.data_start && lba < fs->sb.total) ? (uint32_t)lba : 0;
        }
        n -= in->ext[i].count;
    }
    return 0;
}
static int bit_write(Rfs *fs, uint32_t lba, int used)
{
    uint8_t mask = (uint8_t)(1U << (lba % 8));
    if (used) {
        fs->bitmap[lba / 8] |= mask;
    } else {
        fs->bitmap[lba / 8] &= (uint8_t)~mask;
    }
    uint32_t s = lba / (RFS_BSIZE * 8);
    return wr(fs, fs->sb.bitmap_start + s, fs->bitmap + (size_t)s * RFS_BSIZE);
}
/* Appends a zeroed block, growing the last extent when contiguous. */
static int append_block(Rfs *fs, RfsInode *in)
{
    int used = 0;
    while (used < RFS_EXTENTS && in->ext[used].count) {
        used++;
    }
    uint32_t next = used ? in->ext[used - 1].start + in->ext[used - 1].count : fs->sb.data_start;
    uint32_t span = fs->sb.total - fs->sb.data_start;
    uint32_t base = (next >= fs->sb.data_start && next < fs->sb.total) ? next - fs->sb.data_start : 0;
    for (uint32_t k = 0; k < span; k++) {
        uint32_t lba = fs->sb.data_start + (base + k) % span;
        if (fs->bitmap[lba / 8] & (1U << (lba % 8))) {
            continue;
        }
        int contiguous = used && lba == next;
        if (!contiguous && used == RFS_EXTENTS) {
            return VFS_NOSPC;
        }
        memset(fs->buf, 0, RFS_BSIZE);
        if (bit_write(fs, lba, 1) || wr(fs, lba, fs->buf)) {
            return VFS_IO_ERROR;
        }
        if (contiguous) {
            in->ext[used - 1].count++;
        } else {
            in->ext[used] = (RfsExtent){.start = lba, .count = 1};
        }
        return VFS_OK;
    }
    return VFS_NOSPC;
}
static int data_read(Rfs *fs, const RfsInode *in, void *dst, size_t n, uint64_t off)
{
    uint8_t *out = dst;
    while (n) {
        uint32_t lba = bmap(fs, in, off / RFS_BSIZE);
        size_t skip = off % RFS_BSIZE;
        size_t take = RFS_BSIZE - skip < n ? RFS_BSIZE - skip : n;
        if (!lba || rd(fs, lba, fs->buf)) {
            return VFS_IO_ERROR;
        }
        memcpy(out, fs->buf + skip, take);
        out += take;
        off += take;
        n -= take;
    }
    return VFS_OK;
}
/* Write ordering: bitmap first, then data, then the inode. */
static int data_write(Rfs *fs, uint32_t ino, RfsInode *in, const void *src, size_t n, uint64_t off)
{
    uint64_t max = (uint64_t)fs->sb.total * RFS_BSIZE;
    if (off > max || n > max - off) {
        return VFS_NOSPC;
    }
    uint64_t have = 0;
    for (int i = 0; i < RFS_EXTENTS; i++) {
        have += in->ext[i].count;
    }
    for (; have < (off + n + RFS_BSIZE - 1) / RFS_BSIZE; have++) {
        int err = append_block(fs, in);
        if (err) {
            istore(fs, ino, in); /* keep already allocated blocks owned by the file */
            return err;
        }
    }
    const uint8_t *p = src;
    uint64_t end = off + n;
    while (n) {
        uint32_t lba = bmap(fs, in, off / RFS_BSIZE);
        size_t skip = off % RFS_BSIZE;
        size_t take = RFS_BSIZE - skip < n ? RFS_BSIZE - skip : n;
        if (!lba || rd(fs, lba, fs->buf)) {
            return VFS_IO_ERROR;
        }
        memcpy(fs->buf + skip, p, take);
        if (wr(fs, lba, fs->buf)) {
            return VFS_IO_ERROR;
        }
        p += take;
        off += take;
        n -= take;
    }
    if (end > in->size) {
        in->size = end;
    }
    return istore(fs, ino, in);
}
static int get_node(Rfs *fs, uint32_t ino, struct VfsNode *parent, const char *name,
                    struct VfsNode **out)
{
    if (ino == 0 || ino >= fs->ninodes) {
        return VFS_INVALID;
    }
    if (!fs->nodes[ino]) {
        RfsInode in;
        if (iload(fs, ino, &in)) {
            return VFS_IO_ERROR;
        }
        if (in.type != VFS_FILE && in.type != VFS_DIR) {
            return VFS_INVALID;
        }
        size_t len = 0;
        while (name[len]) {
            len++;
        }
        struct VfsNode *node = kmalloc(sizeof(*node) + len + 1);
        if (!node) {
            return VFS_NO_MEMORY;
        }
        char *copy = (char *)(node + 1);
        memcpy(copy, name, len + 1);
        *node = (struct VfsNode){.name = copy, .type = in.type, .parent = parent, .size = in.size,
                                 .private_data = (void *)(uintptr_t)ino, .ops = &_relativefs_ops};
        fs->nodes[ino] = node;
    }
    *out = fs->nodes[ino];
    return VFS_OK;
}
static int same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}
/* Looks up name in dir. On a miss, *slot is the first free entry offset. */
static int find(Rfs *fs, const RfsInode *dir, const char *name, uint32_t *ino, uint64_t *slot)
{
    uint64_t hole = dir->size;
    for (uint64_t off = 0; off < dir->size; off += sizeof(RfsDirent)) {
        RfsDirent e;
        int err = data_read(fs, dir, &e, sizeof(e), off);
        if (err) {
            return err;
        }
        e.name[RFS_NAME_MAX - 1] = '\0';
        if (!e.ino) {
            hole = hole == dir->size ? off : hole;
        } else if (same(e.name, name)) {
            *ino = e.ino;
            return VFS_OK;
        }
    }
    if (slot) {
        *slot = hole;
    }
    return VFS_NOENT;
}
static int rfs_lookup(void *data, struct VfsNode *dir, const char *name, struct VfsNode **out)
{
    Rfs *fs = data;
    if (!dir) {
        return get_node(fs, RFS_ROOT_INO, NULL, "/", out);
    }
    RfsInode in;
    uint32_t ino;
    if (iload(fs, (uint32_t)(uintptr_t)dir->private_data, &in)) {
        return VFS_IO_ERROR;
    }
    int err = find(fs, &in, name, &ino, NULL);
    return err ? err : get_node(fs, ino, dir, name, out);
}
static int rfs_create(void *data, struct VfsNode *dir, const char *name, uint32_t type,
                        struct VfsNode **out)
{
    Rfs *fs = data;
    size_t len = 0;
    while (name[len] && name[len] != '/') {
        len++;
    }
    if (!len || len >= RFS_NAME_MAX || name[len] || same(name, ".") || same(name, "..") ||
        (type != VFS_FILE && type != VFS_DIR)) {
        return VFS_INVALID;
    }
    uint32_t dino = (uint32_t)(uintptr_t)dir->private_data;
    RfsInode din, in;
    uint32_t ino;
    uint64_t slot;
    if (iload(fs, dino, &din)) {
        return VFS_IO_ERROR;
    }
    int err = find(fs, &din, name, &ino, &slot);
    if (err != VFS_NOENT) {
        return err ? err : VFS_EXIST;
    }
    for (ino = RFS_ROOT_INO + 1; ino < fs->ninodes; ino++) {
        if (iload(fs, ino, &in)) {
            return VFS_IO_ERROR;
        }
        if (!in.type) {
            break;
        }
    }
    if (ino == fs->ninodes) {
        return VFS_NOSPC;
    }
    memset(&in, 0, sizeof(in));
    in.type = (uint16_t)type;
    if (istore(fs, ino, &in)) {
        return VFS_IO_ERROR;
    }
    RfsDirent e = {.ino = ino};
    memcpy(e.name, name, len);
    err = data_write(fs, dino, &din, &e, sizeof(e), slot);
    if (err) {
        in.type = 0;
        istore(fs, ino, &in);
        return err;
    }
    dir->size = din.size;
    return get_node(fs, ino, dir, name, out);
}
static int rfs_read(void *data, struct VfsNode *node, void *buf, size_t size, uint64_t offset)
{
    Rfs *fs = data;
    RfsInode in;
    if (iload(fs, (uint32_t)(uintptr_t)node->private_data, &in)) {
        return VFS_IO_ERROR;
    }
    if (offset >= in.size) {
        return 0;
    }
    if (size > in.size - offset) {
        size = (size_t)(in.size - offset);
    }
    if (size > INT32_MAX) {
        size = INT32_MAX;
    }
    int err = data_read(fs, &in, buf, size, offset);
    return err ? err : (int)size;
}
static int rfs_write(void *data, struct VfsNode *node, const void *buf, size_t size, uint64_t offset)
{
    Rfs *fs = data;
    uint32_t ino = (uint32_t)(uintptr_t)node->private_data;
    RfsInode in;
    if (size > INT32_MAX) {
        return VFS_INVALID;
    }
    if (!size) {
        return 0;
    }
    if (iload(fs, ino, &in)) {
        return VFS_IO_ERROR;
    }
    int err = data_write(fs, ino, &in, buf, size, offset);
    node->size = in.size;
    return err ? err : (int)size;
}
static int rfs_readdir(void *data, struct VfsNode *dir, uint64_t *pos, struct VfsDirent *out)
{
    Rfs *fs = data;
    RfsInode din, in;
    if (iload(fs, (uint32_t)(uintptr_t)dir->private_data, &din)) {
        return VFS_IO_ERROR;
    }
    while (*pos < din.size) {
        RfsDirent e;
        int err = data_read(fs, &din, &e, sizeof(e), *pos);
        if (err) {
            return err;
        }
        *pos += sizeof(e);
        if (!e.ino) {
            continue;
        }
        if (iload(fs, e.ino, &in)) {
            return VFS_IO_ERROR;
        }
        e.name[RFS_NAME_MAX - 1] = '\0';
        memcpy(out->name, e.name, sizeof(e.name));
        out->type = in.type;
        return 1;
    }
    return 0;
}
/* Releases every block past the first keep blocks of the file. */
static int free_tail(Rfs *fs, const RfsInode *old, uint64_t keep)
{
    uint64_t n = 0;
    for (int i = 0; i < RFS_EXTENTS; i++) {
        for (uint32_t j = 0; j < old->ext[i].count; j++, n++) {
            uint64_t lba = (uint64_t)old->ext[i].start + j;
            if (n >= keep && lba >= fs->sb.data_start && lba < fs->sb.total &&
                bit_write(fs, (uint32_t)lba, 0)) {
                return VFS_IO_ERROR;
            }
        }
    }
    return VFS_OK;
}
static int rfs_truncate(void *data, struct VfsNode *node, uint64_t size)
{
    Rfs *fs = data;
    uint32_t ino = (uint32_t)(uintptr_t)node->private_data;
    RfsInode in;
    if (iload(fs, ino, &in)) {
        return VFS_IO_ERROR;
    }
    if (size >= in.size) {
        int err = data_write(fs, ino, &in, NULL, 0, size);
        node->size = in.size;
        return err;
    }
    /* Bytes past the end of file must stay zero. */
    if (size % RFS_BSIZE) {
        uint32_t lba = bmap(fs, &in, size / RFS_BSIZE);
        if (!lba || rd(fs, lba, fs->buf)) {
            return VFS_IO_ERROR;
        }
        memset(fs->buf + size % RFS_BSIZE, 0, RFS_BSIZE - size % RFS_BSIZE);
        if (wr(fs, lba, fs->buf)) {
            return VFS_IO_ERROR;
        }
    }
    RfsInode old = in;
    uint64_t keep = (size + RFS_BSIZE - 1) / RFS_BSIZE;
    uint64_t left = keep;
    for (int i = 0; i < RFS_EXTENTS; i++) {
        if (in.ext[i].count > left) {
            in.ext[i].count = (uint32_t)left;
        }
        left -= in.ext[i].count;
        if (!in.ext[i].count) {
            in.ext[i].start = 0;
        }
    }
    in.size = size;
    if (istore(fs, ino, &in)) {
        return VFS_IO_ERROR;
    }
    node->size = size;
    return free_tail(fs, &old, keep);
}
/* Write order: directory entry, then inode, then bitmap. */
static int rfs_remove(void *data, struct VfsNode *node)
{
    Rfs *fs = data;
    if (!node->parent) {
        return VFS_INVALID;
    }
    uint32_t ino = (uint32_t)(uintptr_t)node->private_data;
    uint32_t dino = (uint32_t)(uintptr_t)node->parent->private_data;
    RfsInode in, din;
    if (iload(fs, ino, &in) || iload(fs, dino, &din)) {
        return VFS_IO_ERROR;
    }
    RfsDirent e;
    if (in.type == VFS_DIR) {
        for (uint64_t off = 0; off < in.size; off += sizeof(e)) {
            if (data_read(fs, &in, &e, sizeof(e), off)) {
                return VFS_IO_ERROR;
            }
            if (e.ino) {
                return VFS_NOTEMPTY;
            }
        }
    }
    uint64_t off = 0;
    for (; off < din.size; off += sizeof(e)) {
        if (data_read(fs, &din, &e, sizeof(e), off)) {
            return VFS_IO_ERROR;
        }
        if (e.ino == ino) {
            break;
        }
    }
    if (off >= din.size) {
        return VFS_NOENT;
    }
    memset(&e, 0, sizeof(e));
    int err = data_write(fs, dino, &din, &e, sizeof(e), off);
    if (err) {
        return err;
    }
    RfsInode empty;
    memset(&empty, 0, sizeof(empty));
    if (istore(fs, ino, &empty)) {
        return VFS_IO_ERROR;
    }
    fs->nodes[ino] = NULL;
    kfree(node);
    return free_tail(fs, &in, 0);
}
static int rfs_unmount(void *data)
{
    Rfs *fs = data;
    if (fs->nodes) {
        for (uint32_t i = 0; i < fs->ninodes; i++) {
            kfree(fs->nodes[i]);
        }
    }
    kfree(fs->nodes);
    kfree(fs->bitmap);
    kfree(fs->buf);
    kfree(fs);
    return VFS_OK;
}
static int rfs_mount(struct BlockDev *dev, void **data)
{
    if (!dev || !data || !dev->read || !dev->write || dev->sector_size != RFS_BSIZE) {
        return VFS_INVALID;
    }
    Rfs *fs = kmalloc(sizeof(*fs));
    if (!fs) {
        return VFS_NO_MEMORY;
    }
    memset(fs, 0, sizeof(*fs));
    fs->dev = dev;
    fs->buf = kmalloc(RFS_BSIZE);
    int err = fs->buf ? rd(fs, 0, fs->buf) : VFS_NO_MEMORY;
    if (err) {
        goto fail;
    }
    memcpy(&fs->sb, fs->buf, sizeof(fs->sb));
    const RfsSuper *sb = &fs->sb;
    err = VFS_NOTFS;
    if (sb->magic != RFS_MAGIC) {
        goto fail;
    }
    err = VFS_INVALID;
    if (sb->version != RFS_VERSION || sb->features || sb->checksum != _relativefs_checksum(sb) ||
        sb->total > dev->sectors || sb->bitmap_start != 1 ||
        sb->bitmap_sectors != ((uint64_t)sb->total + 4095) / 4096 ||
        sb->inode_start != (uint64_t)sb->bitmap_start + sb->bitmap_sectors ||
        !sb->inode_sectors || sb->inode_sectors > 4096 ||
        sb->data_start != (uint64_t)sb->inode_start + sb->inode_sectors || sb->data_start >= sb->total) {
        goto fail;
    }
    fs->ninodes = sb->inode_sectors * (uint32_t)PER_SECTOR;
    fs->bitmap = kmalloc((size_t)sb->bitmap_sectors * RFS_BSIZE);
    fs->nodes = kmalloc(fs->ninodes * sizeof(*fs->nodes));
    err = VFS_NO_MEMORY;
    if (!fs->bitmap || !fs->nodes) {
        kfree(fs->nodes);
        fs->nodes = NULL;
        goto fail;
    }
    memset(fs->nodes, 0, fs->ninodes * sizeof(*fs->nodes));
    for (uint32_t i = 0; i < sb->bitmap_sectors; i++) {
        err = rd(fs, sb->bitmap_start + i, fs->bitmap + (size_t)i * RFS_BSIZE);
        if (err) {
            goto fail;
        }
    }
    *data = fs;
    return VFS_OK;
fail:
    rfs_unmount(fs);
    return err;
}
const struct FilesystemOps _relativefs_ops = {
    .name = "relativefs",
    .mount = rfs_mount,
    .unmount = rfs_unmount,
    .lookup = rfs_lookup,
    .create = rfs_create,
    .read = rfs_read,
    .write = rfs_write,
    .remove = rfs_remove,
    .readdir = rfs_readdir,
    .truncate = rfs_truncate,
};


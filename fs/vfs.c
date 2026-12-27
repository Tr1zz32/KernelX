#include <vfs/vfsdef.h>
#include <kmalloc.h>
#include <stddef.h>
#include <virtio_blk.h>
#include <stdint.h>
char *name_processor(uint32_t device_id)
{
    uint32_t n = device_id;
    uint32_t digits = 1;
    while (n >= 26) {
        n = (n / 26) - 1;
        digits++;
    }
    char *name = kmalloc(5 + digits + 1);
    if (!name) {
        return NULL;
    }
    name[0] = 'd';
    name[1] = 'i';
    name[2] = 's';
    name[3] = 'k';
    name[4] = '_';
    name[5 + digits] = '\0';
    n = device_id;
    for (uint32_t i = digits; i > 0; i--) {
        name[5 + i - 1] = 'a' + (n % 26);
        if (n < 26) {
            break;
        }
        n = (n / 26) - 1;
    }
    return name;
}
blkdev VFS_DEVICES[MAX_VFS_DEVICES];
static blkdev *root_dev;
static uint32_t open_files;
struct VfsNode Root = {.name = "/", .type = VFS_DIR};

int vfs_main(void)
{
    for (size_t i = 0; i < MAX_VFS_DEVICES; i++) {
        VFS_DEVICES[i] = (blkdev){.in_use = 0};
    }
    return 0;
}
int adddev(uint64_t sectors, uint32_t sector_size, int (*read)(struct BlockDev *, uint64_t, void *),
           int (*write)(struct BlockDev *, uint64_t, const void *))
{
    if (!read || !write || !sector_size || !sectors) {
        return -1;
    }
    size_t id;
    for (id = 0; id < MAX_VFS_DEVICES; id++) {
        if (!VFS_DEVICES[id].in_use) {
            break;
        }
    }
    if (id == MAX_VFS_DEVICES) {
        return -1;
    }
    char *nam = name_processor((uint32_t)id);
    if (!nam) {
        return -1;
    }
    VFS_DEVICES[id] = (blkdev){.name = nam,
                               .sectors = sectors,
                               .sector_size = sector_size,
                               .read = read,
                               .write = write,
                               .in_use = 1};
    return 0;
}
int remdev(size_t id)
{
    if (id >= MAX_VFS_DEVICES) {
        return -1;
    }
    blkdev *dev = &VFS_DEVICES[id];
    if (!dev->in_use || dev == root_dev) {
        return -1;
    }
    kfree(dev->name);
    *dev = (blkdev){.in_use = 0};
    return 0;
}

static const struct FilesystemOps *root_ops;
static void *root_data;
static struct VfsNode *root_node;

int vfs_mount_root(blkdev *dev, const struct FilesystemOps *ops)
{
    if (!dev || !dev->in_use || !ops || root_ops) {
        return VFS_INVALID;
    }
    void *data = NULL;
    int err = ops->mount(dev, &data);
    if (err != VFS_OK) {
        return err;
    }
    err = ops->lookup(data, NULL, "/", &root_node);
    if (err != VFS_OK) {
        ops->unmount(data);
        return err;
    }
    root_ops = ops;
    root_data = data;
    root_dev = dev;
    return VFS_OK;
}
int vfs_unmount_root(void)
{
    if (!root_ops) {
        return VFS_INVALID;
    }
    if (open_files) {
        return VFS_BUSY;
    }
    int err = root_ops->unmount(root_data);
    if (err == VFS_OK) {
        root_ops = NULL;
        root_data = NULL;
        root_node = NULL;
        root_dev = NULL;
    }
    return err;
}
static int walk(const char *path, size_t len, struct VfsNode **out)
{
    struct VfsNode *node = root_node;
    size_t i = 0;
    while (i < len) {
        char name[VFS_PATH_NAME];
        size_t n = 0;
        while (i < len && path[i] == '/') {
            i++;
        }
        while (i < len && path[i] != '/') {
            if (n >= sizeof(name) - 1) {
                return VFS_INVALID;
            }
            name[n++] = path[i++];
        }
        name[n] = '\0';
        if (n == 0) {
            break;
        }
        if (node->type != VFS_DIR) {
            return VFS_NOENT;
        }
        if (n == 1 && name[0] == '.') {
            continue;
        }
        if (n == 2 && name[0] == '.' && name[1] == '.') {
            node = node->parent ? node->parent : node;
            continue;
        }
        int err = root_ops->lookup(root_data, node, name, &node);
        if (err != VFS_OK) {
            return err;
        }
    }
    *out = node;
    return VFS_OK;
}
static size_t length(const char *s)
{
    size_t n = 0;
    while (s[n]) {
        n++;
    }
    return n;
}
int vfs_resolve(const char *path, struct VfsNode **out)
{
    if (!root_ops || !path || path[0] != '/' || !out) {
        return VFS_INVALID;
    }
    return walk(path, length(path), out);
}
int vfs_create(const char *path, uint32_t type, struct VfsNode **out)
{
    if (!root_ops || !path || path[0] != '/' || !out) {
        return VFS_INVALID;
    }
    size_t cut = length(path);
    while (path[cut - 1] != '/') {
        cut--;
    }
    struct VfsNode *dir;
    int err = walk(path, cut, &dir);
    if (err != VFS_OK) {
        return err;
    }
    if (dir->type != VFS_DIR) {
        return VFS_NOENT;
    }
    return root_ops->create(root_data, dir, path + cut, type, out);
}
int vfs_read(struct VfsNode *node, void *buf, size_t size, uint64_t offset)
{
    if (!root_ops || !node || !buf || node->type != VFS_FILE) {
        return VFS_INVALID;
    }
    return root_ops->read(root_data, node, buf, size, offset);
}
int vfs_write(struct VfsNode *node, const void *buf, size_t size, uint64_t offset)
{
    if (!root_ops || !node || !buf || node->type != VFS_FILE) {
        return VFS_INVALID;
    }
    return root_ops->write(root_data, node, buf, size, offset);
}
int vfs_mkdir(const char *path)
{
    struct VfsNode *node;
    return vfs_create(path, VFS_DIR, &node);
}
int vfs_unlink(const char *path)
{
    struct VfsNode *node;
    int err = vfs_resolve(path, &node);
    if (err != VFS_OK) {
        return err;
    }
    if (node == root_node || !root_ops->remove) {
        return VFS_INVALID;
    }
    if (node->refs) {
        return VFS_BUSY;
    }
    return root_ops->remove(root_data, node);
}
int vfs_truncate(struct VfsNode *node, uint64_t size)
{
    if (!root_ops || !root_ops->truncate || !node || node->type != VFS_FILE) {
        return VFS_INVALID;
    }
    return root_ops->truncate(root_data, node, size);
}
int vfs_open(const char *path, uint32_t flags, struct file **out)
{
    uint32_t mode = flags & VFS_O_ACCMODE;
    if (!out || mode == VFS_O_ACCMODE) {
        return VFS_INVALID;
    }
    struct file *f = kmalloc(sizeof(*f));
    if (!f) {
        return VFS_NO_MEMORY;
    }
    struct VfsNode *node;
    int err = vfs_resolve(path, &node);
    if (err == VFS_NOENT && (flags & VFS_O_CREAT)) {
        err = vfs_create(path, VFS_FILE, &node);
    }
    if (err == VFS_OK && node->type == VFS_DIR && (mode != VFS_O_RDONLY || (flags & VFS_O_TRUNC))) {
        err = VFS_INVALID;
    }
    if (err == VFS_OK && (flags & VFS_O_TRUNC) && mode != VFS_O_RDONLY) {
        err = vfs_truncate(node, 0);
    }
    if (err != VFS_OK) {
        kfree(f);
        return err;
    }
    *f = (struct file){.node = node, .flags = flags, .refs = 1};
    node->refs++;
    open_files++;
    *out = f;
    return VFS_OK;
}
int vfs_close(struct file *f)
{
    if (!f || !f->refs) {
        return VFS_INVALID;
    }
    if (--f->refs == 0) {
        f->node->refs--;
        open_files--;
        kfree(f);
    }
    return VFS_OK;
}
int vfs_fread(struct file *f, void *buf, size_t size)
{
    if (!f || (f->flags & VFS_O_ACCMODE) == VFS_O_WRONLY) {
        return VFS_INVALID;
    }
    int n = vfs_read(f->node, buf, size, f->offset);
    if (n > 0) {
        f->offset += (uint64_t)n;
    }
    return n;
}
int vfs_fwrite(struct file *f, const void *buf, size_t size)
{
    if (!f || (f->flags & VFS_O_ACCMODE) == VFS_O_RDONLY) {
        return VFS_INVALID;
    }
    if (f->flags & VFS_O_APPEND) {
        f->offset = f->node->size;
    }
    int n = vfs_write(f->node, buf, size, f->offset);
    if (n > 0) {
        f->offset += (uint64_t)n;
    }
    return n;
}
int64_t vfs_lseek(struct file *f, int64_t offset, int whence)
{
    if (!f || whence < VFS_SEEK_SET || whence > VFS_SEEK_END) {
        return VFS_INVALID;
    }
    int64_t base = 0;
    if (whence == VFS_SEEK_CUR) {
        base = (int64_t)f->offset;
    } else if (whence == VFS_SEEK_END) {
        base = (int64_t)f->node->size;
    }
    if (offset > INT64_MAX - base || (offset < 0 && offset < -base)) {
        return VFS_INVALID;
    }
    f->offset = (uint64_t)(base + offset);
    return (int64_t)f->offset;
}
int vfs_readdir(struct file *f, struct VfsDirent *out)
{
    if (!f || !out || f->node->type != VFS_DIR || !root_ops->readdir) {
        return VFS_INVALID;
    }
    return root_ops->readdir(root_data, f->node, &f->offset, out);
}


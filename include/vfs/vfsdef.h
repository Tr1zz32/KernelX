#ifndef VFSDEF_H
#define VFSDEF_H
#include <stddef.h>
#include <stdint.h>
#include <kmalloc.h>
#define VFS_OK 0
#define VFS_NOTFS (-1)
#define VFS_NO_MEMORY (-2)
#define VFS_IO_ERROR (-3)
#define VFS_INVALID (-4)
#define VFS_NOENT (-5)
#define VFS_EXIST (-6)
#define VFS_NOSPC (-7)
#define VFS_NOTEMPTY (-8)
#define VFS_BUSY (-9)
#define VFS_PATH_NAME 60
#define VFS_O_RDONLY 0x0u
#define VFS_O_WRONLY 0x1u
#define VFS_O_RDWR 0x2u
#define VFS_O_ACCMODE 0x3u
#define VFS_O_CREAT 0x40u
#define VFS_O_TRUNC 0x200u
#define VFS_O_APPEND 0x400u
#define VFS_SEEK_SET 0
#define VFS_SEEK_CUR 1
#define VFS_SEEK_END 2
#define VFS_FILE 0x00000001u
#define VFS_DIR 0x00000002u
#define MAX_VFS_DEVICES 128
struct VfsNode;
struct BlockDev;
struct VfsDirent {
    uint32_t type;
    char name[VFS_PATH_NAME];
};
struct file {
    struct VfsNode *node;
    uint64_t offset;
    uint32_t flags;
    uint32_t refs;
};
struct FilesystemOps {
    const char *name;
    int (*mount)(struct BlockDev *dev, void **fs_data);
    int (*unmount)(void *fs_data);
    int (*lookup)(void *fs_data, struct VfsNode *dir, const char *name, struct VfsNode **node);
    int (*create)(void *fs_data, struct VfsNode *dir, const char *name, uint32_t type, struct VfsNode **node);
    int (*remove)(void *fs_data, struct VfsNode *node);
    int (*read)(void *fs_data, struct VfsNode *node, void *buf, size_t size, uint64_t offset);
    int (*write)(void *fs_data, struct VfsNode *node, const void *buf, size_t size, uint64_t offset);
    int (*readdir)(void *fs_data, struct VfsNode *dir, uint64_t *pos, struct VfsDirent *out);
    int (*truncate)(void *fs_data, struct VfsNode *node, uint64_t size);
};
struct BlockDev {
    char *name;
    uint64_t sectors;
    uint32_t sector_size;
    int (*read)(struct BlockDev *dev, uint64_t lba, void *buf);
    int (*write)(struct BlockDev *dev, uint64_t lba, const void *buf);
    void *priv;
    int in_use;
};
typedef struct BlockDev blkdev;
struct VfsNode {
    char *name;
    uint32_t type;
    struct VfsNode *parent;
    struct VfsNode **children;
    size_t child_count;
    uint64_t size;
    void *private_data;
    const struct FilesystemOps *ops;
    uint32_t refs;
};
extern blkdev VFS_DEVICES[MAX_VFS_DEVICES];
extern struct VfsNode Root;
int vfs_main(void);
char *name_processor(uint32_t device_id);
int adddev(uint64_t sectors, uint32_t sector_size, int (*read)(struct BlockDev *, uint64_t, void *),
           int (*write)(struct BlockDev *, uint64_t, const void *));
int remdev(size_t id);
int vfs_mount_root(blkdev *dev, const struct FilesystemOps *ops);
int vfs_unmount_root(void);
int vfs_resolve(const char *path, struct VfsNode **out);
int vfs_create(const char *path, uint32_t type, struct VfsNode **out);
int vfs_read(struct VfsNode *node, void *buf, size_t size, uint64_t offset);
int vfs_write(struct VfsNode *node, const void *buf, size_t size, uint64_t offset);
int vfs_mkdir(const char *path);
int vfs_unlink(const char *path);
int vfs_truncate(struct VfsNode *node, uint64_t size);
int vfs_open(const char *path, uint32_t flags, struct file **out);
int vfs_close(struct file *f);
int vfs_fread(struct file *f, void *buf, size_t size);
int vfs_fwrite(struct file *f, const void *buf, size_t size);
int64_t vfs_lseek(struct file *f, int64_t offset, int whence);
int vfs_readdir(struct file *f, struct VfsDirent *out);
#endif


#include <fdt.h>
#include <console.h>
#include <stdint.h>
#include <virtio_blk.h>
#include <printk.h>
#include <kmalloc.h>
#include <vfs/vfsdef.h>
#include <relativefs/relativefs.h>

extern uint64_t boot_dtb_ptr;
#ifdef CONFIG_TESTS
int test_virtio_blk(void);
#endif

void print_u64(uint64_t v)
{
    char buf[21];
    int i = 0;
    if (v == 0) {
        con_putc('0');
        return;
    }
    while (v > 0) {
        buf[i++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    while (i > 0) {
        con_putc(buf[--i]);
    }
}
static void print_hex64(uint64_t v)
{
    static const char hex[] = "0123456789abcdef";
    int shift;
    con_putc('0');
    con_putc('x');
    for (shift = 60; shift >= 0; shift -= 4) {
        con_putc(hex[(v >> (unsigned)shift) & 0xfU]);
    }
}
static _Noreturn void halt(void)
{
    for (;;) {
        __asm__ volatile("wfe");
    }
}
/* QEMU virt expone varios virtio-mmio; probar cada uno hasta hallar blk. */
static uint64_t find_blk(void)
{
    for (unsigned idx = 0; idx < 32; idx++) {
        uint64_t a = 0, z = 0;
        if (fdt_find_virtio_mmio_n(&a, &z, idx) != 0) {
            break;
        }
        if (virtio_blk_probe(a) == 0) {
            return a;
        }
    }
    return 0;
}
static void fs_start(void)
{
    struct VfsNode *f;
    char buf[32];

    vfs_main();
    if (adddev(virtio_blk_capacity_sectors(), 512, virtio_blk_read, virtio_blk_write) != 0) {
        printk("vfs: adddev failed\n");
        return;
    }
    int err = vfs_mount_root(&VFS_DEVICES[0], &_relativefs_ops);
    if (err != VFS_OK) {
        printk("vfs: mount failed (%d)\n", err);
        return;
    }
    if (vfs_create("/hola", VFS_FILE, &f) == VFS_OK) {
        printk("fs: creating /hola\n");
        if (vfs_write(f, "relative\n", 9, 0) != 9) {
            printk("fs: write failed\n");
            return;
        }
    } else if (vfs_resolve("/hola", &f) != VFS_OK) {
        printk("fs: cannot open /hola\n");
        return;
    }
    int n = vfs_read(f, buf, sizeof(buf) - 1, 0);
    if (n < 0) {
        printk("fs: read failed (%d)\n", n);
        return;
    }
    buf[n] = '\0';
    printk("fs: /hola = %s", buf);
}
void kernel_main(const void *dtb_arg)
{
    const void *dtb = dtb_arg ? dtb_arg : (const void *)(uintptr_t)boot_dtb_ptr;

    console_init();
    con_puts("KernelX booting...\n");
#ifdef KERNEL_DEBUG
    con_puts("DTB=");
    print_hex64((uint64_t)(uintptr_t)dtb);
    con_putc('\n');
#endif
    kheap_init();
    fdt_init(dtb);

    uint64_t mmio = find_blk();
    if (mmio == 0) {
        con_puts("virtio-mmio: no encontrado en DTB\n");
        fdt_debug_dump();
        halt();
    }
    int rc = virtio_blk_init(mmio);
    if (rc != 0) {
        printk("virtio-blk: init failed (%d)\n", rc);
        halt();
    }
#ifdef CONFIG_TESTS
    test_virtio_blk();
#endif
    fs_start();
    printk("End\n");
    halt();
}


#include <fdt.h>
#include <pl011.h>
#include <stdint.h>
#include <virtio_blk.h>

extern uint64_t boot_dtb_ptr;

static void print_u64(uint64_t v)
{
    char buf[21];
    int i = 0;
    if (v == 0) {
        uart_putc('0');
        return;
    }
    while (v > 0) {
        buf[i++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    while (i > 0) {
        uart_putc(buf[--i]);
    }
}

static void print_hex64(uint64_t v)
{
    static const char hex[] = "0123456789abcdef";
    int shift;
    uart_putc('0');
    uart_putc('x');
    for (shift = 60; shift >= 0; shift -= 4) {
        uart_putc(hex[(v >> (unsigned)shift) & 0xfU]);
    }
}

void kernel_main(const void *dtb_arg)
{
    const void *dtb = dtb_arg ? dtb_arg : (const void *)(uintptr_t)boot_dtb_ptr;
    uint64_t mmio_addr = 0;
    uint64_t mmio_size = 0;
    static uint8_t sector_buf[512];

    uart_init();
    uart_puts("Welcome to microkernel!\n");
    uart_puts("KernelX boot, DTB=");
    print_hex64((uint64_t)(uintptr_t)dtb);
    uart_putc('\n');

    fdt_init(dtb);
    // QEMU virt expone varios virtio-mmio; probar cada uno hasta hallar blk (devid=2).
    for (unsigned idx = 0; idx < 32; idx++) {
        uint64_t a = 0, z = 0;
        if (fdt_find_virtio_mmio_n(&a, &z, idx) != 0) break;
        if (virtio_blk_probe(a) == 0) { mmio_addr = a; mmio_size = z; break; }
    }
    if (mmio_addr == 0) {
        uart_puts("virtio-mmio: no encontrado en DTB\n");
        fdt_debug_dump();
        for (;;) {
            __asm__ volatile("wfe");
        }
    }
    uart_puts("virtio-mmio reg=");
    print_hex64(mmio_addr);
    uart_puts(" size=");
    print_hex64(mmio_size);
    uart_putc('\n');

    {
        int rc = virtio_blk_init(mmio_addr);
        if (rc != 0) {
            uart_puts("virtio-blk: init fallo rc=");
            print_u64((uint64_t)(-(int64_t)rc));
            uart_putc('\n');
            for (;;) {
                __asm__ volatile("wfe");
            }
        }
    }
    uart_puts("virtio-blk: capacidad sectores=");
    print_u64(virtio_blk_capacity_sectors());
    uart_putc('\n');

    if (virtio_blk_read(0, sector_buf) == 0) {
        uart_puts("virtio-blk: sector 0 leido, primeros bytes=");
        for (int i = 0; i < 16; i++) {
            static const char hex[] = "0123456789abcdef";
            uart_putc(hex[(sector_buf[i] >> 4) & 0xfU]);
            uart_putc(hex[sector_buf[i] & 0xfU]);
            uart_putc(' ');
        }
        uart_putc('\n');
    } else {
        uart_puts("virtio-blk: lectura fallo ver=");
        print_u64(virtio_blk_dbg_version());
        uart_puts(" st=");
        print_u64(virtio_blk_dbg_status());
        uart_puts(" qmax=");
        print_u64(virtio_blk_dbg_queue_max());
        uart_puts(" usedidx=");
        print_u64(virtio_blk_dbg_used_idx());
        uart_puts(" usedlen=");
        print_u64(virtio_blk_dbg_used_len());
        uart_puts(" magic=");
        print_hex64(virtio_blk_dbg_magic());
        uart_puts(" devid=");
        print_u64(virtio_blk_dbg_devid());
        uart_puts(" devfeat=");
        print_hex64(virtio_blk_dbg_devfeat());
        uart_puts(" pfn=");
        print_hex64(virtio_blk_dbg_queue_pfn());
        uart_puts(" qnum=");
        print_u64(virtio_blk_dbg_queue_num());
        uart_puts(" vq=");
        print_hex64(virtio_blk_dbg_vq_addr());
        uart_puts(" avidx=");
        print_u64(virtio_blk_dbg_avail_idx());
        uart_puts(" status=");
        print_u64(virtio_blk_last_status());
        uart_putc('\n');
    }

    for (;;) {
        __asm__ volatile("wfe");
    }
}

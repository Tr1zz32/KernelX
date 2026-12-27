#ifdef CONFIG_TESTS
#include <stdint.h>
#include <stddef.h>
#include <console.h>
#include <virtio_blk.h>
#define TEST_SECTOR 16
#define SECTOR_SIZE 512

static uint8_t write_buf[SECTOR_SIZE];
static uint8_t read_buf[SECTOR_SIZE];

int test_virtio_blk(void)
{
    con_puts("[TEST] virtio-blk write/read\n");

    /* Generate test pattern */
    for (size_t i = 0; i < SECTOR_SIZE; i++)
        write_buf[i] = (uint8_t)((i * 37U + 13U) & 0xffU);

    /* Write */
    if (virtio_blk_write(NULL,TEST_SECTOR, write_buf) != 0) {
        con_puts("[FAIL] write failed\n");
        return -1;
    }

    con_puts("[OK] write completed\n");

    /* Read */
    if (virtio_blk_read(NULL,TEST_SECTOR, read_buf) != 0) {
        con_puts("[FAIL] read failed\n");
        return -1;
    }

    con_puts("[OK] read completed\n");

    /* Verify */
    for (size_t i = 0; i < SECTOR_SIZE; i++) {
        if (write_buf[i] != read_buf[i]) {
            con_puts("[FAIL] data mismatch at offset ");
            print_u64(i);
            con_putc('\n');
            return -1;
        }
    }

    con_puts("[PASS] virtio-blk round-trip\n");
    return 0;
}
#endif

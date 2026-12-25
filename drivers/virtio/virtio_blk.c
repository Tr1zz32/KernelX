#include <stddef.h>
#include <stdint.h>
#include <virtio_blk.h>

#define VIRTIO_MMIO_MAGIC 0x000U
#define VIRTIO_MMIO_VERSION 0x004U
#define VIRTIO_MMIO_DEVICE_ID 0x008U
#define VIRTIO_MMIO_DEVICE_FEATURES 0x010U
#define VIRTIO_MMIO_DEVICE_FEATURES_SEL 0x014U
#define VIRTIO_MMIO_DRIVER_FEATURES 0x020U
#define VIRTIO_MMIO_DRIVER_FEATURES_SEL 0x024U
#define VIRTIO_MMIO_QUEUE_SEL 0x030U
#define VIRTIO_MMIO_QUEUE_NUM_MAX 0x034U
#define VIRTIO_MMIO_QUEUE_NUM 0x038U
#define VIRTIO_MMIO_QUEUE_PFN 0x040U
#define VIRTIO_MMIO_QUEUE_READY 0x044U
#define VIRTIO_MMIO_QUEUE_NOTIFY 0x050U
#define VIRTIO_MMIO_STATUS 0x070U
#define VIRTIO_MMIO_QUEUE_DESC_LOW 0x080U
#define VIRTIO_MMIO_QUEUE_DESC_HIGH 0x084U
#define VIRTIO_MMIO_QUEUE_AVAIL_LOW 0x090U
#define VIRTIO_MMIO_QUEUE_AVAIL_HIGH 0x094U
#define VIRTIO_MMIO_QUEUE_USED_LOW 0x0A0U
#define VIRTIO_MMIO_QUEUE_USED_HIGH 0x0A4U
#define VIRTIO_MMIO_CONFIG 0x100U

#define VIRTIO_MAGIC_VALUE 0x74726976U
#define VIRTIO_DEVICE_BLK 2U
#define VIRTIO_STATUS_ACKNOWLEDGE 1U
#define VIRTIO_STATUS_DRIVER 2U
#define VIRTIO_STATUS_DRIVER_OK 4U
#define VIRTIO_STATUS_FEATURES_OK 8U
#define VIRTIO_STATUS_FAILED 128U
#define VIRTQ_DESC_F_NEXT 1U
#define VIRTQ_DESC_F_WRITE 2U
#define VIRTIO_BLK_T_IN 0U
#define VIRTIO_BLK_T_OUT 1U
#define VIRTIO_BLK_S_OK 0U
#define BLK_SECTOR_SIZE 512U
#define QUEUE_SIZE 16U

struct virtq_desc {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
};

struct virtq_avail {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[QUEUE_SIZE];
    uint16_t used_event; // v2 only; legacy device ignores trailing field
};

struct virtq_used_elem {
    uint32_t id;
    uint32_t len;
};

struct virtq_used {
    uint16_t flags;
    uint16_t idx;
    struct virtq_used_elem ring[QUEUE_SIZE];
    uint16_t avail_event; // v2 only
};

struct virtio_blk_hdr {
    uint32_t type;
    uint32_t reserved;
    uint64_t sector;
    uint8_t status;
};

static volatile uint8_t *g_base;
static uint64_t g_capacity_sectors;
static uint32_t g_version;
// Legacy (v1) expects ONE contiguous vring behind QueuePFN:
// desc table, then avail ring, then used ring. Modern (v2) takes the
// three addresses separately, so the same contiguous block works for both.
struct virtq {
    struct virtq_desc desc[QUEUE_SIZE];
    struct virtq_avail avail;
    struct virtq_used used;
};
__attribute__((aligned(4096))) static struct virtq g_vq;
#define g_desc (g_vq.desc)
#define g_avail (g_vq.avail)
#define g_used (g_vq.used)
static struct virtio_blk_hdr g_hdr;
static uint8_t g_status_byte;
static uint16_t g_last_used_idx;
static uint16_t g_next_avail_idx;

static uint32_t rd32(uint32_t off)
{
    return *(volatile uint32_t *)(g_base + off);
}

static void wr32(uint32_t off, uint32_t v)
{
    *(volatile uint32_t *)(g_base + off) = v;
}

static uint64_t rd64_config(uint32_t off)
{
    uint32_t lo = rd32(VIRTIO_MMIO_CONFIG + off);
    uint32_t hi = rd32(VIRTIO_MMIO_CONFIG + off + 4U);
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

static void mmio_barrier(void)
{
    __asm__ volatile("dsb sy" ::: "memory");
}

static int wait_used(uint16_t expect_idx)
{
    uint64_t spins = 0;
    while (g_used.idx != expect_idx) {
        __asm__ volatile("wfe");
        if (++spins > 10000000ULL) {
            return -1;
        }
    }
    return 0;
}

int virtio_blk_probe(uint64_t mmio_base)
{
    volatile uint32_t *magic = (volatile uint32_t *)(uintptr_t)(mmio_base + VIRTIO_MMIO_MAGIC);
    volatile uint32_t *devid = (volatile uint32_t *)(uintptr_t)(mmio_base + VIRTIO_MMIO_DEVICE_ID);
    if (*magic != VIRTIO_MAGIC_VALUE) return -1;
    if (*devid != VIRTIO_DEVICE_BLK) return -2;
    return 0;
}

int virtio_blk_init(uint64_t mmio_base)
{
    g_base = (volatile uint8_t *)(uintptr_t)mmio_base;
    g_capacity_sectors = 0;
    g_last_used_idx = 0;
    g_next_avail_idx = 0;
    g_version = rd32(VIRTIO_MMIO_VERSION);
    if (rd32(VIRTIO_MMIO_MAGIC) != VIRTIO_MAGIC_VALUE) {
        return -1;
    }
    if (rd32(VIRTIO_MMIO_DEVICE_ID) != VIRTIO_DEVICE_BLK) {
        return -2;
    }
    wr32(VIRTIO_MMIO_STATUS, 0);
    wr32(VIRTIO_MMIO_STATUS, VIRTIO_STATUS_ACKNOWLEDGE);
    wr32(VIRTIO_MMIO_STATUS, VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER);
    if (g_version == 2) {
        wr32(VIRTIO_MMIO_DEVICE_FEATURES_SEL, 0);
        (void)rd32(VIRTIO_MMIO_DEVICE_FEATURES);
        wr32(VIRTIO_MMIO_DEVICE_FEATURES_SEL, 1);
        (void)rd32(VIRTIO_MMIO_DEVICE_FEATURES);
        wr32(VIRTIO_MMIO_DRIVER_FEATURES_SEL, 0);
        wr32(VIRTIO_MMIO_DRIVER_FEATURES, 0);
        wr32(VIRTIO_MMIO_DRIVER_FEATURES_SEL, 1);
        wr32(VIRTIO_MMIO_DRIVER_FEATURES, 0);
        wr32(VIRTIO_MMIO_STATUS,
             VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK);
        if (!(rd32(VIRTIO_MMIO_STATUS) & VIRTIO_STATUS_FEATURES_OK)) {
            wr32(VIRTIO_MMIO_STATUS, VIRTIO_STATUS_FAILED);
            return -3;
        }
    } else if (g_version == 1) {
        // Legacy v1: no hay *_SEL registers; features directas en 0x010/0x020.
        // No aceptamos ninguna feature (blk no requiere ninguna obligatoria).
        wr32(VIRTIO_MMIO_DRIVER_FEATURES, 0);
    } else {
        return -3;
    }
    wr32(VIRTIO_MMIO_QUEUE_SEL, 0);
    if (rd32(VIRTIO_MMIO_QUEUE_NUM_MAX) < QUEUE_SIZE) {
        return -4;
    }
    for (uint32_t i = 0; i < QUEUE_SIZE; i++) {
        g_desc[i].addr = 0; g_desc[i].len = 0; g_desc[i].flags = 0; g_desc[i].next = 0;
        g_avail.ring[i] = 0; g_used.ring[i].id = 0; g_used.ring[i].len = 0;
    }
    g_avail.flags = 0; g_avail.idx = 0; g_avail.used_event = 0xffffU;
    g_used.flags = 0; g_used.idx = 0; g_used.avail_event = 0xffffU;
    g_last_used_idx = 0; g_next_avail_idx = 0;
    if (g_version == 2) {
        wr32(VIRTIO_MMIO_QUEUE_DESC_LOW, (uint32_t)(uintptr_t)&g_vq.desc[0]);
        wr32(VIRTIO_MMIO_QUEUE_DESC_HIGH, (uint32_t)((uintptr_t)&g_vq.desc[0] >> 32));
        wr32(VIRTIO_MMIO_QUEUE_AVAIL_LOW, (uint32_t)(uintptr_t)&g_vq.avail);
        wr32(VIRTIO_MMIO_QUEUE_AVAIL_HIGH, (uint32_t)((uintptr_t)&g_vq.avail >> 32));
        wr32(VIRTIO_MMIO_QUEUE_USED_LOW, (uint32_t)(uintptr_t)&g_vq.used);
        wr32(VIRTIO_MMIO_QUEUE_USED_HIGH, (uint32_t)((uintptr_t)&g_vq.used >> 32));
    } else {
        // Legacy: PFN must be programmed BEFORE QueueNum. Writing PFN
        // resets the queue in QEMU and clears QueueNum to 0, so
        // QueueNum (below) has to be the last queue register written.
        wr32(VIRTIO_MMIO_QUEUE_PFN, (uint32_t)((uintptr_t)&g_vq >> 12));
    }
    wr32(VIRTIO_MMIO_QUEUE_NUM, QUEUE_SIZE);
    if (g_version == 2) {
        wr32(VIRTIO_MMIO_QUEUE_READY, 1);
    }
    wr32(VIRTIO_MMIO_STATUS,
         VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_DRIVER_OK |
             (g_version == 2 ? VIRTIO_STATUS_FEATURES_OK : 0U));
    g_capacity_sectors = rd64_config(0);
    if (g_capacity_sectors == 0) return -5;
    return 0;
}

static int virtio_blk_io(uint32_t type, uint64_t sector, void *buf)
{
    uint16_t head;
    uint16_t d1;
    uint16_t d2;
    uint16_t expect;

    if (!g_base || rd32(VIRTIO_MMIO_STATUS) == 0) {
        return -1;
    }
    if (sector + 1 > g_capacity_sectors) {
        return -2;
    }
    g_hdr.type = type;
    g_hdr.reserved = 0;
    g_hdr.sector = sector;
    g_hdr.status = 0xffU;
    g_status_byte = 0xffU;

    head = (uint16_t)(g_next_avail_idx % QUEUE_SIZE);
    d1 = (uint16_t)((head + 1U) % QUEUE_SIZE);
    d2 = (uint16_t)((head + 2U) % QUEUE_SIZE);
    g_desc[head].addr = (uint64_t)(uintptr_t)&g_hdr;
    g_desc[head].len = (uint32_t)(sizeof(g_hdr) - 1U);
    g_desc[head].flags = VIRTQ_DESC_F_NEXT;
    g_desc[head].next = d1;
    g_desc[d1].addr = (uint64_t)(uintptr_t)buf;
    g_desc[d1].len = BLK_SECTOR_SIZE;
    g_desc[d1].flags = (type == VIRTIO_BLK_T_IN ? VIRTQ_DESC_F_WRITE : 0U) | VIRTQ_DESC_F_NEXT;
    g_desc[d1].next = d2;
    g_desc[d2].addr = (uint64_t)(uintptr_t)&g_status_byte;
    g_desc[d2].len = 1;
    g_desc[d2].flags = VIRTQ_DESC_F_WRITE;
    g_desc[d2].next = 0;

    g_avail.ring[g_next_avail_idx % QUEUE_SIZE] = head;
    g_next_avail_idx = (uint16_t)(g_next_avail_idx + 1U);
    __asm__ volatile("dsb sy" ::: "memory");
    g_avail.idx = g_next_avail_idx;
    __asm__ volatile("dsb sy" ::: "memory");

    mmio_barrier();
    wr32(VIRTIO_MMIO_QUEUE_NOTIFY, 0);
    mmio_barrier();

    expect = (uint16_t)(g_last_used_idx + 1U);
    if (wait_used(expect) != 0) {
        return -3;
    }
    g_last_used_idx = expect;
    if (g_status_byte != VIRTIO_BLK_S_OK) {
        return -4;
    }
    return 0;
}

int virtio_blk_read(uint64_t sector, void *buf)
{
    return virtio_blk_io(VIRTIO_BLK_T_IN, sector, buf);
}

int virtio_blk_write(uint64_t sector, const void *buf)
{
    return virtio_blk_io(VIRTIO_BLK_T_OUT, sector, (void *)buf);
}

uint8_t virtio_blk_last_status(void)
{
    return g_status_byte;
}

uint64_t virtio_blk_capacity_sectors(void)
{
    return g_capacity_sectors;
}

uint32_t virtio_blk_dbg_version(void) { return g_version; }
uint32_t virtio_blk_dbg_status(void) { return g_base ? rd32(VIRTIO_MMIO_STATUS) : 0; }
uint32_t virtio_blk_dbg_queue_max(void) { return g_base ? rd32(VIRTIO_MMIO_QUEUE_NUM_MAX) : 0; }
uint16_t virtio_blk_dbg_used_idx(void) { return g_used.idx; }
uint32_t virtio_blk_dbg_used_len(void) { return g_used.ring[0].len; }

uint32_t virtio_blk_dbg_queue_pfn(void) { return g_base ? rd32(VIRTIO_MMIO_QUEUE_PFN) : 0; }
uint32_t virtio_blk_dbg_queue_num(void) { return g_base ? rd32(VIRTIO_MMIO_QUEUE_NUM) : 0; }
uint64_t virtio_blk_dbg_vq_addr(void) { return (uint64_t)(uintptr_t)&g_vq; }
uint16_t virtio_blk_dbg_avail_idx(void) { return g_avail.idx; }

uint32_t virtio_blk_dbg_magic(void) { return g_base ? rd32(VIRTIO_MMIO_MAGIC) : 0; }
uint32_t virtio_blk_dbg_devid(void) { return g_base ? rd32(VIRTIO_MMIO_DEVICE_ID) : 0; }
uint32_t virtio_blk_dbg_devfeat(void) { return g_base ? rd32(VIRTIO_MMIO_DEVICE_FEATURES) : 0; }

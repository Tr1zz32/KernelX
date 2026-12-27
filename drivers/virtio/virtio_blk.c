#include <stddef.h>
#include <stdint.h>
#include <virtio_blk.h>
#include <vfs/vfsdef.h>
/* Registros virtio-mmio */
#define REG_MAGIC 0x000U
#define REG_VERSION 0x004U
#define REG_DEVICE_ID 0x008U
#define REG_DEVICE_FEATURES 0x010U
#define REG_DEVICE_FEATURES_SEL 0x014U
#define REG_DRIVER_FEATURES 0x020U
#define REG_DRIVER_FEATURES_SEL 0x024U
#define REG_GUEST_PAGE_SIZE 0x028U /* solo legacy */
#define REG_QUEUE_SEL 0x030U
#define REG_QUEUE_NUM_MAX 0x034U
#define REG_QUEUE_NUM 0x038U   /* solo escritura */
#define REG_QUEUE_ALIGN 0x03CU /* solo legacy */
#define REG_QUEUE_PFN 0x040U   /* solo legacy */
#define REG_QUEUE_READY 0x044U
#define REG_QUEUE_NOTIFY 0x050U
#define REG_STATUS 0x070U
#define REG_QUEUE_DESC_LOW 0x080U
#define REG_QUEUE_DESC_HIGH 0x084U
#define REG_QUEUE_AVAIL_LOW 0x090U
#define REG_QUEUE_AVAIL_HIGH 0x094U
#define REG_QUEUE_USED_LOW 0x0A0U
#define REG_QUEUE_USED_HIGH 0x0A4U
#define REG_CONFIG_GENERATION 0x0FCU
#define REG_CONFIG 0x100U

#define VIRTIO_MAGIC_VALUE 0x74726976U
#define VIRTIO_DEVICE_BLK 2U

#define STATUS_ACKNOWLEDGE 1U
#define STATUS_DRIVER 2U
#define STATUS_DRIVER_OK 4U
#define STATUS_FEATURES_OK 8U
#define STATUS_FAILED 128U

#define F_VERSION_1_HI 1U /* bit 32: bit 0 de la palabra alta */

#define DESC_F_NEXT 1U
#define DESC_F_WRITE 2U

#define BLK_T_IN 0U
#define BLK_T_OUT 1U
#define BLK_S_OK 0U
#define BLK_SECTOR_SIZE 512U

#define QUEUE_SIZE 16U
#define PAGE_SIZE 4096U
#define TIMEOUT_S 1U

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
    uint16_t used_event;
};

struct virtq_used_elem {
    uint32_t id;
    uint32_t len;
};

struct virtq_used {
    uint16_t flags;
    uint16_t idx;
    struct virtq_used_elem ring[QUEUE_SIZE];
    uint16_t avail_event;
};

/* Layout legacy: el used ring empieza en la siguiente pagina.
 * Modern recibe las tres direcciones por separado, asi que tambien sirve. */
struct virtq {
    struct virtq_desc desc[QUEUE_SIZE];
    struct virtq_avail avail;
    uint8_t pad[PAGE_SIZE - QUEUE_SIZE * sizeof(struct virtq_desc) - sizeof(struct virtq_avail)];
    struct virtq_used used;
};
_Static_assert(offsetof(struct virtq, used) == PAGE_SIZE, "used ring mal alineado");

/* Exactamente 16 bytes: el status va en su propio descriptor. */
struct virtio_blk_hdr {
    uint32_t type;
    uint32_t reserved;
    uint64_t sector;
};
_Static_assert(sizeof(struct virtio_blk_hdr) == 16, "header virtio-blk");

__attribute__((aligned(PAGE_SIZE))) static struct virtq g_vq;
static struct virtio_blk_hdr g_hdr;
static volatile uint8_t g_status_byte;
static volatile uint8_t *g_base;
static uint64_t g_capacity_sectors;
static uint32_t g_version;
static uint32_t g_queue_num;
static uint16_t g_last_used_idx;
static uint16_t g_next_avail_idx;
static int g_ready;

static uint32_t rd32(uint32_t off)
{
    return *(volatile uint32_t *)(g_base + off);
}

static void wr32(uint32_t off, uint32_t v)
{
    *(volatile uint32_t *)(g_base + off) = v;
}

static void wr64(uint32_t off_lo, uint32_t off_hi, const void *p)
{
    uint64_t a = (uint64_t)(uintptr_t)p; /* asume identity map */
    wr32(off_lo, (uint32_t)a);
    wr32(off_hi, (uint32_t)(a >> 32));
}

static void barrier(void)
{
    __asm__ volatile("dsb sy" ::: "memory");
}

static uint64_t timer_freq(void)
{
    uint64_t v;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v));
    return v;
}

static uint64_t timer_now(void)
{
    uint64_t v;
    __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(v));
    return v;
}

static uint16_t used_idx(void)
{
    return *(volatile uint16_t *)&g_vq.used.idx;
}

/* Sondeo con timeout real. Sin wfe: sin IRQ ni eventos podria no despertar. */
static int wait_used(uint16_t expect)
{
    uint64_t start = timer_now();
    uint64_t limit = timer_freq() * TIMEOUT_S;

    while (used_idx() != expect) {
        if (timer_now() - start > limit)
            return -1;
        __asm__ volatile("yield");
    }
    barrier(); /* used.idx se lee antes que datos y status */
    return 0;
}

static uint64_t read_capacity(void)
{
    uint32_t before, after, lo, hi;

    do {
        before = g_version == 2 ? rd32(REG_CONFIG_GENERATION) : 0;
        lo = rd32(REG_CONFIG);
        hi = rd32(REG_CONFIG + 4U);
        after = g_version == 2 ? rd32(REG_CONFIG_GENERATION) : 0;
    } while (before != after);

    return ((uint64_t)hi << 32) | lo;
}

static int fail(int err)
{
    wr32(REG_STATUS, STATUS_FAILED);
    return err;
}

int virtio_blk_probe(uint64_t mmio_base)
{
    volatile uint32_t *regs = (volatile uint32_t *)(uintptr_t)mmio_base;

    if (regs[REG_MAGIC / 4] != VIRTIO_MAGIC_VALUE)
        return -1;
    if (regs[REG_DEVICE_ID / 4] != VIRTIO_DEVICE_BLK)
        return -2;
    return 0;
}

int virtio_blk_init(uint64_t mmio_base)
{
    uint32_t status = STATUS_ACKNOWLEDGE;
    int err;

    g_ready = 0;
    g_base = NULL;
    g_capacity_sectors = 0;
    g_version = 0;
    g_queue_num = 0;
    g_last_used_idx = 0;
    g_next_avail_idx = 0;

    err = virtio_blk_probe(mmio_base);
    if (err)
        return err;

    g_base = (volatile uint8_t *)(uintptr_t)mmio_base;
    g_version = rd32(REG_VERSION);
    if (g_version != 1 && g_version != 2)
        return -3;

    wr32(REG_STATUS, 0);
    while (g_version == 2 && rd32(REG_STATUS) != 0)
        ;
    wr32(REG_STATUS, status);
    status |= STATUS_DRIVER;
    wr32(REG_STATUS, status);

    wr32(REG_DRIVER_FEATURES_SEL, 0);
    wr32(REG_DRIVER_FEATURES, 0);

    if (g_version == 2) {
        wr32(REG_DEVICE_FEATURES_SEL, 1);
        if (!(rd32(REG_DEVICE_FEATURES) & F_VERSION_1_HI))
            return fail(-3);
        wr32(REG_DRIVER_FEATURES_SEL, 1);
        wr32(REG_DRIVER_FEATURES, F_VERSION_1_HI);

        status |= STATUS_FEATURES_OK;
        wr32(REG_STATUS, status);
        if (!(rd32(REG_STATUS) & STATUS_FEATURES_OK))
            return fail(-3);
    } else {
        wr32(REG_GUEST_PAGE_SIZE, PAGE_SIZE);
    }

    wr32(REG_QUEUE_SEL, 0);
    if (rd32(REG_QUEUE_NUM_MAX) < QUEUE_SIZE)
        return fail(-4);
    if (rd32(g_version == 2 ? REG_QUEUE_READY : REG_QUEUE_PFN) != 0)
        return fail(-4);

    for (size_t i = 0; i < sizeof(g_vq); i++)
        ((volatile uint8_t *)&g_vq)[i] = 0;

    wr32(REG_QUEUE_NUM, QUEUE_SIZE);
    g_queue_num = QUEUE_SIZE;
    barrier();

    if (g_version == 2) {
        wr64(REG_QUEUE_DESC_LOW, REG_QUEUE_DESC_HIGH, g_vq.desc);
        wr64(REG_QUEUE_AVAIL_LOW, REG_QUEUE_AVAIL_HIGH, &g_vq.avail);
        wr64(REG_QUEUE_USED_LOW, REG_QUEUE_USED_HIGH, &g_vq.used);
        wr32(REG_QUEUE_READY, 1);
    } else {
        wr32(REG_QUEUE_ALIGN, PAGE_SIZE);
        wr32(REG_QUEUE_PFN, (uint32_t)((uintptr_t)&g_vq / PAGE_SIZE));
    }

    wr32(REG_STATUS, status | STATUS_DRIVER_OK);

    g_capacity_sectors = read_capacity();
    if (g_capacity_sectors == 0)
        return fail(-5);

    g_ready = 1;
    return 0;
}

static void set_desc(uint16_t i, const volatile void *p, uint32_t len, uint16_t flags,
                     uint16_t next)
{
    g_vq.desc[i].addr = (uint64_t)(uintptr_t)p;
    g_vq.desc[i].len = len;
    g_vq.desc[i].flags = flags;
    g_vq.desc[i].next = next;
}
static int virtio_blk_io(uint32_t type, uint64_t sector, void *buf)
{
    uint16_t expect;

    if (!g_ready || !buf)
        return -1;
    if (sector >= g_capacity_sectors)
        return -2;

    g_hdr.type = type;
    g_hdr.reserved = 0;
    g_hdr.sector = sector;
    g_status_byte = 0xFFU;

    set_desc(0, &g_hdr, sizeof(g_hdr), DESC_F_NEXT, 1);
    set_desc(1, buf, BLK_SECTOR_SIZE,
             (uint16_t)(DESC_F_NEXT | (type == BLK_T_IN ? DESC_F_WRITE : 0U)), 2);
    set_desc(2, &g_status_byte, 1, DESC_F_WRITE, 0);

    g_vq.avail.ring[g_next_avail_idx % QUEUE_SIZE] = 0;
    barrier();
    *(volatile uint16_t *)&g_vq.avail.idx = ++g_next_avail_idx;
    barrier();
    wr32(REG_QUEUE_NOTIFY, 0);

    expect = (uint16_t)(g_last_used_idx + 1U);
    if (wait_used(expect) != 0) {
        /* Reset para que el dispositivo no escriba mas tarde en buf.
         * Hay que volver a llamar a virtio_blk_init(). */
        g_ready = 0;
        wr32(REG_STATUS, 0);
        while (g_version == 2 && rd32(REG_STATUS) != 0)
            ;
        return -3;
    }
    g_last_used_idx = expect;

    return g_status_byte == BLK_S_OK ? 0 : -4;
}

int virtio_blk_read(struct BlockDev *p, uint64_t sector, void *buf)
{
    (void)p;
    return virtio_blk_io(BLK_T_IN, sector, buf);
}

int virtio_blk_write(struct BlockDev *p, uint64_t sector, const void *buf)
{
    (void)p;
    return virtio_blk_io(BLK_T_OUT, sector, (void *)buf);
}

uint8_t virtio_blk_last_status(void)
{
    return g_status_byte;
}

uint64_t virtio_blk_capacity_sectors(void)
{
    return g_capacity_sectors;
}

uint32_t virtio_blk_dbg_version(void)
{
    return g_version;
}

uint32_t virtio_blk_dbg_status(void)
{
    return g_base ? rd32(REG_STATUS) : 0;
}

uint32_t virtio_blk_dbg_queue_max(void)
{
    return g_base ? rd32(REG_QUEUE_NUM_MAX) : 0;
}

uint16_t virtio_blk_dbg_used_idx(void)
{
    return used_idx();
}

/* Longitud de la ultima peticion completada. */
uint32_t virtio_blk_dbg_used_len(void)
{
    uint16_t last = (uint16_t)(g_last_used_idx - 1U);
    return g_vq.used.ring[last % QUEUE_SIZE].len;
}

uint32_t virtio_blk_dbg_queue_pfn(void)
{
    return g_base && g_version == 1 ? rd32(REG_QUEUE_PFN) : 0;
}

uint32_t virtio_blk_dbg_queue_num(void)
{
    return g_queue_num;
}

uint64_t virtio_blk_dbg_vq_addr(void)
{
    return (uint64_t)(uintptr_t)&g_vq;
}

uint16_t virtio_blk_dbg_avail_idx(void)
{
    return g_vq.avail.idx;
}

uint32_t virtio_blk_dbg_magic(void)
{
    return g_base ? rd32(REG_MAGIC) : 0;
}

uint32_t virtio_blk_dbg_devid(void)
{
    return g_base ? rd32(REG_DEVICE_ID) : 0;
}

uint32_t virtio_blk_dbg_devfeat(void)
{
    if (!g_base)
        return 0;
    wr32(REG_DEVICE_FEATURES_SEL, 0);
    return rd32(REG_DEVICE_FEATURES);
}

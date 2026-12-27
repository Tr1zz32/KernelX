#include <fdt.h>
#include <console.h>
#include <stddef.h>
#include <stdint.h>

#define FDT_MAGIC 0xd00dfeedU
#define FDT_BEGIN_NODE 1U
#define FDT_END_NODE 2U
#define FDT_PROP 3U
#define FDT_NOP 4U
#define FDT_END 9U

struct fdt_header {
    uint32_t magic;
    uint32_t totalsize;
    uint32_t off_dt_struct;
    uint32_t off_dt_strings;
    uint32_t off_mem_rsvmap;
    uint32_t version;
    uint32_t last_comp_version;
    uint32_t boot_cpuid_phys;
    uint32_t size_dt_strings;
    uint32_t size_dt_struct;
};

const uint8_t *g_dtb_saved;
static const uint8_t *g_struct;
static const uint8_t *g_strings;
static uint32_t g_struct_size;

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static const uint8_t *align4(const uint8_t *p)
{
    uintptr_t v = (uintptr_t)p;
    return (const uint8_t *)((v + 3U) & ~(uintptr_t)3U);
}

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static int prop_is(uint32_t nameoff, const char *want)
{
    return streq((const char *)(g_strings + nameoff), want);
}

static int starts_with(const char *s, const char *prefix)
{
    while (*prefix) {
        if (*s != *prefix)
            return 0;
        s++;
        prefix++;
    }
    return 1;
}

void fdt_init(const void *dtb)
{
    g_dtb_saved = (const uint8_t *)dtb;
    g_struct = NULL;
    g_strings = NULL;
    g_struct_size = 0;
    if (!dtb || be32((const uint8_t *)dtb) != FDT_MAGIC)
        return;
    const uint8_t *base = (const uint8_t *)dtb;
    g_struct = base + be32(base + 8);
    g_strings = base + be32(base + 12);
    g_struct_size = be32(base + 36);
}

int fdt_find_virtio_mmio_n(uint64_t *addr_out, uint64_t *size_out, unsigned want_index)

{
    if (!g_struct || !addr_out || !size_out)
        return -1;
    const uint8_t *p = g_struct;
    const uint8_t *end = g_struct + g_struct_size;
    uint32_t addr_cells = 2, size_cells = 2;
    int depth = 0;
    int in_virtio = 0;
    unsigned seen = 0;

    while (p + 4 <= end) {
        uint32_t tag = be32(p);
        p += 4;
        if (tag == FDT_BEGIN_NODE) {
            const char *name = (const char *)p;
            const uint8_t *q = (const uint8_t *)name;
            while (q < end && *q != 0)
                q++;
            p = align4(q + 1);
            depth++;
            if (depth == 1) {
                addr_cells = 2;
                size_cells = 2;
                in_virtio = 0;
            } else if (depth == 2) {
                in_virtio = starts_with(name, "virtio");
            }
        } else if (tag == FDT_END_NODE) {
            if (depth == 2)
                in_virtio = 0;
            depth--;
            if (depth < 0)
                break;
        } else if (tag == FDT_PROP) {
            if (p + 8 > end)
                break;
            uint32_t len = be32(p);
            uint32_t nameoff = be32(p + 4);
            const uint8_t *val = p + 8;
            if (depth == 1 && prop_is(nameoff, "#address-cells") && len >= 4) {
                addr_cells = be32(val);
            } else if (depth == 1 && prop_is(nameoff, "#size-cells") && len >= 4) {
                size_cells = be32(val);
            } else if (depth == 2 && prop_is(nameoff, "compatible") && len >= 6 && val[0] == 'v' &&
                       val[1] == 'i' && val[2] == 'r' && val[3] == 't' && val[4] == 'i' &&
                       val[5] == 'o') {
                in_virtio = 1;
            } else if (in_virtio && prop_is(nameoff, "reg")) {
                uint32_t need = (addr_cells + size_cells) * 4U;
                if (len < need) {
                    p = align4(val + len);
                    continue;
                }
                uint64_t addr = 0, size = 0;
                for (uint32_t i = 0; i < addr_cells; i++)
                    addr = (addr << 32) | be32(val + i * 4U);
                for (uint32_t i = 0; i < size_cells; i++)
                    size = (size << 32) | be32(val + (addr_cells + i) * 4U);
                if (seen == want_index) {
                    *addr_out = addr;
                    *size_out = size;
                    return 0;
                }
                seen++;
                in_virtio = 0;
            }
            p = align4(val + len);
        } else if (tag == FDT_NOP) {
            continue;
        } else {
            break;
        }
    }
    return -1;
}

void fdt_debug_dump(void)
{
    if (!g_struct) {
        con_puts("FDT: sin struct, primeros bytes=");
        // g_dtb_saved lo fija fdt_init aunque el magic falle
        extern const uint8_t *g_dtb_saved;
        if (g_dtb_saved) {
            static const char hx[] = "0123456789abcdef";
            for (int i = 0; i < 32; i++) {
                uint8_t b = g_dtb_saved[i];
                con_putc(hx[b >> 4]);
                con_putc(hx[b & 15]);
                con_putc(' ');
            }
        } else
            con_puts("(sin puntero)");
        con_putc('\n');
        return;
    }
    const uint8_t *p = g_struct;
    const uint8_t *end = g_struct + g_struct_size;
    int depth = 0;
    con_puts("FDT dump size=");
    {
        char b[11];
        int i = 0;
        unsigned v = g_struct_size;
        if (!v)
            b[i++] = '0';
        char t[11];
        int j = 0;
        while (v) {
            t[j++] = '0' + v % 10;
            v /= 10;
        }
        while (j)
            b[i++] = t[--j];
        b[i] = 0;
        con_puts(b);
    }
    con_putc('\n');
    while (p + 4 <= end && depth >= 0) {
        uint32_t tag = be32(p);
        p += 4;
        if (tag == FDT_BEGIN_NODE) {
            const char *name = (const char *)p;
            const uint8_t *q = (const uint8_t *)name;
            while (q < end && *q)
                q++;
            con_puts("NODE d=");
            con_putc('0' + depth);
            con_puts(" ");
            con_puts(name[0] ? name : "(root)");
            con_putc('\n');
            p = align4(q + 1);
            depth++;
        } else if (tag == FDT_END_NODE) {
            depth--;
        } else if (tag == FDT_PROP) {
            uint32_t len = be32(p);
            uint32_t no = be32(p + 4);
            con_puts(" PROP ");
            con_puts((const char *)(g_strings + no));
            con_puts(" len=");
            {
                char b[8];
                int i = 0;
                unsigned v = len;
                char t[8];
                int j = 0;
                if (!v)
                    t[j++] = '0';
                while (v) {
                    t[j++] = '0' + v % 10;
                    v /= 10;
                }
                while (j)
                    b[i++] = t[--j];
                b[i] = 0;
                con_puts(b);
            }
            const uint8_t *val = p + 8;
            if (len >= 4 && prop_is(no, "#address-cells")) {
                con_puts(" val=");
                con_putc('0' + be32(val));
            }
            if (len >= 8 && prop_is(no, "reg")) {
                con_puts(" reg32=");
                con_putc('0' + (be32(val) >> 28));
            }
            con_putc('\n');
            p = align4(val + len);
        } else if (tag == FDT_END)
            break;
        else if (tag != FDT_NOP)
            break;
    }
}

int fdt_find_virtio_mmio(uint64_t *addr_out, uint64_t *size_out)
{
    return fdt_find_virtio_mmio_n(addr_out, size_out, 0);
}

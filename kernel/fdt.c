#include <fdt.h>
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

static const struct fdt_header *g_fdt;
static const uint8_t *g_struct;
static const uint8_t *g_strings;
static uint32_t g_struct_size;

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) |
           (uint32_t)p[3];
}

static uint64_t be64(const uint8_t *p)
{
    return ((uint64_t)be32(p) << 32) | (uint64_t)be32(p + 4);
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

static int prop_is(const uint8_t *prop, uint32_t nameoff, const char *want)
{
    const char *name = (const char *)(g_strings + nameoff);
    (void)prop;
    return streq(name, want);
}

void fdt_init(const void *dtb)
{
    g_fdt = (const struct fdt_header *)dtb;
    g_struct = NULL;
    g_strings = NULL;
    g_struct_size = 0;
    if (!dtb || be32((const uint8_t *)dtb) != FDT_MAGIC) {
        return;
    }
    g_struct = (const uint8_t *)dtb + be32((const uint8_t *)dtb + 8);
    g_strings = (const uint8_t *)dtb + be32((const uint8_t *)dtb + 12);
    g_struct_size = be32((const uint8_t *)dtb + 40);
    (void)g_fdt;
}

int fdt_find_virtio_mmio(uint64_t *addr_out, uint64_t *size_out)
{
    const uint8_t *p;
    const uint8_t *end;
    uint32_t addr_cells = 2;
    uint32_t size_cells = 2;
    int found = 0;
    int depth = 0;

    if (!g_struct || !addr_out || !size_out) {
        return -1;
    }
    p = g_struct;
    end = g_struct + g_struct_size;
    while (p + 4 <= end) {
        uint32_t tag = be32(p);
        p += 4;
        if (tag == FDT_BEGIN_NODE) {
            const char *name = (const char *)p;
            int is_virtio;
            p = (const uint8_t *)name;
            while (p < end && *p != 0) {
                p++;
            }
            p = align4(p + 1);
            depth++;
            is_virtio = (name[0] == 'v' && name[1] == 'i' && name[2] == 'r' &&
                         name[3] == 't' && name[4] == 'i' && name[5] == 'o');
            if (is_virtio && depth == 2) {
                found = 1;
            }
            if (depth == 1) {
                addr_cells = 2;
                size_cells = 2;
            }
        } else if (tag == FDT_END_NODE) {
            depth--;
            if (depth < 0) {
                break;
            }
        } else if (tag == FDT_PROP) {
            uint32_t len;
            uint32_t nameoff;
            const uint8_t *val;
            if (p + 8 > end) {
                break;
            }
            len = be32(p);
            nameoff = be32(p + 4);
            val = p + 8;
            if (prop_is(val, nameoff, "compatible") && found) {
                // compatible: "virtio,mmio"
                if (len >= 12 && val[0] == 'v' && val[1] == 'i' && val[2] == 'r' &&
                    val[3] == 't' && val[4] == 'i' && val[5] == 'o') {
                    // Seguir leyendo: el reg viene justo despues.
                }
            } else if (prop_is(val, nameoff, "#address-cells") && depth == 1 &&
                       len >= 4) {
                addr_cells = be32(val);
            } else if (prop_is(val, nameoff, "#size-cells") && depth == 1 && len >= 4) {
                size_cells = be32(val);
            } else if (prop_is(val, nameoff, "reg") && found && len >= 4) {
                uint32_t cells = addr_cells + size_cells;
                uint32_t need = cells * 4U;
                if (len >= need) {
                    uint64_t addr = 0;
                    uint64_t size = 0;
                    uint32_t i;
                    for (i = 0; i < addr_cells; i++) {
                        addr = (addr << 32) | be32(val + i * 4U);
                    }
                    for (i = 0; i < size_cells; i++) {
                        size = (size << 32) | be32(val + (addr_cells + i) * 4U);
                    }
                    *addr_out = addr;
                    *size_out = size;
                    return 0;
                }
            }
            p = align4(val + len);
        } else if (tag == FDT_NOP) {
            continue;
        } else if (tag == FDT_END) {
            break;
        } else {
            break;
        }
    }
    return -1;
}

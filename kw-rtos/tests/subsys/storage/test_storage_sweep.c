/* Requests of every size at every place that breaks a check, through a partition and through the block device of a partition: they
 * are refused with KW_EINVAL, or they touch exactly what they name, and never another partition (kw_sweep.h). What no partition
 * covers stays within reach of the device itself. The kernel stand-in, one thread. */
#include <kw/drivers/block.h>
#include <kw/storage.h>
#include <devicetree_generated.h>
#include "block/ramdev.h"
#include "kw_stub_kernel.h"
#include "kw_sweep.h"

KW_SWEEP_MAIN

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 30) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define B     RAMDEV_BLOCK
#define BYTES ((uint32_t)KW_CFG_RAMDISK_BYTES)
static uint8_t should[KW_CFG_RAMDISK_BYTES], data[KW_CFG_RAMDISK_BYTES], back[KW_CFG_RAMDISK_BYTES];
static struct kw_sweep_medium medium = { NULL, should, sizeof should, NULL, 0, 0 };

enum { READ, WRITE, ERASE };

/* r is the answer to a request for `len` bytes at byte `at` of the partition, both in 64 bits. An erase changes nothing: this
 * device needs none. 1: it was the right answer, and nothing else has happened. */
static int judge(const struct kw_partition *p, int op, int r, uint64_t at, uint64_t len, int good, const char *what,
                 uint32_t a, uint32_t b, uint32_t c)
{
    const uint64_t from = (uint64_t)p->start * B + at;

    if (r != KW_OK)
        return kw_sweep_refused(&medium, what, a, b, c, op != READ) && !good && r == KW_EINVAL;
    if (good && op == WRITE)
        memcpy(should + from, data, len);
    if (good ? op == READ && memcmp(back, should + from, len) != 0 : op != ERASE && len != 0u)
        kw_sweep_harm++;                                    /* the sweep names none that is good and longer than the disk */
    return kw_sweep_accepted(&medium, what, a, b, c, op != READ) && good;
}

static uint32_t sweep_partition(const struct kw_partition *p)
{
    static struct kw_sweep_set set;
    uint32_t i, j, bad = 0;

    kw_sweep_edges(&set, p->count, 1);
    kw_sweep_wraps(&set, B);
    kw_sweep_add(&set, 0u - p->start);                      /* the start of the device, in 32 bits */
    kw_sweep_add(&set, 0u - p->start + 1u);
    for (i = 0; i < set.n; i++)
        for (j = 0; j < set.n; j++) {
            const uint32_t u = set.v[i], n = set.v[j];
            const int good = kw_sweep_in(u, n, p->count);

            bad += !judge(p, READ, kw_part_read(p, u, back, n), (uint64_t)u * B, (uint64_t)n * B, good, "read", u, n, 0);
            bad += !judge(p, WRITE, kw_part_write(p, u, data, n), (uint64_t)u * B, (uint64_t)n * B, good, "write", u, n, 0);
            bad += !judge(p, ERASE, kw_part_erase(p, u, n), (uint64_t)u * B, (uint64_t)n * B, good, "erase", u, n, 0);
        }
    return bad;
}

static uint32_t sweep_blockdev(const struct kw_partition *p, uint32_t block_bytes)
{
    static struct kw_sweep_set blocks, offs;
    struct kw_part_blockdev pb;
    uint32_t i, j, k, bad = 0;

    CHECK(kw_blockdev_from_partition(p, &pb, block_bytes) == KW_OK && pb.bd.block_size == block_bytes);
    kw_sweep_edges(&blocks, pb.bd.block_count, 1);
    kw_sweep_wraps(&blocks, block_bytes);
    kw_sweep_wraps(&blocks, block_bytes / B);               /* the number of the first unit wraps */
    kw_sweep_edges(&offs, block_bytes, B);
    for (i = 0; i < blocks.n; i++) {
        const uint32_t b = blocks.v[i];
        const int there = b < pb.bd.block_count;

        bad += !judge(p, ERASE, pb.bd.erase(pb.bd.ctx, b), (uint64_t)b * block_bytes, block_bytes, there, "blockdev erase", b, 0, 0);
        for (j = 0; j < offs.n; j++)
            for (k = 0; k < offs.n; k++) {
                const uint32_t o = offs.v[j], n = offs.v[k];
                const uint64_t at = (uint64_t)b * block_bytes + o;
                const int good = there && kw_sweep_in(o, n, block_bytes) && o % B == 0u && n % B == 0u;

                bad += !judge(p, READ, pb.bd.read(pb.bd.ctx, b, o, back, n), at, n, good, "blockdev read", b, o, n);
                bad += !judge(p, WRITE, pb.bd.prog(pb.bd.ctx, b, o, data, n), at, n, good, "blockdev prog", b, o, n);
            }
    }
    return bad;
}

static void test_partitions(void)
{
    uint32_t i, bytes;

    for (i = 6; i <= 8u; i++) {
        const struct kw_partition *p = kw_part_find(i);

        CHECK(p != NULL && sweep_partition(p) == 0u);
        for (bytes = B; bytes <= 4096u; bytes *= 2u)
            CHECK(sweep_blockdev(p, bytes) == 0u);
    }
}

/* Blocks that no partition covers: the first and the last one of the gap, and of the device. */
static void test_gap(void)
{
    static const uint32_t at[] = { 24, 31, 0, 39 };
    uint32_t i;

    for (i = 0; i < 4u; i++) {
        kw_sweep_begin(&medium);
        memset(data, (int)(0xC0u + i), B);
        CHECK(kw_block_write(&kw_dev_ramdisk0, at[i], data, 1) == KW_OK);
        memcpy(should + at[i] * B, data, B);
        CHECK(kw_sweep_accepted(&medium, "gap", at[i], 1, 0, 1));
        CHECK(kw_block_read(&kw_dev_ramdisk0, at[i], back, 1) == KW_OK && memcmp(back, data, B) == 0);
    }
}

int main(void)
{
    uint8_t *mem = ((struct ramdev_data *)kw_dev_ramdisk0.data)->mem;
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_ramdisk0) && BYTES == 40u * B);
    for (i = 0; i < BYTES; i++) {
        mem[i] = (uint8_t)(i * 7u + (i >> 8));
        data[i] = (uint8_t)(i * 31u + 5u);
    }
    medium.is = mem;
    kw_sweep_begin(&medium);
    test_partitions();
    test_gap();
    kw_sweep_verdict();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

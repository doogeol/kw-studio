/* Partitions, their block devices, driver ramdev and the areas that are closed for writing as 32-bit code, against the same
 * questions in 64 bits: the host runs them with more judges (tests/subsys/storage/). Without a kernel, from main(). */
#include <string.h>
#include "../../harness/kw_sweep.h"
#include "../kernel/test_image.h"
#include "block/ramdev.h"
#include "devicetree_generated.h"
#include <kw/drivers/block.h>
#include <kw/guard.h>
#include <kw/storage.h>

/* The runner reads these. */
KW_USED volatile uint32_t failed_at, asked, refused, done;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

#define DISK (&kw_dev_ramdisk0)
#define B    RAMDEV_BLOCK
#define BLOCKS (KW_CFG_RAMDISK_BYTES / B)
static uint8_t data[8u * B], back[8u * B];
static uint32_t closed_open;                            /* 1: the partition "closed" is open */

/* A write to [at, at + n) of the disk may happen. */
static int allowed(uint64_t at, uint64_t n)
{
    return n == 0u || !((closed_open == 0u && at < 16u && at + n > 8u) || (at < 32u && at + n > 24u));
}

static uint32_t mark;
static void write_one(const struct kw_partition *p, uint32_t u, uint32_t n)
{
    const uint8_t *mem = ((const struct ramdev_data *)DISK->data)->mem;
    const uint32_t start = p != NULL ? p->start : 0u, limit = p != NULL ? p->count : BLOCKS;
    const int in = kw_sweep_in(u, n, limit), ro = p != NULL && (p->flags & KW_PART_RO) != 0u;
    const int want = ro ? KW_EPERM : !in ? KW_EINVAL : allowed((uint64_t)start + u, n) ? KW_OK : KW_EPERM;

    if (in && n > 8u && want == KW_OK)
        return;                                         /* the buffer ends there */
    memset(data, (int)(++mark & 0x7Fu), sizeof data);
    MUST((p != NULL ? kw_part_write(p, u, data, n) : kw_block_write(DISK, u, data, n)) == want);
    asked++;
    refused += want != KW_OK;
    if (want == KW_OK && n != 0u)
        MUST(memcmp(mem + (start + u) * B, data, n * B) == 0);
}

static void sweep(const struct kw_partition *p)
{
    static struct kw_sweep_set set;
    const uint32_t limit = p != NULL ? p->count : BLOCKS;
    uint32_t i, j;

    kw_sweep_edges(&set, limit, 8);
    kw_sweep_wraps(&set, B);
    kw_sweep_add(&set, 0u - (p != NULL ? p->start : 1u));
    kw_sweep_add(&set, 9);
    kw_sweep_add(&set, 23);
    kw_sweep_add(&set, 25);
    for (i = 0; i < set.n; i++)
        for (j = 0; j < set.n; j++) {
            const uint32_t u = set.v[i], n = set.v[j];

            write_one(p, u, n);
            if (n <= 8u || !kw_sweep_in(u, n, limit))
                MUST((p != NULL ? kw_part_read(p, u, back, n) : kw_block_read(DISK, u, back, n)) == (kw_sweep_in(u, n, limit) ? KW_OK : KW_EINVAL));
        }
}

static void sweep_blocks(const struct kw_partition *p, uint32_t bytes)
{
    static struct kw_sweep_set blocks, offs;
    struct kw_part_blockdev pb;
    uint32_t i, j, k;

    MUST(kw_blockdev_from_partition(p, &pb, bytes) == KW_OK);
    kw_sweep_edges(&blocks, pb.bd.block_count, 1);
    kw_sweep_wraps(&blocks, bytes);
    kw_sweep_wraps(&blocks, bytes / B);
    kw_sweep_edges(&offs, bytes, B);
    for (i = 0; i < blocks.n; i++)
        for (j = 0; j < offs.n; j++)
            for (k = 0; k < offs.n; k++, asked++) {
                const uint32_t b = blocks.v[i], o = offs.v[j], n = offs.v[k];
                const int good = b < pb.bd.block_count && kw_sweep_in(o, n, bytes) && o % B == 0u && n % B == 0u;

                MUST(pb.bd.read(pb.bd.ctx, b, o, back, n) == (good ? KW_OK : KW_EINVAL));
                refused += !good;
            }
}

int main(void)
{
    const uint32_t id = KW_GUARD_ID_CLOSED;
    struct kw_storage_geometry g;
    struct kw_guard_trip t;
    uint32_t i;

    MUST(kw_part_read(kw_part_find(6), 0, back, 1) == KW_ENODEV);
    MUST(kw_dev_init(0) == 0 && kw_dev_init(1) == 0 && kw_dev_is_ready(DISK));
    MUST(kw_storage_attach() == KW_EINVAL && kw_part_geometry(kw_part_find(10), &g) == KW_EINVAL);
    MUST(kw_part_read(kw_part_find(10), 0, back, 1) == KW_EINVAL && kw_part_write(kw_part_find(10), 0, data, 1) == KW_EINVAL);
    for (closed_open = 0; closed_open < 2u; closed_open++) {
        if (closed_open != 0u)
            MUST(kw_guard_open(id, KW_GUARD_KEY(id)) == KW_OK);
        sweep(NULL);
        for (i = 6; i <= 9u; i++)
            sweep(kw_part_find(i));
    }
    MUST(kw_guard_open(KW_GUARD_ID_FIXED, KW_GUARD_KEY(KW_GUARD_ID_FIXED)) == KW_EPERM && kw_guard_open(id, 0) == KW_EINVAL);
    kw_guard_close(id);
    MUST(kw_block_write(DISK, 8, data, 1) == KW_EPERM && kw_block_write(DISK, 16, data, 8) == KW_OK && kw_block_write(DISK, 39, data, 1) == KW_OK);
    sweep_blocks(kw_part_find(9), 1024);
    sweep_blocks(kw_part_find(9), 4096);
    kw_guard_get(&t);
    MUST(t.trips == 0u);
    done = 1;
    if (done)                                   /* always; the compiler does not know it */
        finish(0);
    kw_kernel_start();                          /* not reached: refers to the kernel */
    return 0;
}

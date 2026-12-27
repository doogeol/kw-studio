/* Requests of every size at every place that breaks a check, through a partition and through the block device of a partition: they
 * are refused with KW_EINVAL, or they touch exactly what they name, and never another partition (kw_sweep.h). What no partition
 * covers stays within reach of the device itself, and so does everything when a partition is bad. The second check of each path,
 * behind the sum and behind the divisions, is called here directly. The kernel stand-in, one thread.
 * 검사 조건을 위반하는 모든 위치와 크기로 파티션과 그 블록 장치를 통해 요청한다. KW_EINVAL로 거부되거나 요청한 부분만 건드려야
 * 하며 다른 파티션에는 절대 접근하면 안 된다(kw_sweep.h). 파티션이 없는 부분은 장치 자체를 통해 계속 접근할 수 있고 파티션이
 * 잘못돼도 장치 전체에 접근할 수 있다. 덧셈과 나눗셈 뒤 각 경로의 두 번째 검사를 여기서 직접 호출한다. 커널 대체 구현에서
 * 스레드 하나를 쓴다. */
#include "../../../subsys/storage/kw_storage.c"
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
 * device needs none. 1: it was the right answer, and nothing else has happened.
 * r은 파티션의 `at`번째 바이트에서 `len`바이트를 요청한 결과다. 두 값 모두 64비트다. 이 장치는 지우기가 필요 없으므로 지워도
 * 바뀌지 않는다. 1이면 응답이 올바르고 그 외에는 아무 일도 없었다. */
static int judge(const struct kw_partition *p, int op, int r, uint64_t at, uint64_t len, int good, const char *what,
                 uint32_t a, uint32_t b, uint32_t c)
{
    const uint64_t from = (uint64_t)p->start * B + at;

    if (r != KW_OK)
        return kw_sweep_refused(&medium, what, a, b, c, op != READ) && !good && r == KW_EINVAL;
    if (good && op == WRITE)
        memcpy(should + from, data, len);
    if (good ? op == READ && memcmp(back, should + from, len) != 0 : op != ERASE && len != 0u)
        kw_sweep_harm++;                                    /* the sweep names none that is good and longer than the disk
                                                             * 순회에서 디스크보다 길면서 유효한 요청은 지정하지 않는다 */
    return kw_sweep_accepted(&medium, what, a, b, c, op != READ) && good;
}

static uint32_t sweep_partition(const struct kw_partition *p)
{
    static struct kw_sweep_set set;
    uint32_t i, j, bad = 0;

    kw_sweep_edges(&set, p->count, 1);
    kw_sweep_wraps(&set, B);
    kw_sweep_add(&set, 0u - p->start);                      /* the start of the device, in 32 bits
                                                             * 32비트에서는 장치 시작점이다 */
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
    kw_sweep_wraps(&blocks, block_bytes / B);               /* the number of the first unit wraps / 첫 단위 번호가 오버플로한다 */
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

static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}

/* A partition behind the end of its device: every call refuses it, the driver is not asked, and the others and the device go on.
 * 장치 끝을 넘어선 파티션은 모든 호출에서 거부한다. 드라이버를 호출하지 않으며 다른 파티션과 장치는 계속 동작한다. */
static void test_bad_partition(void)
{
    const struct kw_partition *p = kw_part_find(9);
    struct kw_partition copy = *p;
    struct kw_storage_geometry g;
    struct kw_part_blockdev pb;
    uint32_t round, seen = kw_guard_seen[KW_GUARD_RAMDEV_L2];

    for (round = 0; round < 2u; round++) {              /* each of these seven calls asks the device; then all again
                                                         * 이 7개 호출이 각각 장치에 요청하고 다시 모두 반복한다 */
        CHECK(kw_part_read(p, 0, back, 1) == KW_EINVAL && kw_part_write(p, 0, data, 1) == KW_EINVAL && kw_part_erase(p, 0, 1) == KW_EINVAL);
        CHECK(kw_part_geometry(p, &g) == KW_EINVAL && kw_part_sync(p) == KW_EINVAL && kw_part_read(p, 0, back, 0) == KW_EINVAL);
        CHECK(kw_blockdev_from_partition(p, &pb, 0) == KW_EINVAL && kw_guard_seen[KW_GUARD_RAMDEV_L2] == seen);
        CHECK(kw_part_geometry(kw_part_find(8), &g) == KW_OK && g.count == 8u && kw_part_read(kw_part_find(8), 7, back, 1) == KW_OK);
        CHECK(kw_block_read(&kw_dev_ramdisk0, 39, back, 1) == KW_OK);
        CHECK(kw_storage_attach() == KW_EINVAL && kw_guard_seen[KW_GUARD_PART_L1] == 7u * (round + 1u));
    }
    copy.start = 0;                                     /* a partition that somebody has made up / 임의로 지어낸 파티션 */
    CHECK(kw_part_read(&copy, 0, back, 1) == KW_EINVAL && kw_part_write(&copy, 0, data, 1) == KW_EINVAL && kw_part_sync(&copy) == KW_EINVAL);
    CHECK(kw_sweep_refused(&medium, "bad partition", 0, 0, 0, 1));
}

/* What the first check would have refused arrives at the second one.
 * 첫 검사에서 거부됐을 요청이 두 번째 검사까지 도달한다. */
static void test_issue(void)
{
    static struct kw_sweep_set set, offs;
    const struct kw_partition *p = kw_part_find(7);
    struct kw_part_blockdev pb;
    uint32_t i, j, k, unit, count, bad = 0, trips = trip().trips;

    kw_sweep_edges(&set, p->count, 1);
    kw_sweep_wraps(&set, B);
    kw_sweep_add(&set, 0u - p->start);
    for (i = 0; i < set.n; i++)
        for (j = 0; j < set.n; j++) {
            const int good = kw_sweep_in(set.v[i], set.v[j], p->count);
            int r;

            unit = set.v[i];
            r = part_issue(p, &unit, set.v[j]);
            trips += !good;
            bad += r != (good ? KW_OK : KW_EGUARD) || trip().trips != trips || (good && unit != p->start + set.v[i]);
        }
    CHECK(bad == 0u && trip().site == KW_GUARD_SITE_PART);
    CHECK(kw_blockdev_from_partition(p, &pb, 1024) == KW_OK);
    kw_sweep_wraps(&set, 1024);
    kw_sweep_wraps(&set, 2);
    kw_sweep_edges(&offs, 1024, B);
    for (i = 0; i < set.n; i++)
        for (j = 0; j < offs.n; j++)
            for (k = 0; k < offs.n; k++) {
                const uint32_t o = offs.v[j], n = offs.v[k];
                const int good = (uint64_t)set.v[i] * 2u <= 0xFFFFFFFFu && kw_sweep_in(o, n, 1024) && o % B == 0u && n % B == 0u;
                const int r = pb_issue(&pb, set.v[i], o, n, &unit, &count);

                trips += !good;
                bad += r != (good ? KW_OK : KW_EGUARD) || trip().trips != trips ||
                       (good && (unit != set.v[i] * 2u + o / B || count != n / B));
            }
    CHECK(bad == 0u);
}

/* A size in the block device that somebody has overwritten. The piece would lie inside the partition, in another block of it.
 * 블록 장치의 크기 값을 누군가 덮어썼다. 조각이 파티션 안의 다른 블록에 놓이게 된다. */
static void test_wild_write(void)
{
    const struct kw_partition *p = kw_part_find(7);
    struct kw_part_blockdev pb;
    uint32_t i, trips;

    kw_sweep_begin(&medium);
    for (i = 0; i < 8u; i++) {
        CHECK(kw_blockdev_from_partition(p, &pb, 1024) == KW_OK);
        if (i < 5u)
            pb.block_units = i == 0u ? 1u : i == 1u ? 4u : i == 2u ? 0u : i == 3u ? 0x00800002u : 0xFFFFFFFFu;  /* the fourth: 1024 modulo 2^32
                 * 네 번째 값은 2^32로 나눈 나머지가 1024다 */
        else if (i < 7u)
            pb.bd.block_size = i == 5u ? 512u : 2048u;
        else
            pb.bd.read_size = 256u;
        memset(&kw_guard_record, 0, sizeof kw_guard_record);
        trips = trip().trips;
        CHECK(pb.bd.prog(pb.bd.ctx, 1, 0, data, B) == KW_EGUARD && pb.bd.read(pb.bd.ctx, 1, 0, back, B) == KW_EGUARD);
        CHECK(pb.bd.erase(pb.bd.ctx, 1) == KW_EGUARD && trip().trips == trips + 3u && trip().site == KW_GUARD_SITE_PART);
        kw_sweep_begin(&medium);                        /* in a build without the check it is right where it is asked for
                                                         * 검사를 뺀 빌드에서는 요청한 바로 그 자리에 있다 */
    }
    memset(&kw_guard_record, 0, sizeof kw_guard_record);
}

/* Blocks that no partition covers: the first and the last one of the gap, and of the device.
 * 파티션이 없는 블록 중 빈 구간의 처음과 끝, 장치의 처음과 끝을 검사한다. */
static void test_gap(void)
{
    static const uint32_t at[] = { 24, 31, 0, 39 };
    uint32_t i;

    memset(&kw_guard_record, 0, sizeof kw_guard_record);    /* a control may have made the driver refuse all writes
                                                             * 대조군에서 드라이버가 모든 쓰기를 거부하도록 했을 수 있다 */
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
    CHECK(trip().trips == 0u && kw_guard_seen[KW_GUARD_PART_L3] > 100u && kw_guard_seen[KW_GUARD_PB_L3] > 100u);
    CHECK(kw_guard_seen[KW_GUARD_RAMDEV_L2] == 0u);     /* a partition refuses by itself / 파티션이 자체적으로 거부한다 */
    test_bad_partition();
    test_gap();
    test_issue();
    test_wild_write();
    kw_sweep_verdict();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

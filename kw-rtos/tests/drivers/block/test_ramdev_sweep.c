/* Requests of every size at every place that breaks a check, for driver ramdev: kw_block_read() and kw_block_write() either say
 * KW_EINVAL or copy exactly the blocks that they name (kw_sweep.h). The device is one of the test's own, whose memory lies between
 * two fields of a pattern. Behind the entry check stands another one in front of the copy; it is called here directly. The
 * kernel stand-in, one thread.
 * ramdev 드라이버에서 검사 조건을 깨는 모든 위치와 크기로 요청한다. kw_block_read()와 kw_block_write()는 KW_EINVAL을
 * 반환하거나 지정된 블록만 정확히 복사해야 한다(kw_sweep.h). 테스트 자체 장치를 쓰며 메모리 양쪽에 패턴을 채운 영역을 둔다.
 * 진입 검사 뒤 복사 직전에 한 번 더 검사한다. 여기서는 그 검사를 직접 호출한다. 커널 대역과 스레드 하나를 쓴다. */
#include "devicetree_generated.h"

/* The one RAM disk under test has guard bytes on both sides.
 * 이 시험용 RAM 디스크의 양 끝에는 경계 검사 바이트가 있다. */
extern const struct kw_device disk;
#undef KW_DT_IS_BLOCK
#define KW_DT_IS_BLOCK(d) ((d) == &disk)
#include "../../../drivers/block/ramdev.c"
#include "kw_stub_kernel.h"
#include "kw_sweep.h"

KW_SWEEP_MAIN

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 30) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define FIELD  8192u
static struct { uint8_t before[FIELD]; struct ramdev_data d; uint8_t after[FIELD]; } arena;
static uint8_t should[sizeof arena], data[sizeof arena], back[sizeof arena];
static struct kw_sweep_medium medium = { (const uint8_t *)&arena, should, sizeof arena, NULL, 0, 0 };
static struct kw_devstate state;
const struct kw_device disk = { &ramdev_api, NULL, &arena.d, &state, &kw_drv_ramdev };

static int request(int write, uint32_t block, uint32_t count)
{
    const uint64_t at = (uint64_t)block * RAMDEV_BLOCK, len = (uint64_t)count * RAMDEV_BLOCK;
    int good = kw_sweep_in(block, count, BLOCKS), r;

    if (KW_SWEEP_MUTANT == 2 && (uint32_t)at + (uint64_t)(uint32_t)len > KW_CFG_RAMDISK_BYTES + FIELD)
        return 1;                                   /* it would leave the arena and end the program
                                                     * 할당 영역을 벗어나 프로그램이 종료될 것이다. */
    r = write ? kw_block_write(&disk, block, data, count) : kw_block_read(&disk, block, back, count);
    if (r != KW_OK)
        return kw_sweep_refused(&medium, "ramdev", block, count, 0, write) && !good && r == KW_EINVAL;
    if (good && write)
        memcpy(should + FIELD + at, data, len);
    if (good ? !write && memcmp(back, should + FIELD + at, len) != 0 : count != 0u)
        kw_sweep_harm++;
    return kw_sweep_accepted(&medium, "ramdev", block, count, 0, write) && good;
}

static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}

/* The last check alone, with everything that the first one would have refused.
 * 첫 검사에서 거부할 모든 경우를 마지막 검사에만 넣는다. */
static uint32_t issue_sweep(const struct kw_sweep_set *set)
{
    uint32_t i, j, at, bytes, bad = 0, trips = trip().trips;

    for (i = 0; i < set->n; i++)
        for (j = 0; j < set->n; j++) {
            const uint32_t block = set->v[i], count = set->v[j];
            const int good = kw_sweep_in(block, count, BLOCKS);
            const int r = ramdev_issue(block, count, &at, &bytes);

            trips += !good;
            bad += r != (good ? KW_OK : KW_EGUARD) || trip().trips != trips ||
                   (good && (at != block * RAMDEV_BLOCK || bytes != count * RAMDEV_BLOCK));
        }
    return bad;
}

/* After a trip, of whatever storage: nothing is written, and reads go on.
 * 어느 저장 장치에서든 보호 위반이 발생하면 쓰기는 전부 막고 읽기는 계속한다. */
static void test_latch(void)
{
    CHECK(trip().site == KW_GUARD_SITE_RAMDEV && trip().latched == 1u);
    CHECK(kw_block_write(&disk, 0, data, 1) == KW_EGUARD && kw_block_write(&disk, BLOCKS, data, 1) == KW_EGUARD);
    CHECK(kw_sweep_refused(&medium, "latch", 0, 1, 0, 1));
    CHECK(kw_block_read(&disk, 0, back, 1) == KW_OK && memcmp(back, arena.d.mem, RAMDEV_BLOCK) == 0);
}

int main(void)
{
    static struct kw_sweep_set set;
    uint32_t i, j, bad = 0, seed = 1;

    kw_sim_bus_reset();
    kw_stub_reset();
    kw_stub_start();
    state.state = KW_DEV_READY;
    for (i = 0; i < sizeof arena; i++) {
        ((uint8_t *)&arena)[i] = (uint8_t)(i * 7u + (i >> 8));
        data[i] = (uint8_t)(i * 31u + 5u);
    }
    kw_sweep_begin(&medium);
    kw_sweep_edges(&set, BLOCKS, 1);
    kw_sweep_wraps(&set, RAMDEV_BLOCK);
    for (i = 0; i < set.n; i++)
        for (j = 0; j < set.n; j++)
            bad += !request(0, set.v[i], set.v[j]) + !request(1, set.v[i], set.v[j]);
    for (i = 0; i < 18u; i++)
        for (j = 0; j < 18u; j++)
            bad += !request(0, i, j) + !request(1, i, j);
    for (i = 0; i < 50000u; i++)
        bad += !request((int)(i & 1u), kw_sweep_rnd(&seed), kw_sweep_rnd(&seed));
    CHECK(bad == 0u);
    CHECK(kw_block_read(&disk, 0, NULL, 1) == KW_EINVAL && kw_block_write(&disk, 0, NULL, 1) == KW_EINVAL);
    /* a read whose destination is the running firmware
     * 실행 중인 펌웨어를 목적지로 하는 읽기 */
    memset(back, 0x5A, sizeof back);
    kw_guard_code[0] = (uintptr_t)back + RAMDEV_BLOCK;
    kw_guard_code[1] = (uintptr_t)back + 2u * RAMDEV_BLOCK;
    CHECK(kw_block_read(&disk, 0, back, 2) == KW_EINVAL && kw_block_read(&disk, 0, back + 2u * RAMDEV_BLOCK - 1u, 1) == KW_EINVAL);
    CHECK(back[0] == 0x5A && back[RAMDEV_BLOCK] == 0x5A && back[2u * RAMDEV_BLOCK - 1u] == 0x5A);
    CHECK(kw_block_read(&disk, 0, back, 1) == KW_OK && back[RAMDEV_BLOCK] == 0x5A);
    kw_guard_code[0] = kw_guard_code[1] = 0u;
    CHECK(trip().trips == 0u && kw_guard_seen[KW_GUARD_RAMDEV_L2] > 1000u && kw_guard_seen[KW_GUARD_RAMDEV_L4] == 0u);
    CHECK(issue_sweep(&set) == 0u);
    test_latch();
    kw_sweep_verdict();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

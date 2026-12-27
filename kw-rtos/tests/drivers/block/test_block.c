/* Host test of class block and of the RAM disk driver, on the real kernel: contents, bounds, states, threads, and a driver
 * that arrives at run time.
 * 실제 커널에서 block 클래스와 RAM 디스크 드라이버를 호스트로 테스트한다. 내용과 범위, 상태, 스레드, 실행 중에 들어오는
 * 드라이버를 검사한다. */
#include "kw_test_pool.h"
#include <devicetree_generated.h>
#include <kw/dtcfg/tblk.h>
#include <kw/drivers/block.h>
#include "kw_sim_bus.h"
#include "tblk.h"

#define RAM0 (&kw_dev_ramdisk0)
#define RAM1 (&kw_dev_ramdisk1)
#define LATE (&kw_dev_late0)
#define B    512u
#define N    (KW_CFG_RAMDISK_BYTES / B)

extern const struct kw_driver kw_drv_tblk;

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

static uint8_t buf[KW_CFG_RAMDISK_BYTES + 1u], back[KW_CFG_RAMDISK_BYTES + 3u];
static struct kw_storage_geometry g;

static void fill(uint8_t *p, uint32_t len, uint32_t seed)
{
    uint32_t i;

    for (i = 0; i < len; i++)
        p[i] = (uint8_t)(i * 7u + (i >> 8) + seed);
}
static uint32_t count_of(const uint8_t *p, uint32_t len, uint8_t v)
{
    uint32_t i, n = 0;

    for (i = 0; i < len; i++)
        n += p[i] == v;
    return n;
}

void kw_test_boot(void)
{
    kw_sim_bus_reset();
    CHECK(kw_dev_init(0) == 0);
}

static void test_before_probe(void)
{
    CHECK(kw_block_read(RAM0, 0, buf, 1) == KW_ENODEV && kw_block_write(RAM0, 0, buf, 1) == KW_ENODEV);
    CHECK(kw_block_geometry(RAM0, &g) == KW_ENODEV);
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(RAM0) && kw_dev_is_ready(RAM1) && kw_dev_find("ram0") == RAM0);
}

static void test_contents(void)
{
    CHECK(kw_block_geometry(RAM0, &g) == KW_OK && g.unit == B && g.count == N && g.erase_units == 0 && g.flags == 0);
    memset(back, 0x5A, sizeof back);
    CHECK(kw_block_read(RAM0, 0, back, N) == KW_OK && count_of(back, N * B, 0) == N * B);     /* zero at reset
         * 리셋할 때 0이다. */
    CHECK(count_of(back + N * B, 3, 0x5A) == 3);
    fill(buf, 3 * B, 1);
    CHECK(kw_block_write(RAM0, 5, buf, 3) == KW_OK && kw_block_sync(RAM0) == KW_OK);
    CHECK(kw_block_read(RAM0, 5, back, 3) == KW_OK && memcmp(back, buf, 3 * B) == 0);
    CHECK(kw_block_read(RAM0, 0, back, N) == KW_OK && memcmp(back + 5 * B, buf, 3 * B) == 0);
    CHECK(count_of(back, 5 * B, 0) == 5 * B && count_of(back + 8 * B, (N - 8) * B, 0) == (N - 8) * B);  /* nothing beside
         * 옆에는 아무것도 없다. */
    CHECK(kw_block_read(RAM1, 0, back, N) == KW_OK && count_of(back, N * B, 0) == N * B);     /* memory of its own
         * 자체 메모리 */
    fill(buf + 1, 2 * B, 9);                                /* odd addresses; written over old data without an erase
                                                             * 홀수 주소이며 지우지 않고 기존 데이터에 덮어썼다. */
    CHECK(kw_block_write(RAM0, 6, buf + 1, 2) == KW_OK && kw_block_read(RAM0, 6, back + 3, 2) == KW_OK);
    CHECK(memcmp(back + 3, buf + 1, 2 * B) == 0);
}

static void test_bounds(void)
{
    static const uint32_t bad[][2] = { { N, 1 }, { N + 1, 0 }, { N - 1, 2 }, { 0, N + 1 }, { 0xFFFFFFFFu, 1 }, { 0xFFFFFFF0u, 0x20 },
                                       { 1, 0xFFFFFFFFu }, { 0x800000u, 1 }, { 0, 0x800000u } };       /* the last two: 2^32 bytes
                                            * 마지막 두 개는 2^32바이트다. */
    uint32_t i;

    CHECK(kw_block_write(RAM0, N - 1, buf, 1) == KW_OK && kw_block_read(RAM0, N - 1, back, 1) == KW_OK);
    CHECK(kw_block_read(RAM0, 0, buf, N) == KW_OK);
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(kw_block_read(RAM0, bad[i][0], back, bad[i][1]) == KW_EINVAL);
        CHECK(kw_block_write(RAM0, bad[i][0], back, bad[i][1]) == KW_EINVAL);
    }
    CHECK(kw_block_read(RAM0, 0, NULL, 1) == KW_EINVAL && kw_block_write(RAM0, 0, NULL, 1) == KW_EINVAL);
    CHECK(kw_block_read(RAM0, N, back, 0) == KW_OK && kw_block_write(RAM0, 0, back, 0) == KW_OK);
    CHECK(kw_block_read(RAM0, 0, back, N) == KW_OK && memcmp(back, buf, N * B) == 0);         /* a refused call changes nothing
         * 거부된 호출은 아무것도 바꾸지 않는다. */
}

static void test_suspend(void)
{
    CHECK(kw_block_read(RAM0, 0, buf, N) == KW_OK);
    CHECK(kw_pm_suspend() == KW_OK);
    CHECK(kw_block_read(RAM0, 0, back, 1) == KW_ENODEV && kw_block_write(RAM0, 0, back, 1) == KW_ENODEV);
    CHECK(kw_block_geometry(RAM0, &g) == KW_ENODEV);
    CHECK(kw_pm_resume() == 0 && kw_block_read(RAM0, 0, back, N) == KW_OK && memcmp(back, buf, N * B) == 0);
}

/* Threads on blocks of their own, on every core.
 * 모든 코어에서 스레드마다 자기 블록을 쓴다. */
static uint32_t wrong;
static void worker(void *arg)
{
    uint32_t me = (uint32_t)(uintptr_t)arg, k;
    uint8_t w[2 * B], r[2 * B];

    for (k = 0; k < 200u; k++) {
        memset(w, (int)(me * 16u + (k & 15u)), sizeof w);
        if (kw_block_write(RAM1, me * 2u, w, 2) != KW_OK || kw_block_read(RAM1, me * 2u, r, 2) != KW_OK || memcmp(w, r, sizeof w) != 0)
            (void)__atomic_add_fetch(&wrong, 1u, __ATOMIC_RELAXED);
        kw_thread_yield();
    }
    kw_sem_give(&done);
}
static void test_threads(void)
{
    uint32_t i;

    for (i = 0; i < 6u; i++)
        spawn("block", worker, (void *)(uintptr_t)i, 10, KW_AFFINITY_ANY);
    wait_done(6);
    CHECK(wrong == 0);
}

static void test_loadable(void)
{
    static const struct kw_block_ops part = { 0 };
    static struct kw_block_ops two;
    static struct kw_driver drv;
    struct tblk_data *d = LATE->data;

    CHECK(kw_block_read(LATE, 0, buf, 1) == KW_ENODEV && kw_block_write(LATE, 0, buf, 1) == KW_ENODEV);     /* no driver yet
         * 아직 드라이버가 없다. */
    CHECK(kw_block_geometry(LATE, &g) == KW_ENODEV && kw_block_sync(LATE) == KW_ENODEV);
    drv = kw_drv_tblk;
    drv.api = &part;
    CHECK(kw_block_driver_register(&drv, KW_DT_COMPAT_TBLK) == KW_EINVAL);
    two = *(const struct kw_block_ops *)kw_drv_tblk.api;
    two.geometry = NULL;                                    /* the third one is mandatory, too / 세 번째 연산도 필수다. */
    drv.api = &two;
    CHECK(kw_block_driver_register(&drv, KW_DT_COMPAT_TBLK) == KW_EINVAL);
    CHECK(kw_block_driver_register(&kw_drv_tblk, KW_DT_COMPAT_TBLK) == KW_OK && kw_dev_get(LATE) == KW_OK);
    CHECK(kw_block_read(LATE, 3, back, 2) == KW_OK && count_of(back, B, 3) == B && count_of(back + B, B, 4) == B);
    d->sync_result = KW_EIO;
    CHECK(kw_block_sync(LATE) == KW_EIO && d->syncs == 1 && d->reads == 1);
    CHECK(kw_driver_unregister(&kw_drv_tblk) == KW_EBUSY);
    kw_dev_put(LATE);
    CHECK(kw_driver_unregister(&kw_drv_tblk) == KW_OK && kw_block_read(LATE, 0, buf, 1) == KW_ENODEV);
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_before_probe)
    KW_TEST(test_contents)
    KW_TEST(test_bounds)
    KW_TEST(test_suspend)
    KW_TEST(test_threads)
    KW_TEST(test_loadable)
KW_TESTS_END

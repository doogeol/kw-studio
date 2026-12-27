/* The core of class mmc on the stand-in of the kernel: the class part of a host, its lock in every context, and the calls that go
 * through the door into the table. Which commands the door lets through is tested in test_mmc_door.c.
 * 커널 대역에서 mmc 클래스 코어를 시험한다. 호스트의 클래스 부분, 모든 실행 문맥에서의 잠금, 진입점을 거쳐 표로 가는 호출을
 * 확인한다. 통과시키는 명령의 종류는 test_mmc_door.c에서 시험한다. */
#include <stdio.h>
#include <string.h>
#include "devicetree_generated.h"
#include <kw/emmc.h>
#include <kw/guard.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "kw_test.h"
#include "mmc_door.h"
#include "mmctest.h"

int kw_test_checks, kw_test_failures;

void kw_test_fail(const char *file, int line, const char *condition)
{
    kw_test_failures++;
    printf("  FAIL %s:%d: %s\n", file, line, condition);
}

#define HOST (&kw_dev_host0)
static struct mmctest_data *d;             /* of host0 / host0의 값 */
static struct kw_device late;              /* made at run time / 실행 중에 만들었다. */
static struct kw_mmc_ops without;

static void start(void)
{
    kw_sim_bus_reset();
    kw_stub_reset();
    d = HOST->data;
    memset(HOST->state, 0, sizeof *HOST->state);
    memset(d, 0, sizeof *d);
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(HOST));
}

/* Leaves nothing at its start value but the locks.
 * 잠금 외에는 초기값으로 남겨 두지 않는다. */
static void dirty(struct kw_mmc_host *h)
{
    memset(&h->wait, 0xFF, sizeof h->wait);
    memset(&h->card, 0xFF, sizeof h->card);
    h->f_max = h->actual_hz = 1;
    h->max_blocks = 256;
    h->caps = KW_MMC_CAP_8BIT;
}

static int fresh(const struct kw_mmc_host *h)
{
    static const struct kw_emmc_card none;

    return memcmp(&h->card, &none, sizeof none) == 0 && h->card.state == KW_EMMC_ST_NONE && h->wait.waiter == NULL &&
           h->wait.done == 0u && h->f_max == 0u && h->actual_hz == 0u && h->max_blocks == 0u && h->caps == 0u;
}

static void test_class_part(void)
{
    struct kw_mmc_host *h;

    start();
    h = &d->host;
    CHECK((void *)h == HOST->data && fresh(h) && h->lock.owner == NULL);
    dirty(h);
    kw_mmc_host_init(HOST);
    CHECK(fresh(h) && h->lock.owner == NULL && kw_sim_violations == 0u);
}

#if KW_CFG_MMC_DMA
/* A controller whose DMA did not confirm a stop.
 * DMA가 정지를 확인하지 않은 컨트롤러 */
static uint32_t fatals;
static int fatal_code;
void kw_fatal_hook(int code, kw_thread_t *thread)
{
    fatals++;
    fatal_code = thread == NULL ? code : -1;
}

static void test_stuck_mark(void)
{
    static const struct { int fenced; uint32_t flags; uint8_t stuck; uint32_t fatals; } t[] = {
        { 1, KW_MMC_DATA_READ, KW_MMC_STUCK_FENCED, 0 }, { 1, KW_MMC_DATA_WRITE, KW_MMC_STUCK_FENCED, 0 },
        { 0, KW_MMC_DATA_WRITE, KW_MMC_STUCK_LOOSE, 0 }, { 0, KW_MMC_RSP_R1 | KW_MMC_DATA_READ, KW_MMC_STUCK_LOOSE, 1 },
    };
    uint32_t i;

    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        start();
        CHECK(d->host.stuck == 0u);
        fatals = 0;
        fatal_code = 0;
        kw_mmc_host_stuck(HOST, t[i].fenced, t[i].flags);
        CHECK(d->host.stuck == t[i].stuck && fatals == t[i].fatals && fatal_code == (t[i].fatals != 0u ? 7 : 0));
        dirty(&d->host);
        kw_mmc_host_init(HOST);                 /* a new probe does not make the controller better
                                                 * 다시 probe해도 컨트롤러가 나아지지 않는다. */
        CHECK(fresh(&d->host) && d->host.stuck == t[i].stuck);
    }
}
#endif

static void test_lock_contexts(void)
{
    static kw_spinlock_t other;
    uint32_t key;
    int r;

    /* Before the scheduler runs: refused, although nobody has the lock.
     * 스케줄러 실행 전에는 아무도 잠금을 잡지 않았어도 거부한다. */
    start();
    kw_stub_reset();
    r = kw_mmc_host_lock(HOST);
    CHECK(r == KW_EISR && d->host.lock.owner == NULL);
    kw_stub_start();
    r = kw_mmc_host_lock(HOST);
    CHECK(r == KW_OK && d->host.lock.owner != NULL);
    kw_mmc_host_unlock(HOST);

    key = kw_irq_lock();
    r = kw_mmc_host_lock(HOST);
    kw_irq_unlock(key);
    CHECK(r == KW_EISR && d->host.lock.owner == NULL);
    key = kw_spin_lock(&other);
    r = kw_mmc_host_lock(HOST);
    kw_spin_unlock(&other, key);
    CHECK(r == KW_EISR && d->host.lock.owner == NULL);
    CHECK(kw_sim_violations == 0u);
}

static void test_table(void)
{
    struct kw_mmc_req req = { .opcode = 13, .flags = KW_MMC_RSP_R1 };
    const struct kw_mmc_ios ios = { .clock_hz = 400000, .bus_width = 1, .power = KW_MMC_POWER_ON };

    start();
    d->result = KW_EIO;
    CHECK(door_request(HOST, &req) == KW_EIO && d->requests == 1u && d->req == &req);
    CHECK(door_set_ios(HOST, &ios) == KW_EIO && d->ios_calls == 1u && d->ios == &ios);
    CHECK(door_hw_reset(HOST) == KW_EIO && d->resets == 1u);
    d->result = 1;
    CHECK(door_busy(HOST) == 1 && d->busy_asked == 1u);
    CHECK(d->requests == 1u && d->ios_calls == 1u && d->resets == 1u);
    CHECK(kw_dev_find("mmc0") == HOST && kw_dev_find_class("mmc0", KW_CLASS_MMC) == HOST);
    /* A driver without the optional operation.
     * 선택 연산이 없는 드라이버 */
    late = *HOST;
    without = *(const struct kw_mmc_ops *)HOST->api;
    without.hw_reset = NULL;
    late.api = &without;
    CHECK(door_hw_reset(&late) == KW_ENOTSUP && d->resets == 1u && door_request(&late, &req) == 1 && d->requests == 2u);
    kw_mmc_test_host = NULL;
}

/* Who is not the owner of the lock, and what is no eMMC host.
 * 잠금 소유자가 아닌 호출자와 eMMC 호스트가 아닌 장치 */
static void test_owner(void)
{
    struct kw_mmc_req req = { .opcode = 13, .flags = KW_MMC_RSP_R1, .resp = { 7 } };
    const struct kw_mmc_ios ios = { .clock_hz = 400000, .bus_width = 1, .power = KW_MMC_POWER_ON };
    struct kw_guard_trip t;

    start();
    CHECK(kw_mmc_owner_request(HOST, &req) == KW_EPERM && req.err == KW_MMC_ERR_HOST && req.resp[0] == 0u);
    CHECK(kw_mmc_owner_set_ios(HOST, &ios) == KW_EPERM && kw_mmc_owner_hw_reset(HOST) == KW_EPERM);
    CHECK(kw_mmc_host_lock(HOST) == KW_OK);
    late = *HOST;                               /* it has the lock, and no row of the generated table
                                                 * 잠금은 잡고 있지만 생성된 표에는 행이 없다. */
    CHECK(kw_mmc_owner_request(&late, &req) == KW_EPERM && kw_mmc_owner_set_ios(&late, &ios) == KW_EPERM);
    CHECK(kw_mmc_owner_hw_reset(&late) == KW_EPERM && kw_mmc_owner_request(NULL, &req) == KW_EPERM);
    kw_guard_get(&t);
    CHECK(d->requests == 0u && d->ios_calls == 0u && d->resets == 0u && t.trips == 0u);
    CHECK(kw_mmc_owner_request(HOST, &req) == KW_OK && d->requests == 1u);
    kw_mmc_host_unlock(HOST);
    CHECK(kw_sim_violations == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_class_part)
#if KW_CFG_MMC_DMA
    KW_TEST(test_stuck_mark)
#endif
    KW_TEST(test_lock_contexts)
    KW_TEST(test_table)
    KW_TEST(test_owner)
KW_TESTS_END

int main(void)
{
    unsigned i;

    for (i = 0; i < kw_ntests; i++) {
        kw_tests[i].fn();
        if (kw_sim_violations != 0u)
            printf("%s: %s\n", kw_tests[i].name, kw_sim_last_violation());
    }
    printf("1 cores, %d checks, %d failures\n", kw_test_checks, kw_test_failures);
    return kw_test_failures != 0;
}

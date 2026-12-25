/* The core of class mmc on the stand-in of the kernel: the class part of a host, its lock in every context, the calls that
 * jump into the table, and a host driver that arrives at run time. The protocol of the eMMC is not tested here. */
#include <stdio.h>
#include <string.h>
#include "devicetree_generated.h"
#include <kw/dtcfg/mmcmod.h>
#include <kw/emmc.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "kw_test.h"
#include "mmctest.h"

int kw_test_checks, kw_test_failures;

void kw_test_fail(const char *file, int line, const char *condition)
{
    kw_test_failures++;
    printf("  FAIL %s:%d: %s\n", file, line, condition);
}

#define HOST (&kw_dev_host0)
#define LATE (&kw_dev_host1)
static struct mmctest_data *d;             /* of host0 */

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

/* Leaves nothing at its start value but the locks. */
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
/* A controller whose DMA did not confirm a stop. */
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
        kw_mmc_host_init(HOST);                 /* a new probe does not make the controller better */
        CHECK(fresh(&d->host) && d->host.stuck == t[i].stuck);
    }
}
#endif

static void test_lock_contexts(void)
{
    static kw_spinlock_t other;
    uint32_t key;
    int r;

    /* Before the scheduler runs: refused, although nobody has the lock. */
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
    CHECK(kw_mmc_request(HOST, &req) == KW_EIO && d->requests == 1u && d->req == &req);
    CHECK(kw_mmc_set_ios(HOST, &ios) == KW_EIO && d->ios_calls == 1u && d->ios == &ios);
    CHECK(kw_mmc_hw_reset(HOST) == KW_EIO && d->resets == 1u);
    d->result = 1;
    CHECK(kw_mmc_card_busy(HOST) == 1 && d->busy_asked == 1u);
    CHECK(d->requests == 1u && d->ios_calls == 1u && d->resets == 1u);
    CHECK(kw_dev_find("mmc0") == HOST && kw_dev_find_class("mmc0", KW_CLASS_MMC) == HOST);
}

/* ---- a driver that arrives at run time ----------------------------------------------------------------------- */
static struct kw_mmc_req *late_req;
static int late_request(const struct kw_device *dev, struct kw_mmc_req *req) { (void)dev; late_req = req; return KW_OK; }
static int late_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios) { (void)dev; (void)ios; return KW_OK; }
static int late_busy(const struct kw_device *dev) { (void)dev; return 0; }
static int late_probe(const struct kw_device *dev) { kw_mmc_host_init(dev); return KW_OK; }
static void late_remove(const struct kw_device *dev) { (void)dev; }
static const struct kw_mmc_ops late_api = { .request = late_request, .set_ios = late_set_ios, .card_busy = late_busy };
static const struct kw_mmc_ops half_api = { .request = late_request, .set_ios = late_set_ios };
static const struct kw_driver late = { .probe = late_probe, .remove = late_remove, .api = &late_api };
static const struct kw_driver half = { .probe = late_probe, .remove = late_remove, .api = &half_api };

static void test_loadable_host(void)
{
    struct kw_mmc_req req = { .opcode = 0 };
    struct kw_mmc_host *h = LATE->data;

    start();
    CHECK(sizeof(struct kw_mmc_host) <= KW_DT_DATA_WORDS_MMCMOD * sizeof(uintptr_t));
    CHECK(kw_mmc_request(LATE, &req) == KW_ENODEV && kw_mmc_set_ios(LATE, NULL) == KW_ENODEV);
    CHECK(kw_mmc_driver_register(&half, KW_DT_COMPAT_MMCMOD) == KW_EINVAL);         /* card_busy is mandatory */
    CHECK(kw_mmc_driver_register(&late, KW_DT_COMPAT_MMCMOD) == KW_OK);
    CHECK(kw_mmc_request(LATE, &req) == KW_OK && late_req == &req && kw_mmc_hw_reset(LATE) == KW_ENOTSUP);
    /* The probe of the next driver while a thread still has the lock of the class: it keeps it. */
    CHECK(kw_mmc_host_lock(LATE) == KW_OK && h->lock.owner != NULL);
    dirty(h);
    kw_mmc_host_init(LATE);
    CHECK(fresh(h) && h->lock.owner != NULL);
    kw_mmc_host_unlock(LATE);
    CHECK(h->lock.owner == NULL);
    CHECK(kw_driver_unregister(&late) == KW_OK && kw_mmc_request(LATE, &req) == KW_ENODEV);
#if KW_CFG_MMC_DMA
    /* The mark of a controller that may still master the bus is there for the next driver, too. */
    CHECK(kw_mmc_driver_register(&late, KW_DT_COMPAT_MMCMOD) == KW_OK && h->stuck == 0u);
    kw_mmc_host_stuck(LATE, 1, KW_MMC_DATA_READ);
    CHECK(kw_driver_unregister(&late) == KW_OK && kw_mmc_driver_register(&late, KW_DT_COMPAT_MMCMOD) == KW_OK);
    CHECK(h->stuck == KW_MMC_STUCK_FENCED && h->f_max == 0u && kw_driver_unregister(&late) == KW_OK);
    h->stuck = 0;
#endif
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_class_part)
#if KW_CFG_MMC_DMA
    KW_TEST(test_stuck_mark)
#endif
    KW_TEST(test_lock_contexts)
    KW_TEST(test_table)
    KW_TEST(test_loadable_host)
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

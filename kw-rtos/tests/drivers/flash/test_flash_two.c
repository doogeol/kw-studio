/* Host test on the REAL kernel: several flash chips of different makers, two on one bus and others on controllers of their own,
 * and a slow device beside them. An erase keeps its chip busy, but nobody else; it may be the thread of the erase that is
 * killed, and somebody else who sees the end. With spi_dma.overlay.dts also long reads by DMA at the same time.
 *
 * One thread on the interrupt core is the hardware: it lets the time of the bus go on. An erase that is held ends only when
 * the test says so, so nothing here depends on how fast the threads are. */
#include <sched.h>
#include "kw_test_pool.h"
#include <kw/guard.h>
#include "devicetree_generated.h"
#include "flash/spi_nor.h"
#include <kw/drivers/flash.h>
#include <kw/drivers/spi.h>
#include "kw_sim_bus.h"
#include "nor_chip_model.h"
#include "spi_world.h"

_Static_assert(NCORES > 1 && KW_CFG_IRQ_CORE == 0, "the interrupt core and another one");
#define LAST KW_CORE(NCORES - 1)

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware */

static int  get(const int *p)  { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static void set(int *p, int v) { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }

/* ---- the hardware -------------------------------------------------------------------------------------- */
enum { WINBOND, PUYA, MACRONIX, GIGA, CHIPS };
static struct nor_chip hw[CHIPS];
static uint8_t array[CHIPS][1 << 23];
static const struct { const char *part; uint32_t bus, cs; const struct kw_device *dev; } fitted[CHIPS] = {
    { "W25Q32JV", 0, 0, &kw_dev_nor0 }, { "PY25Q32HB", 0, 1, &kw_dev_nor1 },            /* one bus */
    { "MX25L3233F", 1, 0, &kw_dev_nor2 }, { "GD25Q64H", 3, 0, &kw_dev_nor3 },
};
static struct spi_slave slow_dev;
static uint32_t slow_clocks;
static void slow_select(struct spi_slave *s, int on, uint32_t mode, uint32_t hz) { (void)s; (void)on; (void)mode; (void)hz; }
static uint32_t slow_clock(struct spi_slave *s, uint32_t out, uint32_t driven)
{
    (void)s; (void)out; (void)driven;
    return ++slow_clocks & 1u ? 0xFu : 0xDu;                /* AAh all the time */
}

static int hw_stop;
static void hardware(void *arg)
{
    (void)arg;
    while (!get(&hw_stop)) {
        kw_sim_time_advance(5u);
        (void)sched_yield();                                /* of the host: the other cores want the bus, too */
        kw_thread_yield();
    }
    (void)kw_sem_give(&done);
}

static void times(uint32_t chip, uint32_t us)
{
    hw[chip].t_64k = us;
    hw[chip].t_4k = us / 2u;
}
#define HELD 0x7FFFFFFFu                                    /* an erase that does not end by itself */
static void end_now(void *arg) { ((struct nor_chip *)arg)->busy_until = 0; }
static void release(uint32_t chip) { kw_sim_bus_call(end_now, &hw[chip]); }

void kw_test_boot(void)
{
    uint32_t i;

    kw_guard_all_open = 1;                      /* boot slots are closed for writing: tests/subsys/storage/test_storage_guard.c */
    kw_sim_bus_reset();
    spi_world_map(&kw_sim_host_env);
    for (i = 0; i < CHIPS; i++) {
        const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find(fitted[i].part) }, .link = { array[i] } };

        nor_chip_init(&hw[i], &kw_sim_host_env, &cfg);
        times(i, 2000u);
        hw[i].t_w = 100u;
        spi_world_attach(fitted[i].bus, fitted[i].cs, &hw[i].pins);
    }
    slow_dev = (struct spi_slave){ slow_select, slow_clock };
    spi_world_attach(0, 2, &slow_dev);
    CHECK(kw_dev_init(0) == 0);
}

static struct spi_nor_data *data(uint32_t chip) { return fitted[chip].dev->data; }
static void sleep_until(const int *p, int n)
{
    uint32_t left = 20000;

    while (get(p) < n && left-- != 0u)
        (void)kw_thread_sleep(1);
    CHECK(get(p) >= n);
}
#define CLEAN() CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == SPI_WORLD_MAPPED && hw[0].violations + hw[1].violations + hw[2].violations + hw[3].violations == 0u)

static void test_probe(void)
{
    struct kw_flash_info fi;
    uint32_t i;

    spawn("hardware", hardware, NULL, 14, KW_CORE(0));
    CHECK(kw_dev_init(1) == 0);
    for (i = 0; i < CHIPS; i++)
        CHECK(kw_flash_info(fitted[i].dev, &fi) == KW_OK && fi.part == hw[i].p->kw_part && fi.size == hw[i].size && memcmp(fi.id, hw[i].p->id, 3) == 0);
    CHECK(kw_flash_protection(&kw_dev_nor3, &(struct kw_flash_prot){ .ask = { 0u, 1u } }) == KW_OK);
    CLEAN();
}

/* ---- threads ---------------------------------------------------------------------------------------------- */
struct work {
    uint32_t chip, off, len;
    int result, running, ended;
    uint8_t *buf;
};
static void eraser(void *arg)
{
    struct work *w = arg;
    int r;

    set(&w->running, 1);
    r = kw_flash_erase(fitted[w->chip].dev, w->off, w->len);
    set(&w->result, r);
    set(&w->ended, 1);
    kw_sem_give(&done);
}
static void reader(void *arg)
{
    struct work *w = arg;
    int r;

    set(&w->running, 1);
    r = kw_flash_read(fitted[w->chip].dev, w->off, w->buf, w->len);
    set(&w->result, r);
    set(&w->ended, 1);
    kw_sem_give(&done);
}
/* Starts an erase and returns when the chip works on it and its thread has left the bus. */
static void begin(struct work *w, uint32_t chip, uint32_t off, uint32_t len)
{
    uint32_t left = 20000;

    *w = (struct work){ .chip = chip, .off = off, .len = len, .result = 1 };
    memset(array[chip] + off, 0x55, len);
    times(chip, HELD);
    spawn("eraser", eraser, w, 8, LAST);
    while (!nor_chip_busy(&hw[chip]) && left-- != 0u)
        (void)kw_thread_sleep(1);
    CHECK(nor_chip_busy(&hw[chip]));
}
/* The end of what begin() has started. The state byte has neither NOR_ST_BUSY (2) nor NOR_ST_ERASE (8) afterwards. */
static void finish(struct work *w, int want)
{
    uint32_t left = 20000;

    times(w->chip, 2000u);
    while (!get(&w->ended) && left-- != 0u) {
        release(w->chip);
        (void)kw_thread_sleep(1);
    }
    wait_done(1);
    CHECK(get(&w->result) == want);
    CHECK(want != KW_OK || (array[w->chip][w->off] == 0xFFu && array[w->chip][w->off + w->len - 1u] == 0xFFu));
    CHECK(data(w->chip)->begun == data(w->chip)->ended && (data(w->chip)->state & 0x0Au) == 0u);
}

/* ---- an erase and the rest of the board ---------------------------------------------------------------------- */
static void use(uint32_t chip, uint32_t how)                /* read, erase, program, protect */
{
    const struct kw_device *dev = fitted[chip].dev;
    struct kw_flash_range r = { 0u, 0u };
    uint8_t w[300], b[300];
    uint32_t i;

    for (i = 0; i < sizeof w; i++)
        w[i] = (uint8_t)(i * 3u + how + chip);
    CHECK(kw_flash_protect(dev, &r, how) == KW_OK);
    CHECK(kw_flash_erase(dev, 0x40000u, 4096u) == KW_OK && kw_flash_write(dev, 0x40010u, w, sizeof w) == KW_OK);
    CHECK(kw_flash_read(dev, 0x40010u, b, sizeof b) == KW_OK && memcmp(w, b, sizeof b) == 0);
    r.len = hw[chip].size;
    CHECK(kw_flash_protect(dev, &r, how) == KW_OK && kw_flash_write(dev, 0x40000u, w, 1u) == KW_EPROT);
    r.len = 0u;
    CHECK(kw_flash_protect(dev, &r, how) == KW_OK);
}
static void use_slow_device(void)
{
    const struct kw_spi_config cfg = { 1000000u, KW_SPI_MODE_0, 8u, 2u, 0u };
    uint8_t b[20] = { 0 };
    const struct kw_spi_buf buf = { NULL, b, sizeof b };

    CHECK(kw_spi_transfer(&kw_dev_spi0, &cfg, &buf, 1u) == KW_OK && (b[0] == 0xAAu || b[0] == 0x55u) && b[19] == b[0]);
}

static void test_others_go_on(void)
{
    static const uint8_t pairs[4][2] = { { WINBOND, PUYA }, { PUYA, WINBOND }, { WINBOND, GIGA }, { GIGA, WINBOND } };
    static struct work w;
    uint32_t i, k;

    for (i = 0; i < 4u; i++) {
        uint32_t at_work = pairs[i][0], free_chip = pairs[i][1];

        if (at_work == GIGA)
            CHECK(kw_flash_protect(&kw_dev_nor3, &(struct kw_flash_range){ 0u, 0u }, KW_FLASH_PROT_VOLATILE) == KW_OK);
        begin(&w, at_work, 0x100000u, 0x10000u);
        for (k = 0; k < 3u; k++) {
            use(free_chip, KW_FLASH_PROT_STORED);
            use_slow_device();
        }
        CHECK(kw_flash_uid(&kw_dev_nor2, (uint8_t[16]){ 0 }, 16u) == KW_ENOTSUP);               /* a third controller */
        CHECK(nor_chip_busy(&hw[at_work]) && !get(&w.ended));                                    /* the same erase all the time */
        finish(&w, KW_OK);
        CLEAN();
    }
}

/* While one chip is erased, two threads on two cores use the other one at the same time, each its own sectors, with buffers on
 * and off the grid of DMA, and a third one reads a chip on another controller. One more waits for the chip that is erased. */
#define USER_LEN 5000u
struct user { uint32_t chip, off, rounds; int bad, ended; uint8_t w[USER_LEN + 8u], b[USER_LEN + 8u]; };
static void user(void *arg)
{
    struct user *u = arg;
    const struct kw_device *dev = fitted[u->chip].dev;
    uint32_t k, i, at;

    for (k = 0; k < u->rounds; k++) {
        at = (k + u->off / 0x10000u) % 8u;                  /* 0 and 4: DMA can take them */
        for (i = 0; i < USER_LEN; i++)
            u->w[at + i] = (uint8_t)(i * 5u + (i >> 8) + k * 31u + u->off / 0x10000u);
        memset(u->b, 0, sizeof u->b);
        u->bad += kw_flash_erase(dev, u->off, 0x2000u) != KW_OK;
        u->bad += kw_flash_read(dev, u->off, u->b + at, USER_LEN) != KW_OK || u->b[at] != 0xFFu || u->b[at + USER_LEN - 1u] != 0xFFu;
        u->bad += kw_flash_write(dev, u->off + 3u, u->w + at, USER_LEN) != KW_OK;
        u->bad += kw_flash_read(dev, u->off + 3u, u->b + at, USER_LEN) != KW_OK || memcmp(u->b + at, u->w + at, USER_LEN) != 0;
    }
    set(&u->ended, 1);
    kw_sem_give(&done);
}
static void test_two_users(void)
{
    static struct user u[3];
    static struct work e, r;
    static uint8_t b[64];
    uint32_t i, k;

    for (k = 0; k < 2u; k++) {
        const uint32_t at_work = k == 0u ? PUYA : WINBOND;

        CHECK(kw_flash_protect(fitted[1u - at_work].dev, &(struct kw_flash_range){ 0u, 0u }, KW_FLASH_PROT_VOLATILE) == KW_OK);
        for (i = 0; i < sizeof b; i++)
            array[at_work][0x2000u + i] = (uint8_t)(i + 1u);
        begin(&e, at_work, 0x100000u, 0x10000u);
        r = (struct work){ .chip = at_work, .off = 0x2000u, .len = sizeof b, .buf = b, .result = 1 };
        spawn("reader", reader, &r, 9, KW_AFFINITY_ANY);
        for (i = 0; i < 3u; i++) {
            u[i] = (struct user){ .chip = i == 2u ? GIGA : 1u - at_work, .off = 0x200000u + 0x10000u * i, .rounds = 6u };
            spawn("user", user, &u[i], (uint8_t)(8u + i), i == 0u ? KW_CORE(0) : LAST);
        }
        wait_done(3);
        for (i = 0; i < 3u; i++)
            CHECK(u[i].bad == 0 && get(&u[i].ended) == 1);
        CHECK(nor_chip_busy(&hw[at_work]) && !get(&e.ended) && !get(&r.ended));      /* nobody has waited for that erase */
        finish(&e, KW_OK);
        wait_done(1);                                       /* the reader, too */
        CHECK(get(&r.result) == KW_OK && memcmp(b, &array[at_work][0x2000], sizeof b) == 0);
        CLEAN();
    }
}

/* Another thread that wants the same chip waits, without the bus, and comes before the next piece. */
static void test_same_chip(void)
{
    static uint8_t b[64];
    static struct work e, r;
    uint32_t left = 20000, i;

    for (i = 0; i < sizeof b; i++)
        array[WINBOND][0x2000u + i] = (uint8_t)(i + 1u);
    begin(&e, WINBOND, 0x100000u, 24u * 0x10000u);
    r = (struct work){ .chip = WINBOND, .off = 0x2000u, .len = sizeof b, .buf = b, .result = 1 };
    spawn("reader", reader, &r, 9, KW_AFFINITY_ANY);
    sleep_until(&r.running, 1);
    (void)kw_thread_sleep(10);
    CHECK(!get(&r.ended));
    use(PUYA, KW_FLASH_PROT_STORED);
    while (!get(&r.ended) && left-- != 0u) {
        release(WINBOND);                                   /* one piece after the other, each as long as it takes to look */
        (void)kw_thread_sleep(5);
    }
    CHECK(get(&r.result) == KW_OK && memcmp(b, &array[WINBOND][0x2000], sizeof b) == 0 && !get(&e.ended));
    wait_done(1);
    finish(&e, KW_OK);
    CLEAN();
}

/* The thread of the erase is killed. It holds no lock; the next user of the chip sees the end. */
static void test_killed(void)
{
    static uint8_t b[16];
    static struct work e, r;
    uint32_t n;
    kw_thread_t *t;

    for (n = 0; n < 3u; n++) {
        begin(&e, WINBOND, 0x200000u, 4u * 0x10000u);
        t = &threads[nthreads - 1u];
        CHECK(kw_spi_lock(&kw_dev_spi0) == KW_OK);          /* so it sleeps, or it waits for the bus */
        CHECK(kw_thread_abort(t) == KW_OK);
        kw_spi_unlock(&kw_dev_spi0);
        use(PUYA, KW_FLASH_PROT_STORED);
        use_slow_device();
        CHECK(data(WINBOND)->begun != data(WINBOND)->ended && nor_chip_busy(&hw[WINBOND]));
        times(WINBOND, 2000u);
        if (n == 0u) {                                      /* a reader waits for the end */
            r = (struct work){ .chip = WINBOND, .off = 0x2000u, .len = sizeof b, .buf = b, .result = 1 };
            spawn("reader", reader, &r, 9, KW_AFFINITY_ANY);
            (void)kw_thread_sleep(10);
            CHECK(!get(&r.ended));
            release(WINBOND);
            wait_done(1);
            CHECK(get(&r.result) == KW_OK && b[0] == 1u);
        } else if (n == 1u) {                               /* or a writer, */
            release(WINBOND);
            use(WINBOND, KW_FLASH_PROT_VOLATILE);
        } else {                                            /* or the system goes to sleep */
            release(WINBOND);
            CHECK(kw_pm_suspend() == KW_OK && !nor_chip_busy(&hw[WINBOND]) && kw_pm_resume() == 0);
        }
        CHECK(data(WINBOND)->begun == data(WINBOND)->ended && array[WINBOND][0x20FFFF] == 0xFFu && array[WINBOND][0x210000] == 0x55u);
        CLEAN();
    }
}

static int suspended;
static void suspender(void *arg)
{
    (void)arg;
    CHECK(kw_pm_suspend() == KW_OK);
    set(&suspended, nor_chip_busy(&hw[WINBOND]) ? 2 : 1);
    kw_sem_give(&done);
}
static void test_suspend(void)
{
    static struct work e;

    begin(&e, WINBOND, 0x200000u, 4u * 0x10000u);
    spawn("suspender", suspender, NULL, 9, KW_AFFINITY_ANY);
    (void)kw_thread_sleep(20);
    CHECK(get(&suspended) == 0 && nor_chip_busy(&hw[WINBOND]));
    release(WINBOND);
    wait_done(2);                                           /* the suspend, and the erase, which finds no device */
    CHECK(get(&suspended) == 1 && get(&e.result) == KW_ENODEV && array[WINBOND][0x210000] == 0x55u);
    CHECK(kw_pm_resume() == 0 && data(WINBOND)->begun == data(WINBOND)->ended);
    times(WINBOND, 2000u);
    use(WINBOND, KW_FLASH_PROT_VOLATILE);
    CLEAN();
}

/* Whoever sees the end, the thread that has begun the erase gets its result. */
static void test_failure(void)
{
    static struct work a, b;
    uint32_t i, first_failed;

    for (i = 0; i < 12u; i++) {
        times(PUYA, 200u + 400u * (i % 4u));
        hw[PUYA].fail_next = 1;                             /* the first of the two erases that comes to the chip */
        a = (struct work){ .chip = PUYA, .off = 0x100000u, .len = 0x10000u, .result = 1 };
        b = (struct work){ .chip = PUYA, .off = 0x110000u, .len = 0x10000u, .result = 1 };
        memset(array[PUYA] + 0x100000u, 0x55, 0x20000u);
        spawn("a", eraser, &a, 8, LAST);
        spawn("b", eraser, &b, 9, KW_AFFINITY_ANY);
        wait_done(2);
        first_failed = a.result == KW_EIO;
        CHECK(a.result == (first_failed ? KW_EIO : KW_OK) && b.result == (first_failed ? KW_OK : KW_EIO));
        CHECK((array[PUYA][0x100000] == 0x55u) == first_failed && (array[PUYA][0x110000] == 0x55u) == !first_failed);
    }
    times(PUYA, 2000u);
    CLEAN();
}

/* ---- long reads at the same time ------------------------------------------------------------------------------ */
#define LONG 70000u
static uint8_t bufs[4][LONG] __attribute__((aligned(32)));
static void fill(uint32_t chip)
{
    uint32_t i;

    for (i = 0; i < LONG; i++)
        array[chip][0x300000u + i] = (uint8_t)(i * 11u + (i >> 8) + chip);
}
static void test_reads(void)
{
    static const uint8_t from[4] = { WINBOND, PUYA, GIGA, MACRONIX };
    static struct work w[4];
    uint32_t i, k;

    for (i = 0; i < CHIPS; i++)
        fill(i);
    for (k = 0; k < 3u; k++) {
        for (i = 0; i < 4u; i++) {
            memset(bufs[i], 0, LONG);
            w[i] = (struct work){ .chip = from[i], .off = 0x300000u, .len = LONG, .buf = bufs[i], .result = 1 };
            spawn("reader", reader, &w[i], (uint8_t)(8u + i % 2u), i % 2u ? LAST : KW_AFFINITY_ANY);
        }
        use(k % 2u ? PUYA : WINBOND, KW_FLASH_PROT_STORED);
        wait_done(4);
        for (i = 0; i < 4u; i++)
            CHECK(w[i].result == KW_OK && memcmp(bufs[i], &array[from[i]][0x300000], LONG) == 0);
        CLEAN();
    }
}
/* The system goes to sleep in the middle of a read: the read ends first. */
static void test_suspend_read(void)
{
    static struct work w;
    uint32_t bytes = spi_hw[0].bytes, left = 200000;

    memset(bufs[0], 0, LONG);
    w = (struct work){ .chip = PUYA, .off = 0x300000u, .len = LONG, .buf = bufs[0], .result = 1 };
    spawn("reader", reader, &w, 8, LAST);
    while (spi_hw[0].bytes - bytes < 1000u && left-- != 0u)
        kw_thread_yield();
    CHECK(kw_pm_suspend() == KW_OK);
    wait_done(1);
    CHECK(w.result == KW_OK && memcmp(bufs[0], &array[PUYA][0x300000], LONG) == 0);
    CHECK(kw_flash_read(&kw_dev_nor1, 0u, bufs[0], 4u) == KW_ENODEV && kw_pm_resume() == 0);
    CHECK(kw_flash_read(&kw_dev_nor1, 0x300000u, bufs[0], LONG) == KW_OK && memcmp(bufs[0], &array[PUYA][0x300000], LONG) == 0);
    CLEAN();
}

/* A thread that uses a controller without a flash driver between them: nobody but the controller waits for its transfer when the
 * system goes to sleep. It reads the slow device, or a chip on another controller. */
static void talker(void *arg)
{
    static const struct kw_spi_config slow = { 10000000u, KW_SPI_MODE_0, 8u, 2u, 0u }, fast = { 25000000u, KW_SPI_MODE_0, 8u, 0u, 0u };
    struct work *w = arg;
    const struct kw_spi_buf buf = { NULL, w->buf, w->len };
    const struct kw_spi_mem_op op = { .opcode = 0x03u, .addr_len = 3u, .addr = 0x300000u, .data = w->buf, .len = w->len };
    int r;

    do {
        memset(w->buf, 0, w->len);
        if (w->chip == GIGA) {
            r = kw_spi_mem(&kw_dev_spi3, &fast, &op);
            w->off += r == KW_OK && memcmp(w->buf, &array[GIGA][0x300000], w->len) == 0;
        } else {
            r = kw_spi_transfer(&kw_dev_spi0, &slow, &buf, 1u);
            w->off += r == KW_OK && (w->buf[0] == 0xAAu || w->buf[0] == 0x55u) && w->buf[w->len - 1u] == w->buf[0];
        }
        set(&w->running, get(&w->running) + 1);
    } while (r == KW_OK);
    set(&w->result, r);
    kw_sem_give(&done);
}
static void test_suspend_transfer(void)
{
    static struct work w;
    uint32_t k;

    for (k = 0; k < 12u; k++) {
        w = (struct work){ .chip = k % 2u != 0u ? GIGA : WINBOND, .len = 3000u + 500u * k, .buf = bufs[0], .result = 1 };
        spawn("talker", talker, &w, 8, LAST);
        sleep_until(&w.running, 2);
        CHECK(kw_pm_suspend() == KW_OK);
        wait_done(1);                                       /* all of them were right but the one that was refused */
        CHECK(w.result == KW_ENODEV && w.off == (uint32_t)w.running - 1u);
        CHECK(kw_pm_resume() == 0);
        CLEAN();
    }
}

#if KW_DT_CLASS_DMA > 0
/* A request line of one controller stops: one transfer fails there and none on the others, and everything goes on. */
static void fault_of(uint32_t bus, uint32_t *served, uint32_t *stop_after)
{
    static const uint8_t from[4] = { WINBOND, PUYA, GIGA, MACRONIX };
    static struct work w[4];
    uint32_t i, k, bad = 0;

    CHECK(spi_world_dma(bus)->min == 128u);
    *served = 0;
    *stop_after = 5000u;
    for (k = 0; k < 2u; k++) {
        for (i = 0; i < 4u; i++) {
            w[i] = (struct work){ .chip = from[i], .off = 0x300000u, .len = LONG, .buf = bufs[i], .result = 1 };
            spawn("reader", reader, &w[i], (uint8_t)(8u + i % 2u), i % 2u ? LAST : KW_AFFINITY_ANY);
        }
        wait_done(4);
        for (i = 0; i < 4u; i++) {
            bad += w[i].result != KW_OK;
            CHECK(w[i].result == KW_OK || (w[i].result == KW_ETIMEOUT && fitted[from[i]].bus == bus && k == 0u));
            CHECK(w[i].result != KW_OK || memcmp(bufs[i], &array[from[i]][0x300000], LONG) == 0);
        }
    }
    CHECK(bad == 1u && spi_world_dma(bus)->min == UINT32_MAX && spi_world_dma(1)->min == 128u);
    CLEAN();
}
static void test_fault_of_one(void)
{
    CHECK(spi_world_count[SPI_DMA_RX_REG] > 12u * 65536u);              /* it was the DMA controller that has read */
    fault_of(0u, &spi_hw[0].served[0], &spi_hw[0].stop_after[0]);
    CHECK(spi_world_dma(3)->min == 128u);
    fault_of(3u, &spi_hw3.served[0], &spi_hw3.stop_after[0]);
}
#endif

static void test_end(void)
{
    set(&hw_stop, 1);
    wait_done(1);
}

KW_TESTS_BEGIN
    KW_TEST(test_probe)
    KW_TEST(test_others_go_on)
    KW_TEST(test_two_users)
    KW_TEST(test_same_chip)
    KW_TEST(test_killed)
    KW_TEST(test_suspend)
    KW_TEST(test_failure)
    KW_TEST(test_reads)
    KW_TEST(test_suspend_read)
    KW_TEST(test_suspend_transfer)
#if KW_DT_CLASS_DMA > 0
    KW_TEST(test_fault_of_one)
#endif
    KW_TEST(test_end)
KW_TESTS_END

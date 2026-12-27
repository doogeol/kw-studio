/* Sleeps, waits, register polling and FIFO helpers of drivers (drivers/core/kw_drv_wait.c) on the real kernel.
 *
 * The file under test is compiled into this one under other names, with a register file and a delay that belong to the
 * test: a delay costs no time here and is counted, so "at least" and "how often" can be checked exactly.
 * 실제 커널에서 드라이버의 수면, 대기, 레지스터 폴링과 FIFO 보조 함수(drivers/core/kw_drv_wait.c)를 시험한다. 테스트 대상
 * 파일의 이름들을 바꾸고 테스트 자체의 레지스터 집합과 지연 함수를 써서 이 파일에 컴파일해 넣는다. 여기서는 지연에 시간이 들지
 * 않고 횟수를 세므로 최소 시간과 호출 빈도를 정확히 검사할 수 있다. */
#include "../drv_test_names.h"
#include <kw/drv_os.h>
#include <kw/kw_atomic.h>

/* Two calls of the file under test go through the test: the barrier and the notification.
 * 대상 파일의 호출 두 개가 테스트를 거친다. 배리어와 알림이다. */
static void counted_barrier(void);
static int  checked_notify(kw_thread_t *t, uint32_t bits);
static inline void real_barrier(void) { kw_smp_mb(); }
#undef kw_smp_mb
#define kw_smp_mb()      counted_barrier()
#define kw_thread_notify checked_notify
#include "../../../drivers/core/kw_drv_wait.c"
#undef kw_thread_notify

#include <pthread.h>
#include "kw_test_pool.h"

/* ---- the device -------------------------------------------------------------------------------------
 * 장치 */
#define BASE        0x40000000u
#define R_START     0x00u           /* write n: operation n runs. 0: stop / n을 쓰면 작업 n을 실행한다. 0이면 멈춘다. */
#define R_STATUS    0x04u           /* bit 0: complete. Write 1 to clear / 비트 0은 완료 표시다. 1을 쓰면 지워진다. */
#define R_RESULT    0x08u           /* number of the last operation that completed / 마지막으로 완료한 작업의 번호 */
#define R_FIFO      0x0Cu           /* counts up when read, collects what is written / 읽을 때마다 증가하며 쓴 값을 모은다. */
#define R_COUNTDOWN 0x10u           /* reads 1 until it has been read `countdown` times / `countdown`번 읽을 때까지 1로 읽힌다. */

static pthread_mutex_t hw_lock = PTHREAD_MUTEX_INITIALIZER;     /* the device does one thing at a time
                                                                 * 장치는 한 번에 한 작업만 한다. */
static uint32_t running, status, result, fifo, countdown, last_addr, last_width, reads;
static uint32_t written[8], nwritten;
static uint32_t delays;             /* microseconds spent in t_busy_wait() / t_busy_wait()에서 보낸 시간(마이크로초) */

uint32_t t_bus_read(uintptr_t addr, uint32_t width)
{
    uint32_t v = 0;

    pthread_mutex_lock(&hw_lock);
    last_addr = (uint32_t)(addr - BASE);
    last_width = width;
    reads++;
    switch (addr - BASE) {
    case R_STATUS:    v = status; break;
    case R_RESULT:    v = result; break;
    case R_FIFO:      v = fifo; fifo += 0x01010101u; break;
    case R_COUNTDOWN: v = countdown != 0u ? 1u : 0u; if (countdown != 0u) countdown--; break;
    }
    pthread_mutex_unlock(&hw_lock);
    return v;
}

void t_bus_write(uintptr_t addr, uint32_t width, uint32_t value)
{
    pthread_mutex_lock(&hw_lock);
    last_width = width;
    switch (addr - BASE) {
    case R_START:  running = value; break;
    case R_STATUS: status &= ~value; break;
    case R_FIFO:   written[nwritten++ % 8u] = value; break;
    }
    pthread_mutex_unlock(&hw_lock);
}

void t_busy_wait(uint32_t us) { (void)__atomic_add_fetch(&delays, us, __ATOMIC_RELAXED); }

/* The operation in progress, if there is one, completes. Returns its number or 0.
 * 진행 중인 작업이 있으면 끝낸다. 해당 작업 번호 또는 0을 반환한다. */
static uint32_t hw_complete(void)
{
    uint32_t n;

    pthread_mutex_lock(&hw_lock);
    n = running;
    if (n != 0u) {
        result = n;
        status = 1;
        running = 0;
    }
    pthread_mutex_unlock(&hw_lock);
    return n;
}

/* ---- its driver -------------------------------------------------------------------------------------
 * 장치의 드라이버 */
struct t_data {
    struct kw_drv_wait wait;
    kw_drv_spin_t irq_lock;
    uint32_t looks;                 /* calls of the handler / 핸들러 호출 횟수 */
    uint32_t complete_at;           /* != 0: the operation completes at this look
                                     * 0이 아니면 이 순번의 확인에서 작업이 완료된다. */
};
static struct t_data data;
static uint32_t barriers;           /* made by the file under test / 테스트 대상 파일이 수행한다. */
static uint32_t early_wakes;        /* notifications of a waiting thread that would not have found the operation finished
                                     * 대기 중인 스레드가 작업 완료를 확인하지 못했을 시점에 받은 알림 수 */
static uint32_t open_looks;         /* calls of the handler by a polling thread with interrupts not masked
                                     * 인터럽트를 마스킹하지 않은 폴링 스레드의 핸들러 호출 횟수 */

static void counted_barrier(void)
{
    (void)__atomic_add_fetch(&barriers, 1u, __ATOMIC_RELAXED);
    real_barrier();
}

static int checked_notify(kw_thread_t *t, uint32_t bits)
{
    if (data.wait.done == 0u)
        (void)__atomic_add_fetch(&early_wakes, 1u, __ATOMIC_RELAXED);
    return kw_thread_notify(t, bits);
}

static struct kw_devstate state;
static const struct kw_device dev = { .data = &data, .state = &state };

static int t_isr(const struct kw_device *d)
{
    struct t_data *p = d->data;
    uint32_t key = kw_irq_lock(), st;

    if (!kw_is_in_isr() && KW_ARCH_KEY_UNMASKED(key))
        open_looks++;               /* the interrupt of the device could come in the middle
                                     * 장치의 인터럽트가 중간에 올 수 있다. */
    kw_irq_unlock(key);
    key = kw_drv_spin_lock(&p->irq_lock);
    if (++p->looks == p->complete_at)
        (void)hw_complete();
    st = kw_reg_read32(BASE + R_STATUS);
    if (st != 0u) {
        kw_reg_write32(BASE + R_STATUS, st);
        kw_drv_wake(&p->wait);
    }
    kw_drv_spin_unlock(&p->irq_lock, key);
    return st != 0u;
}

static int t_run(uint32_t n, uint32_t timeout_us)
{
    uint32_t key;
    int r;

    data.looks = 0;
    kw_drv_wait_prepare(&data.wait, &dev);
    kw_reg_write32(BASE + R_START, n);
    r = kw_drv_wait(&data.wait, &dev, t_isr, timeout_us);
    if (r != KW_OK) {
        key = kw_drv_spin_lock(&data.irq_lock);
        kw_reg_write32(BASE + R_START, 0u);
        kw_reg_write32(BASE + R_STATUS, 1u);
        kw_drv_spin_unlock(&data.irq_lock, key);
    }
    return r;
}

static void isr_entry(void *arg)
{
    (void)arg;
    (void)t_isr(&dev);
}

/* ---- kw_drv_can_block(), kw_drv_sleep() --------------------------------------------------------------
 * kw_drv_can_block()과 kw_drv_sleep() */
static int isr_can_block;

static void ask_in_isr(void *arg)
{
    (void)arg;
    isr_can_block = kw_drv_can_block();
}

static void test_can_block(void)
{
    kw_spinlock_t lock = { 0 };
    uint32_t key;

    CHECK(kw_drv_can_block() == 1);
    key = kw_irq_lock();
    CHECK(kw_drv_can_block() == 0);
    kw_irq_unlock(key);
    key = kw_spin_lock(&lock);
    CHECK(kw_drv_can_block() == 0);
    kw_spin_unlock(&lock, key);
    CHECK(kw_drv_can_block() == 1);         /* it has put the mask back as it was / 마스크를 원래대로 돌려놓았다. */
    isr_can_block = -1;
    kw_sim_isr(0, ask_in_isr, NULL);
    CHECK(isr_can_block == 0);
}

static void sleep_in_isr(void *arg)
{
    kw_drv_sleep(*(const uint32_t *)arg);
}

static void test_sleep(void)
{
    static const uint32_t us[] = { 0, 1, 999, 1000, 1001, 2500, 5000 };
    static const uint32_t least[] = { 0, 1, 1, 1, 2, 3, 5 };       /* whole ticks that must have passed
         * 반드시 경과해야 하는 온전한 틱 수 */
    kw_tick_t before;
    uint32_t i, key, long_one = 5000;

    delays = 0;
    for (i = 0; i < sizeof us / sizeof us[0]; i++) {
        before = kw_tick_get();
        kw_drv_sleep(us[i]);
        /* The first tick of the interval was running already and does not count.
         * 구간의 첫 틱은 이미 진행 중이었으므로 세지 않는다. */
        CHECK(kw_tick_get() - before >= (us[i] != 0u ? least[i] + 1u : 0u));
    }
    CHECK(delays == 0);                     /* the thread slept and did not spin / 스레드는 반복 대기하지 않고 잠들었다. */

    key = kw_irq_lock();
    kw_drv_sleep(1234);
    kw_irq_unlock(key);
    CHECK(delays == 1234);
    delays = 0;
    kw_sim_isr(0, sleep_in_isr, &long_one);
    CHECK(delays == 5000);
}

static kw_tick_t slept;

static void sleeper(void *arg)
{
    kw_tick_t before = kw_tick_get();

    (void)arg;
    kw_drv_sleep(30000);
    slept = kw_tick_get() - before;
    kw_sem_give(&done);
}

static void test_sleep_wakeup(void)
{
    kw_thread_t *t = spawn("sleeper", sleeper, NULL, 9, KW_AFFINITY_ANY);
    int i;

    for (i = 0; i < 10; i++) {
        kw_thread_sleep(1);
        (void)kw_thread_wakeup(t);          /* ends kw_thread_sleep() early, but not the sleep of the driver
                                             * kw_thread_sleep()은 일찍 끝나지만 드라이버의 수면은 계속된다. */
    }
    wait_done(1);
    CHECK(slept >= 31);
}

/* ---- kw_drv_wait(), polling ---------------------------------------------------------------------------
 * kw_drv_wait()의 폴링 */
static void test_wait_polled(void)
{
    state.flags = 0;                        /* lines off, as in probe() / probe() 때처럼 선이 꺼져 있다. */
    delays = 0;
    data.complete_at = 5;
    CHECK(t_run(1, 100) == KW_OK);
    CHECK(data.looks == 5 && delays == 4);  /* one look per microsecond / 마이크로초마다 한 번 확인한다. */

    delays = 0;
    data.complete_at = 11;
    CHECK(t_run(2, 10) == KW_OK);           /* at the last look, after the last delay / 마지막 지연 뒤의 마지막 확인에서 */
    CHECK(data.looks == 11 && delays == 10);

    delays = 0;
    data.complete_at = 0;
    CHECK(t_run(3, 10) == KW_ETIMEOUT);
    CHECK(data.looks == 11 && delays == 10);

    data.complete_at = 1;
    CHECK(t_run(4, 0) == KW_OK);            /* no time at all is still one look / 시간이 전혀 없어도 한 번은 확인한다. */
    data.complete_at = 0;
    CHECK(open_looks == 0);                 /* every look was made with interrupts masked
                                             * 모든 확인은 인터럽트를 마스킹한 상태로 했다. */
}

/* ---- kw_drv_wait(), blocking ---------------------------------------------------------------------------
 * kw_drv_wait()의 블로킹 대기 */
static kw_sem_t go;
static uint32_t dev_pause, dev_silent;

/* The device: some ticks after a start the operation completes and the interrupt arrives.
 * 장치는 시작 후 몇 틱이 지나면 작업을 완료하고 인터럽트를 보낸다. */
static void device_once(void *arg)
{
    (void)arg;
    kw_thread_sleep(dev_pause);
    if (hw_complete() != 0u && !dev_silent)
        kw_sim_isr(0, isr_entry, NULL);
    kw_sem_give(&done);
}

static void test_wait_blocked(void)
{
    kw_tick_t before;
    uint32_t missed = kw_drv_irq_missed;

    state.flags = KW_DEV_F_IRQ;
    delays = 0;
    dev_pause = 3;
    spawn("device", device_once, NULL, 9, KW_AFFINITY_ANY);
    CHECK(t_run(1, 10000000) == KW_OK);
    CHECK(data.wait.waiter == NULL);
    CHECK(data.looks == 1);                 /* the handler ran once, as an interrupt / 핸들러가 인터럽트로 한 번 실행되었다. */
    CHECK(kw_reg_read32(BASE + R_RESULT) == 1);
    wait_done(1);

    before = kw_tick_get();
    CHECK(t_run(2, 4500) == KW_ETIMEOUT);
    CHECK(data.wait.waiter == NULL);        /* a late interrupt notifies nobody: this thread may have ended by then
                                             * 늦은 인터럽트는 아무에게도 알리지 않는다. 그때는 이 스레드가 끝났을 수 있다. */
    CHECK(kw_tick_get() - before >= 6);     /* 4.5 ticks and the one that was running / 4.5틱과 이미 진행 중이던 한 틱 */
    CHECK(data.looks == 1);                 /* the last look / 마지막 확인 */
    CHECK(delays == 0 && kw_drv_irq_missed == missed);

    dev_silent = 1;                         /* the hardware completes, its interrupt does not arrive
                                             * 하드웨어는 완료했지만 인터럽트가 오지 않는다. */
    dev_pause = 1;
    spawn("device", device_once, NULL, 9, KW_AFFINITY_ANY);
    CHECK(t_run(3, 20000) == KW_OK);
    CHECK(kw_drv_irq_missed == missed + 1);
    wait_done(1);
    dev_silent = 0;

    CHECK(kw_thread_notify(kw_thread_self(), KW_NOTIFY_DRV) == KW_OK);
    before = kw_tick_get();
    CHECK(t_run(5, 2000) == KW_ETIMEOUT);   /* a stale notification ends no wait / 이전 알림으로는 어떤 대기도 끝나지 않는다. */
    CHECK(kw_tick_get() - before >= 3);
}

static void prepare_in_isr(void *arg)
{
    kw_drv_wait_prepare(arg, &dev);
}

/* A wait in a handler has no thread that could block, although the lines are on: it polls.
 * 핸들러에서 대기할 때는 선이 켜져 있어도 블록할 스레드가 없어 폴링한다. */
static void test_wait_in_isr(void)
{
    static struct kw_drv_wait w;

    state.flags = KW_DEV_F_IRQ;
    w.waiter = kw_thread_self();
    kw_sim_isr(0, prepare_in_isr, &w);
    CHECK(w.waiter == NULL && w.done == 0u);
    kw_drv_wait_prepare(&w, &dev);
    CHECK(w.waiter == kw_thread_self());
}

/* The operation has finished before kw_drv_wait() is called, so nothing in there blocks or takes a lock. The caller goes on
 * to read what the handler wrote, on another core perhaps: a barrier stands between the end mark and that.
 * kw_drv_wait()를 호출하기 전에 작업이 끝나 내부에서 블록되거나 잠금을 잡는 곳이 없다. 호출자가 이어서 읽을 값은 다른 코어에서
 * 핸들러가 썼을 수도 있다. 완료 표시 확인과 읽기 사이에 배리어를 둔다. */
static void test_wait_finished_already(void)
{
    uint32_t n;

    state.flags = KW_DEV_F_IRQ;
    kw_drv_wait_prepare(&data.wait, &dev);
    kw_drv_wake(&data.wait);
    n = barriers;
    CHECK(kw_drv_wait(&data.wait, &dev, t_isr, 1000) == KW_OK);
    CHECK(barriers == n + 1u);
}

/* Completions around the time-out: a wait that says KW_OK belongs to its own operation.
 * 시간 초과 전후의 완료를 시험한다. KW_OK를 반환한 대기는 해당 작업 자체의 완료에 대응해야 한다. */
#define RACES 300
static volatile uint32_t race_over;

static void device_racing(void *arg)
{
    uint32_t seed = 12345;

    (void)arg;
    while (!race_over) {
        if (kw_sem_take(&go, 20) != KW_OK)
            continue;
        seed = seed * 1103515245u + 12345u;
        if ((seed >> 16) % 5u != 0u)
            kw_thread_sleep((seed >> 16) % 5u);
        if (hw_complete() != 0u)
            kw_sim_isr(0, isr_entry, NULL);
    }
    kw_sem_give(&done);
}

static void test_wait_race(void)
{
    uint32_t n, ok = 0, late = 0, wrong = 0;

    state.flags = KW_DEV_F_IRQ;
    race_over = 0;
    kw_sem_init(&go, 0, 1000);
    spawn("device", device_racing, NULL, 9, KW_AFFINITY_ANY);
    for (n = 100; n < 100 + RACES; n++) {
        int r;

        kw_sem_give(&go);
        r = t_run(n, (n % 3u) * 1000u);     /* 2 to 4 ticks against 0 to 4 / 2~4틱과 0~4틱의 조합 */
        if (r == KW_OK && kw_reg_read32(BASE + R_RESULT) != n)
            wrong++;
        ok += r == KW_OK;
        late += r == KW_ETIMEOUT;
    }
    race_over = 1;
    wait_done(1);
    CHECK(wrong == 0);
    CHECK(ok + late == RACES);
    CHECK(ok != 0);
    CHECK(early_wakes == 0);                /* no thread was notified before the end mark was set
                                             * 완료 표시를 설정하기 전에 알림을 받은 스레드가 없다. */
}

/* ---- registers -----------------------------------------------------------------------------------------
 * 레지스터 */
static void test_reg_poll(void)
{
    delays = 0;
    countdown = 3;
    CHECK(kw_reg_poll32(BASE + R_COUNTDOWN, 1u, 0u, 100) == KW_OK);
    CHECK(delays == 3 && last_width == 4);
    delays = 0;
    countdown = 8;
    CHECK(kw_reg_poll16(BASE + R_COUNTDOWN, 1u, 0u, 8) == KW_OK);       /* seen by the read after the last delay
         * 마지막 지연 뒤의 읽기에서 확인한다. */
    CHECK(delays == 8 && last_width == 2);
    delays = 0;
    countdown = 1000;
    reads = 0;
    CHECK(kw_reg_poll8(BASE + R_COUNTDOWN, 1u, 0u, 8) == KW_ETIMEOUT);
    CHECK(delays == 8 && reads == 9 && last_width == 1);
    countdown = 0;
    reads = 0;
    CHECK(kw_reg_poll32(BASE + R_COUNTDOWN, 1u, 0u, 0) == KW_OK && reads == 1);
}

static void test_reg_fifo(void)
{
    static const uint8_t out[9] = { 0xFF, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    uint8_t in[10];

    memset(in, 0xEE, sizeof in);
    fifo = 0x04030201u;
    kw_reg_read_rep32(BASE + R_FIFO, in + 1, 2);        /* odd address, least significant byte first
                                                         * 홀수 주소에서 최하위 바이트부터 처리한다. */
    CHECK(in[0] == 0xEE && in[1] == 1 && in[2] == 2 && in[4] == 4 && in[5] == 2 && in[8] == 5 && in[9] == 0xEE);
    CHECK(last_width == 4);
    fifo = 0x10;
    kw_reg_read_rep8(BASE + R_FIFO, in + 1, 3);
    CHECK(in[0] == 0xEE && in[1] == 0x10 && in[3] == 0x12 && in[4] == 4 && last_width == 1);
    nwritten = 0;
    kw_reg_write_rep32(BASE + R_FIFO, out + 1, 2);
    CHECK(nwritten == 2 && written[0] == 0x44332211u && written[1] == 0x88776655u && last_width == 4);
    nwritten = 0;
    kw_reg_write_rep8(BASE + R_FIFO, out, 2);
    CHECK(nwritten == 2 && written[0] == 0xFF && written[1] == 0x11 && last_width == 1);
    kw_reg_write_rep8(BASE + R_FIFO, out, 0);
    CHECK(nwritten == 2);
}

KW_TESTS_BEGIN
    KW_TEST(test_can_block)
    KW_TEST(test_sleep)
    KW_TEST(test_sleep_wakeup)
    KW_TEST(test_wait_polled)
    KW_TEST(test_wait_blocked)
    KW_TEST(test_wait_in_isr)
    KW_TEST(test_wait_finished_already)
    KW_TEST(test_wait_race)
    KW_TEST(test_reg_poll)
    KW_TEST(test_reg_fifo)
KW_TESTS_END

/* Host test: class dma and the driver pl080 on the REAL kernel with several cores. What one host thread cannot show: the handler
 * runs on the interrupt core while a thread on another core starts, stops or gives back a transfer.
 *
 * A thread on the interrupt core is the hardware: it lets the time of the bus go on, one unit of data per microsecond, and takes
 * the interrupts. The others work on the last core, where no interrupt of a device arrives. Nothing here measures host time.
 * 여러 코어를 쓰는 실제 커널에서 dma 클래스와 pl080 드라이버를 검사하는 호스트 테스트다. 호스트 스레드 하나로는 볼 수 없는
 * 상황을 확인한다. 다른 코어의 스레드가 전송을 시작하거나 정지하거나 반납하는 동안 인터럽트 코어에서 핸들러가 실행된다.
 * 인터럽트 코어의 한 스레드가 하드웨어 역할을 한다. 마이크로초마다 데이터 한 단위씩 버스 시간을 진행하고 인터럽트를 받는다.
 * 나머지는 장치 인터럽트가 오지 않는 마지막 코어에서 실행한다. 여기서는 호스트 시간을 측정하지 않는다. */
#include <sched.h>
#include "bench_pl080.h"
#include "dma/pl080.h"
#include "dma_bench.h"
#include "dmatest.h"
#include "devicetree_generated.h"
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include <kw/dtcfg/pl080.h>
#include "kw_sim_bus.h"
#include "kw_test_pool.h"

#define DMA   (&kw_dev_dma0)
#define MEM   ((uint32_t)dma_bench_caps.mem_chan)
#define LAST  KW_CORE(NCORES - 1)
#define EMPTY 0xEEu
#define UNITS 16u
#define HW_PRIO 14u          /* below the other threads: what shares its core has to sleep, or to have this one, too
                              * 다른 스레드보다 낮은 우선순위다. 이 코어를 공유하는 스레드는 잠들거나 이 스레드와 우선순위가
                              * 같아야 한다. */

_Static_assert(NCORES > 1 && KW_CFG_IRQ_CORE == 0, "the interrupt core and another one");

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

static uint32_t value(const uint32_t *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static void     add(uint32_t *p, uint32_t n) { (void)__atomic_add_fetch(p, n, __ATOMIC_SEQ_CST); }

static uint32_t own_maps, own_refs;     /* what the driver, and the consumer dmatest0, hold all the time
                                         * 드라이버와 사용자 dmatest0가 항상 보유하는 것 */

void kw_test_boot(void)
{
    pl080_bench_knobs = (struct pl080_bench_knobs){ 1u, 0u, 2u, 1u };       /* what makes the windows longer
         * 그 구간을 더 길게 만드는 것 */
    dmatest_claims = DMATEST_DEV;
    dma_bench_reset(0u);
    pl080_model_set(&pl080_hw, PL080_KNOB_STEP, 1u);
    own_maps = kw_sim_dma_live();
    own_refs = DMA->state->refs;
    CHECK(kw_dev_is_ready(DMA) && kw_dev_is_ready(&kw_dev_dmatest0) && own_refs == 1u);
}

/* ---- the hardware ----
 * 하드웨어 */
static uint32_t hw_stop;
static void hardware(void *arg)
{
    (void)arg;
    while (value(&hw_stop) == 0u) {
        kw_sim_time_advance(1u);
        (void)sched_yield();            /* of the host: the other cores want the bus, too
                                         * 호스트 쪽이다. 다른 코어도 버스를 쓰려 한다. */
        kw_thread_yield();
    }
    (void)kw_sem_give(&done);
}

static uint32_t next(uint32_t *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return *seed >> 16;
}

/* Lets the hardware go on for 0 to 39 microseconds, so that what follows meets a transfer of UNITS units anywhere, or behind its
 * end. Not on the core of the hardware.
 * 하드웨어를 0~39마이크로초 진행시켜 다음 동작이 UNITS단위 전송 도중 어느 위치에서나 또는 전송이 끝난 뒤에 일어나게 한다.
 * 하드웨어 역할을 맡은 코어에서는 호출하지 않는다. */
static void random_delay(uint32_t *seed)
{
    uint64_t until = kw_sim_time_us() + next(seed) % 40u;

    while (kw_sim_time_us() < until) {
        (void)sched_yield();
        kw_thread_yield();
    }
}

/* ---- S1: the stop against the completion ----
 * S1. 정지와 완료의 경합 */
#define ROUNDS 10000u
static uint32_t calls, bad_calls;
static uint32_t elsewhere;              /* callbacks outside of a handler on the interrupt core: a consumer that polls makes them
                                         * 인터럽트 코어 핸들러 밖의 콜백은 폴링하는 사용자가 호출한다. */
static uint8_t from[64] __attribute__((aligned(32))), to[64] __attribute__((aligned(32)));

static void copied(void *arg, int status)
{
    add(&bad_calls, arg != &calls || status != KW_OK);
    add(&elsewhere, kw_core_id() != KW_CFG_IRQ_CORE || !kw_is_in_isr());
    add(&calls, 1u);
}

static uint32_t by_call, by_stop, by_stop_complete;
static void stopper(void *arg)
{
    struct kw_dma_xfer x = { .len = 4u * UNITS, .width = 4u, .burst = 4u };
    uint32_t round, i, before, after = 0u, left, moved, wrong = 0u, late = 0u, seed = 1u;

    (void)arg;
    wrong += kw_dma_request(DMA, MEM, 0u, copied, &calls) != KW_OK;
    for (round = 0u; round < ROUNDS; round++) {
        for (i = 0u; i < sizeof from; i++) {
            from[i] = (uint8_t)(round + 3u * i + 1u);
            to[i] = EMPTY;
        }
        wrong += kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &x.src) != KW_OK;
        wrong += kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &x.dst) != KW_OK;
        before = value(&calls);
        late += before != after;                /* a callback after the stop had returned / 정지 함수가 반환한 뒤의 콜백 */
        wrong += kw_dma_start(DMA, MEM, &x) != KW_OK;
        random_delay(&seed);
        left = 0x5A5Au;
        wrong += kw_dma_stop(DMA, MEM, &left) != KW_OK;
        after = value(&calls);
        moved = pl080_hw.ch[MEM].dst - x.dst;   /* the channel is off: nobody changes it now
                                                 * 채널이 꺼져 이제 아무도 바꾸지 않는다. */
        kw_dma_unmap(from, sizeof from, KW_DMA_TO_DEVICE, x.src);
        kw_dma_unmap(to, sizeof to, KW_DMA_FROM_DEVICE, x.dst);
        wrong += after - before > 1u || left != sizeof to - moved || (after != before && left != 0u);
        for (i = 0u; i < sizeof to; i++)
            wrong += to[i] != (i < moved ? from[i] : EMPTY);
        by_call += after != before;
        by_stop += after == before;
        by_stop_complete += after == before && left == 0u;
    }
    wrong += kw_dma_release(DMA, MEM) != KW_OK;
    CHECK(wrong == 0u && late == 0u);
    (void)kw_sem_give(&done);
}

/* ---- S2: a consumer that waits ----
 * S2. 대기하는 사용자 */
#define OPERATIONS 3000u
static uint32_t n_ok, n_timeout, n_error;
static uint8_t inbox[KW_DMA_SIZE(4u * UNITS)] __attribute__((aligned(32)));

static void consumer(void *arg)
{
    const uint32_t burst = kw_dma_burst(DMA, 4u, DMATEST_DEPTH / 2u);
    uint32_t round, i, units, left, wrong = 0u, seed = 7u, timeout, what;
    uint8_t data[4u * UNITS];
    int r;

    (void)arg;
    for (round = 0u; round < OPERATIONS; round++) {
        what = next(&seed) % 8u;                /* 0 half of the data, 1 a bus error, 2 to 4 any time-out, else all is well
                                                 * 0이면 데이터 절반, 1이면 버스 오류, 2~4이면 임의의 시간 초과, 나머지는
                                                 * 정상이다. */
        units = what == 0u ? burst : UNITS;
        timeout = what == 0u ? 3000u : what <= 1u || what >= 5u ? 2000000u : next(&seed) % 40u;
        for (i = 0u; i < sizeof data; i++)
            data[i] = (uint8_t)(5u * round + i);
        for (i = 0u; i < sizeof inbox; i++)
            inbox[i] = EMPTY;
        dmadev_shape(&dma_bench_dev, 4u, DMATEST_DEPTH, burst);     /* its FIFO is empty again; no channel looks at it now
             * FIFO가 다시 비었으며 이제 아무 채널도 접근하지 않는다. */
        wrong += dmadev_feed(&dma_bench_dev, data, units) != units;
        dma_bench_fail(KW_DT_DMADEV0_REG_BASE, what == 1u ? 4u : 0u);
        r = kw_test_read(&kw_dev_dmatest0, inbox, UNITS, timeout, &left);
        if (what == 0u)
            wrong += r != KW_ETIMEOUT || left != 4u * (UNITS - burst);
        else if (what == 1u)
            wrong += r != KW_EIO;
        else if (what <= 4u)
            wrong += r != (left == 0u ? KW_OK : KW_ETIMEOUT);
        else
            wrong += r != KW_OK || left != 0u;
        for (i = 0u; r != KW_EIO && i < sizeof data; i++)
            wrong += inbox[i] != (i < sizeof data - left ? data[i] : EMPTY);
        n_ok += r == KW_OK;
        n_timeout += r == KW_ETIMEOUT;
        n_error += r == KW_EIO;
    }
    dma_bench_fail(0u, 0u);
    CHECK(wrong == 0u);
    (void)kw_sem_give(&done);
}

static void test_stop_against_completion(void)
{
    spawn("stopper", stopper, NULL, 12, LAST);
    wait_done(1);
    CHECK(by_call + by_stop == ROUNDS && by_call == value(&calls) && value(&bad_calls) == 0u);
    CHECK(by_call > ROUNDS / 100u && by_stop > ROUNDS / 100u && value(&elsewhere) == 0u);   /* both ways out have been taken
         * 두 종료 경로를 모두 거쳤다. */
    printf("  %u ended by the callback, %u by the stop, %u of them complete\n", (unsigned)by_call, (unsigned)by_stop,
           (unsigned)by_stop_complete);
}

static void test_consumer(void)
{
    spawn("consumer", consumer, NULL, 12, LAST);
    wait_done(1);
    CHECK(n_ok + n_timeout + n_error == OPERATIONS && n_ok != 0u && n_timeout != 0u && n_error != 0u);
}

/* Two channels of one controller, two threads: on four cores they are on different ones.
 * 한 컨트롤러의 두 채널을 두 스레드에서 사용한다. 코어가 네 개면 서로 다른 코어에서 실행한다. */
static void test_two_channels(void)
{
    by_call = by_stop = by_stop_complete = n_ok = n_timeout = n_error = 0u;
    __atomic_store_n(&calls, 0u, __ATOMIC_SEQ_CST);
    spawn("stopper", stopper, NULL, 12, LAST);
    spawn("consumer", consumer, NULL, 12, KW_CORE(NCORES > 2 ? 1 : NCORES - 1));
    wait_done(2);
    CHECK(by_call + by_stop == ROUNDS && by_call == value(&calls) && value(&bad_calls) == 0u);
    CHECK(n_ok + n_timeout + n_error == OPERATIONS);
}

/* ---- S3: a channel that is taken away from its owner ----
 * S3. 소유자에게서 회수한 채널 */
#define CLAIMS 4000u
static uint32_t owner_ends, lost, purged;

static void owner(void *arg)
{
    struct kw_dma_xfer x = { .len = 4u * UNITS, .width = 4u, .burst = 1u };
    uint32_t round, wrong = 0u, seed = 3u;
    int r;

    (void)arg;
    for (round = 0u; round < CLAIMS; round++) {
        wrong += kw_dma_request(DMA, MEM, 0u, copied, &calls) != KW_OK;     /* free: nobody else claims it
             * 비어 있다. 다른 사용자는 확보하지 않는다. */
        wrong += kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &x.src) != KW_OK;
        wrong += kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &x.dst) != KW_OK;
        r = kw_dma_start(DMA, MEM, &x);
        wrong += r != KW_OK && r != KW_EINVAL;
        random_delay(&seed);
        r = kw_dma_release(DMA, MEM);           /* in either case the hardware is off behind this
                                                 * 어느 경우든 이 뒤에는 하드웨어가 꺼져 있다. */
        wrong += r != KW_OK && r != KW_EINVAL;
        lost += r == KW_EINVAL;
        kw_dma_unmap(from, sizeof from, KW_DMA_TO_DEVICE, x.src);
        kw_dma_unmap(to, sizeof to, KW_DMA_FROM_DEVICE, x.dst);
    }
    CHECK(wrong == 0u);
    __atomic_store_n(&owner_ends, 1u, __ATOMIC_SEQ_CST);
    (void)kw_sem_give(&done);
}

static void purger(void *arg)
{
    uint32_t seed = 9u, n;

    (void)arg;
    while (value(&owner_ends) == 0u) {
        purged += kw_dma_purge((uintptr_t)&calls, (uintptr_t)&calls + sizeof calls);
        for (n = next(&seed) % 100u; n != 0u; n--) {
            (void)sched_yield();
            kw_thread_yield();
        }
    }
    (void)kw_sem_give(&done);
}

static void test_purge(void)
{
    spawn("owner", owner, NULL, 12, LAST);
    spawn("purger", purger, NULL, HW_PRIO, KW_CORE(NCORES > 2 ? 1 : 0));
    wait_done(2);
    CHECK(purged == lost && purged != 0u && lost != CLAIMS);        /* each channel is given back once, by one of the two
         * 두 쪽 중 한쪽이 채널마다 한 번씩만 반납한다. */
    CHECK(DMA->state->refs == own_refs && value(&bad_calls) == 0u);
    printf("  %u of %u channels taken away\n", (unsigned)purged, CLAIMS);
}

/* ---- S4: a channel whose stop is not confirmed, given back at any place of the transfer ----
 * S4. 정지가 확인되지 않은 채널을 전송 중 임의의 시점에 반납한다. */
#define LOSSES 3000u
static uint32_t gone, taken_over;

/* The channel moves nothing and does not go off; then it moves on, with a stop that waits for ever; then it stops.
 * 채널은 아무것도 옮기지 않고 꺼지지도 않는다. 이후 정지가 계속 대기하는 동안 전송을 이어 가고 마지막에 멈춘다. */
enum { STILL, MOVES, STOPS };
static void set_stuck(void *arg)
{
    const int how = *(const int *)arg;

    pl080_model_set(&pl080_hw, PL080_KNOB_DISABLE_DELAY, how == STOPS ? 2u : ~0u);
    pl080_model_set(&pl080_hw, PL080_KNOB_BUDGET, how == STILL ? 0u : ~0u);
}

static void loser(void *arg)
{
    static int still = STILL, moves = MOVES, stops = STOPS;
    struct kw_dma_xfer x = { .len = 4u * UNITS, .width = 4u, .burst = 1u };
    uint32_t round, before, wrong = 0u, seed = 5u;
    int r;

    (void)arg;
    for (round = 0u; round < LOSSES; round++) {
        wrong += kw_dma_request(DMA, MEM, 0u, copied, &calls) != KW_OK;
        wrong += kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &x.src) != KW_OK;
        wrong += kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &x.dst) != KW_OK;
        wrong += kw_dma_start(DMA, MEM, &x) != KW_OK;
        random_delay(&seed);
        kw_sim_bus_call(set_stuck, &still);
        r = kw_dma_release(DMA, MEM);
        before = value(&calls);                 /* from here on nobody calls, whatever the channel still does
                                                 * 여기부터는 채널이 계속 무슨 일을 하든 아무도 호출하지 않는다. */
        wrong += r != KW_OK && r != KW_ETIMEOUT;
        kw_sim_bus_call(set_stuck, &moves);
        random_delay(&seed);                    /* it may end now, with its interrupt / 이제 인터럽트와 함께 끝날 수 있다. */
        if (r == KW_ETIMEOUT) {
            gone++;
            wrong += kw_dma_status(DMA, MEM, NULL) != KW_EINVAL || DMA->state->refs != own_refs + 1u;
        }
        kw_sim_bus_call(set_stuck, &stops);
        if (r == KW_ETIMEOUT) {                 /* the copy ends or is off: only then its buffers are free
                                                 * 복사가 끝나거나 꺼진 뒤에만 버퍼가 풀린다. */
            wrong += kw_dma_request(DMA, MEM, 0u, NULL, NULL) != KW_OK || DMA->state->refs != own_refs + 1u;
            wrong += kw_dma_release(DMA, MEM) != KW_OK;
            taken_over++;
        }
        wrong += value(&calls) != before || DMA->state->refs != own_refs;
        kw_dma_unmap(from, sizeof from, KW_DMA_TO_DEVICE, x.src);
        kw_dma_unmap(to, sizeof to, KW_DMA_FROM_DEVICE, x.dst);
    }
    CHECK(wrong == 0u);
    (void)kw_sem_give(&done);
}

static void test_lost(void)
{
    spawn("loser", loser, NULL, 12, LAST);
    wait_done(1);
    CHECK(gone > LOSSES / 100u && taken_over == gone && gone != LOSSES && value(&bad_calls) == 0u);
    printf("  %u of %u channels lost and taken over\n", (unsigned)gone, LOSSES);
}

static void test_begin(void)
{
    spawn("hardware", hardware, NULL, HW_PRIO, KW_CORE(KW_CFG_IRQ_CORE));
}

static void test_end(void)
{
    __atomic_store_n(&hw_stop, 1u, __ATOMIC_SEQ_CST);
    wait_done(1);
    if (kw_sim_violations != 0u)
        printf("  last violation: %s\n", kw_sim_last_violation());
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == own_maps && dma_bench_refused() == 0u);
    CHECK(pl080_model_get(&pl080_hw, PL080_COUNT_E_WRITES) == 0u && dmadev_count(&dma_bench_dev, DMADEV_UNPACED) == 0u);
    CHECK(DMA->state->refs == own_refs && dma_bench_line() == 0 && ((struct pl080_data *)DMA->data)->ctlr.ch[MEM].state == KW_DMA_CH_FREE);
}

KW_TESTS_BEGIN
    KW_TEST(test_begin)
    KW_TEST(test_stop_against_completion)
    KW_TEST(test_consumer)
    KW_TEST(test_two_channels)
    KW_TEST(test_purge)
    KW_TEST(test_lost)
    KW_TEST(test_end)
KW_TESTS_END

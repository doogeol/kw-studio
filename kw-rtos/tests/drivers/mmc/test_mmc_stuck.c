/* The internal DMA of a controller that does not confirm its stop: the bus side of the controller goes on, block by block, while
 * its registers read 0 or its reset never ends. No buffer goes back to its owner while the controller can still reach it. With a
 * bus clock that can be switched off the controller is switched off for good and every call says so; without one a read ends in
 * kw_fatal_hook(7), and what the controller was given stays mapped.
 *
 * That the controller does not reach a buffer needs no test of its own: the bus reports every access outside a live mapping.
 * 컨트롤러의 내부 DMA가 정지를 확인하지 않는다. 레지스터가 0으로 읽히거나 리셋이 끝나지 않는 동안에도 버스 쪽은 한 블록씩
 * 진행한다. 컨트롤러가 여전히 접근할 수 있는 버퍼는 소유자에게 돌려주지 않는다. 버스 클록을 끌 수 있으면 컨트롤러를 영구히
 * 끄고 모든 호출에서 이를 알린다. 끌 수 없으면 읽기는 kw_fatal_hook(7)으로 끝나고 컨트롤러에 넘긴 것은 매핑된 채 남는다.
 * 유효한 매핑 밖의 접근은 모두 버스가 보고하므로 컨트롤러가 버퍼에 닿지 않는지는 따로 시험할 필요 없다. */
#include "kw_stub_kernel.h"
#include "mmc_fixture.h"
#include "mmc_shell.h"

#define SPAN        8u                      /* blocks of a transfer: with a fault they take longer than the driver waits
                                             * 전송 블록 수다. 오류가 있으면 드라이버가 기다리는 시간보다 오래 걸린다. */
/* The longest call: KW_CFG_EMMC_RETRIES + 2 attempts, each with a wait of a minute behind it, and one initialisation.
 * 가장 긴 호출은 KW_CFG_EMMC_RETRIES + 2번의 시도와 매번 뒤따르는 1분 대기, 초기화 한 번이다. */
#define LONGEST_MS  ((KW_CFG_EMMC_RETRIES + 3u) * 70000u)

_Static_assert(KW_CFG_MMC_DMA, "without the internal DMA there is nothing to test");

enum { READ, WRITE, ATTACH };
static const int live_faults[2] = { SHELL_DEAD_LIVE, SHELL_RESET_LIVE };

/* ---- the last resort ----
 * 최후 수단 */
static uint32_t fatals, fatal_live;         /* calls; mappings at that moment / 호출 횟수와 그 시점의 매핑 */
static int fatal_code;
void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)thread;
    fatals++;
    fatal_code = code;
    fatal_live = kw_sim_dma_live();
}

/* ---- one operation with a fault ----
 * 오류가 한 번 있는 작업 */
static uint32_t odd;                        /* 1: at an odd address, which the DMA does not take
                                             * 1이면 DMA가 받지 않는 홀수 주소다. */
static int run(int job)
{
    switch (job) {
    case READ:
        return kw_emmc_read(HOST, USER, 100, mmc_back + odd, SPAN);
    case WRITE:
        return kw_emmc_write(HOST, USER, 200, mmc_buf + odd, SPAN);
    default:
        (void)kw_dev_init(1);
        return kw_dev_is_ready(HOST) ? KW_OK : kw_dev_error(HOST);
    }
}

#if MMC_STAND_IN
/* A reset of the whole system: the only end of a stuck controller, and of the mappings that it keeps.
 * 전체 시스템을 리셋한다. 멈춘 컨트롤러와 그 컨트롤러가 유지하는 매핑을 끝내는 유일한 방법이다. */
static void new_system(void)
{
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof *kw_devices[i]->state);
    mmc_hw_new_clocks();
    mmc_hw_power_on();
    mmc_hw_map();
    mmc_shell_set(SHELL_OPEN);
    mmc_forgive();
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
}
#else
static void new_system(void) { mmc_shell_set(SHELL_OPEN); }
#endif

static void prepare(int job)
{
    new_system();
    fatals = fatal_live = 0;
    fatal_code = 0;
    if (job == ATTACH)
        mmc_power_on('A');
    else
        CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_put(USER, 100, SPAN, 5);
    mmc_fill(mmc_buf + odd, SPAN, 6);
}

/* Time for the controller to do what it still can.
 * 컨트롤러가 아직 가능한 동작을 할 시간 */
static void later(void)
{
    uint32_t i;

    for (i = 0; i < 12u; i++)
        kw_sim_time_advance(1000000u);
}

/* The fault comes with the first access behind the start of the data phase.
 * 데이터 단계 시작 뒤 첫 접근에서 오류가 발생한다. */
static int fault_now;
static void in_data(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)addr; (void)width; (void)value; (void)is_write;
    if (mmc_hw_in_data()) {
        kw_sim_watch(NULL, NULL);
        mmc_shell_set(fault_now);
    }
}

static int run_into(int job, int state)
{
    int r;

    fault_now = state;
    kw_sim_watch(in_data, NULL);
    r = run(job);
    kw_sim_watch(NULL, NULL);
    return r;
}

/* ---- the controller confirms, but slowly ----
 * 컨트롤러가 늦게나마 정지를 확인하는 경우 */
static void test_confirmed(void)
{
    static const uint32_t reads[] = { 0, 1, 2, 3, 9, 50 };
    uint32_t i, blocks;

    for (i = 0; i < sizeof reads / sizeof reads[0]; i++) {
        prepare(READ);
        mmc_shell_slow_reset(reads[i]);
        blocks = mmc_hw_dma_blocks();
        mmc_card.fault.rd_crc_block = 3;
        CHECK(run(READ) == KW_OK && mmc_same(mmc_back, SPAN, 5));       /* the repeat, by DMA, into the same buffer
             * DMA로 같은 버퍼에 다시 시도한다. */
        CHECK(mmc_hw_dma_blocks() > blocks + SPAN && H->stuck == 0u && fatals == 0u && mmc_hw_running());
        CHECK(run(WRITE) == KW_OK && mmc_holds(USER, 200, SPAN, 6));
        mmc_shell_slow_reset(0);
        CHECK(kw_sim_dma_live() == mmc_hw_mapped() && mmc_sound());
    }
}

/* ---- it does not ----
 * 정지를 확인하지 않는 경우 */
/* What every call does from then on: it says so, and touches nothing.
 * 이후 모든 호출은 상태를 알리고 아무것도 건드리지 않는다. */
static void check_dead(uint32_t live)
{
    const uint32_t touched = mmc_shell_accesses(), blocks = mmc_hw_dma_blocks();
    uint32_t i, same = 0;
    int gated = mmc_hw_gated();

    memset(mmc_back, 0x5A, sizeof mmc_back);
    if (gated) {
        later();                                                        /* the rest of the data does not come
             * 나머지 데이터가 오지 않는다. */
        for (i = 0; i < SPAN * 512u; i++)
            same += mmc_back[i] == 0x5Au;
        CHECK(same == SPAN * 512u && mmc_hw_dma_blocks() == blocks && !mmc_hw_running());
    }
    CHECK(run(READ) == KW_EIO && run(WRITE) == KW_EIO);
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 1 && kw_dev_state(HOST) == KW_DEV_FAILED && kw_dev_error(HOST) == KW_EIO);
    CHECK(run(READ) == KW_ENODEV);
    life_remove(HOST);
    CHECK(kw_sim_dma_live() == live && (!gated || !mmc_hw_running()) && H->lock.owner == NULL);
    CHECK(life_start(HOST, HOST->drv->probe) == KW_EIO);                            /* broken, not absent
         * 미장착이 아니라 고장이다. */
    CHECK(kw_sim_dma_live() == live && (!gated || !mmc_hw_running()));
    CHECK(H->stuck == (gated ? KW_MMC_STUCK_FENCED : KW_MMC_STUCK_LOOSE) && mmc_shell_accesses() == touched);
    CHECK(kw_sim_violations == 0u);
}

static void test_fenced(void)
{
    uint32_t i;
    int job;

    for (i = 0; i < 2u; i++)
        for (job = READ; job <= WRITE; job++) {
            prepare(job);
            CHECK(run_into(job, live_faults[i]) == KW_ENODEV && H->stuck == KW_MMC_STUCK_FENCED && fatals == 0u);
            CHECK(kw_sim_dma_live() == mmc_hw_mapped() && mmc_hw_mapped() == 1u && H->lock.owner == NULL);
            check_dead(0u);
        }
}

/* No clock to switch off: the default of kw_fatal_hook() would have stopped the system.
 * 끌 클록이 없다. 기본 kw_fatal_hook()이었다면 시스템을 멈췄을 것이다. */
static void test_loose(void)
{
    uint32_t i;
    int job;

    for (i = 0; i < 2u; i++)
        for (job = READ; job <= WRITE; job++) {
            prepare(job);
            CHECK(run_into(job, live_faults[i]) == KW_ENODEV && H->stuck == KW_MMC_STUCK_LOOSE && kw_sim_dma_live() == 2u);
            CHECK(fatals == (job == READ) && (job != READ || (fatal_code == 7 && fatal_live == 2u)));
            check_dead(2u);
            later();                        /* it goes on in what it was given / 전달받은 범위 안에서 계속 진행한다. */
            CHECK(kw_sim_violations == 0u);
        }
    new_system();
}

/* An interrupt of the controller that comes when its clocks are off, on the interrupt core.
 * 클록이 꺼졌을 때 인터럽트 코어에 도착하는 컨트롤러 인터럽트 */
static void line_level(void *arg) { kw_sim_host_env.irq_set(kw_sim_host_env.host, mmc_host_irq(), *(const int *)arg); }

static void test_late_handler(void)
{
    static int high = 1, low;
    uint32_t i, touched;

    for (i = 0; i < 2u; i++) {
        prepare(READ);
        kw_irq_spurious = 0;
        CHECK(run_into(READ, live_faults[i]) == KW_ENODEV && H->stuck == KW_MMC_STUCK_FENCED);
        touched = mmc_shell_accesses();
        kw_sim_bus_call(line_level, &high);
        CHECK(kw_thread_sleep(5) == KW_OK);
        CHECK(mmc_shell_accesses() == touched && kw_irq_spurious == 1u && kw_sim_violations == 0u);     /* the line is masked
             * 선이 마스킹되어 있다. */
        kw_sim_bus_call(line_level, &low);
        kw_irq_spurious = 0;
        CHECK(run(READ) == KW_EIO && mmc_shell_accesses() == touched);
        life_remove(HOST);
        CHECK(kw_sim_dma_live() == 0u);
    }
}

/* ---- behind every register access ----
 * 모든 레지스터 접근 뒤 */
#if MMC_STAND_IN
/* As in test_mmc_sweep.c: in a row of accesses to one register only each sixteenth.
 * test_mmc_sweep.c처럼 한 레지스터를 연속 접근할 때는 16번째마다 한 번만 시험한다. */
#define PLACES 20000u
static uint8_t worth[PLACES];
static uint32_t places, in_row;
static uintptr_t last_addr;

static void look(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width; (void)value; (void)is_write;
    in_row = addr == last_addr ? in_row + 1u : 0u;
    last_addr = addr;
    if (++places < PLACES)
        worth[places] = in_row < 3u || in_row % 16u == 0u;
}

static void fault(void *arg) { mmc_shell_set(*(const int *)arg); }

/* Is the host as a call has to leave it, with the controller still broken?
 * 컨트롤러가 아직 고장 난 상태에서도 호스트가 호출 종료 시 요구되는 상태인지 확인한다. */
static int left_well(int job, int r)
{
    const uint32_t live = kw_sim_dma_live(), touched = mmc_shell_accesses();
    int ok, second;

    if (H->stuck == 0u) {
        ok = fatals == 0u && live == mmc_hw_mapped();                   /* and the bus says whether the DMA had ended
             * DMA가 끝났는지는 버스가 알려 준다. */
    } else if (mmc_hw_gated()) {
        ok = H->stuck == KW_MMC_STUCK_FENCED && fatals == 0u && live == mmc_hw_mapped() && !mmc_hw_running() && r != KW_OK;
    } else {
        ok = H->stuck == KW_MMC_STUCK_LOOSE && live == 2u && r != KW_OK && fatals == (job != WRITE) && (job == WRITE || fatal_code == 7);
    }
    later();
    ok = ok && kw_sim_violations == 0u;
    if (H->stuck == 0u || !ok)
        return ok;
    if (job != ATTACH) {
        life_remove(HOST);
    } else {
        ok = r == KW_EIO && live == (mmc_hw_gated() ? 0u : 2u);         /* not "not fitted" / "미장착"으로 처리하면 안 된다. */
        memset(HOST->state, 0, sizeof *HOST->state);
    }
    second = run(ATTACH);
    return ok && (job != ATTACH || second == KW_EIO) && mmc_shell_accesses() == touched && kw_sim_violations == 0u &&
           kw_sim_dma_live() == (mmc_hw_gated() ? 0u : 2u);
}

/* Returns how many places ended with a stuck controller.
 * 컨트롤러가 멈춘 채 끝난 지점의 수를 반환한다. */
static uint32_t sweep(int job, int state)
{
    static int how;
    uint64_t start;
    uint32_t n, tried = 0, failed = 0, stuck = 0, bad = 0;

    how = state;
    prepare(job);
    places = 0;
    kw_sim_watch(look, NULL);
    CHECK(run(job) == KW_OK && places > 10u && places < PLACES);
    kw_sim_watch(NULL, NULL);
    for (n = 1; n <= places && bad < 3u; n++) {
        int r, ok;

        if (!worth[n])
            continue;
        tried++;
        prepare(job);
        start = mmc_now_ms();
        kw_sim_at_access(n, fault, &how);
        r = run(job);
        kw_sim_at_access(1u << 30, fault, &how);        /* off, if a repeat was not needed / 재시도가 필요 없으면 꺼져 있다. */
        failed += r != KW_OK;
        stuck += H->stuck != 0u;
        ok = r <= KW_OK && mmc_now_ms() - start < LONGEST_MS && H->lock.owner == NULL && mmc_hw_idle();
        ok = left_well(job, r) && ok;
        if (!ok) {
            printf("  job %d, fault %d behind access %u of %u: %d, stuck %u, %u mapped, %u fatal, %s\n", job, state, n, places, r,
                   H->stuck, kw_sim_dma_live(), fatals, kw_sim_last_violation());
            bad++;
        }
    }
    CHECK(bad == 0u && failed >= tried / 2u);
    new_system();
    return stuck;
}

static void sweep_all(int job)
{
    odd = 0;
    CHECK(sweep(job, SHELL_DEAD_LIVE) != 0u);           /* a controller that reads 0 everywhere has confirmed nothing
                                                         * 모든 곳에서 0으로 읽히는 컨트롤러는 아무것도 확인한 것이 아니다. */
    CHECK(sweep(job, SHELL_RESET_LIVE) != 0u);
}

static void test_read(void) { sweep_all(READ); }
static void test_write(void) { sweep_all(WRITE); }
static void test_attach(void) { sweep_all(ATTACH); }

/* Without a buffer that the DMA has there is no such state.
 * DMA가 보유한 버퍼가 없으면 이런 상태가 없다. */
static void test_by_processor(void)
{
    odd = 1;
    CHECK(sweep(READ, SHELL_DEAD_LIVE) == 0u && sweep(READ, SHELL_RESET_LIVE) == 0u);
    CHECK(sweep(WRITE, SHELL_DEAD_LIVE) == 0u && sweep(WRITE, SHELL_RESET_LIVE) == 0u);
    odd = 0;
}
#endif

/* The next suite, or the end, finds a system that works.
 * 다음 테스트 모음이나 종료 시점에는 정상 시스템이 보인다. */
static void test_end(void)
{
    prepare(READ);
    CHECK(run(READ) == KW_OK && mmc_sound());
}

/* Not a table for the compiler: which cases there are depends on the board.
 * 보드에 따라 케이스가 달라지므로 컴파일러가 처리하는 표로 두지 않는다. */
void mmc_stuck(void)
{
    static const struct kw_test gated[] = {
        KW_TEST(test_confirmed) KW_TEST(test_fenced) KW_TEST(test_late_handler)
#if MMC_STAND_IN
        KW_TEST(test_read) KW_TEST(test_write) KW_TEST(test_attach) KW_TEST(test_by_processor)
#endif
        KW_TEST(test_end)
    };
    static const struct kw_test always_on[] = {
        KW_TEST(test_confirmed) KW_TEST(test_loose)
#if MMC_STAND_IN
        KW_TEST(test_read) KW_TEST(test_write) KW_TEST(test_attach)
#endif
        KW_TEST(test_end)
    };

    if (mmc_hw_gated())
        mmc_run(gated, sizeof gated / sizeof gated[0]);
    else
        mmc_run(always_on, sizeof always_on / sizeof always_on[0]);
}

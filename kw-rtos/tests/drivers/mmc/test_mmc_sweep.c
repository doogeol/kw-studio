/* A controller that dies or gets stuck behind every single register access of a read, a write and an attach, and an interrupt line
 * that is late by any number of accesses: every call comes back in bounded time and leaves a host that works as soon as the
 * hardware does. Only a controller that had a buffer for its internal DMA and never said that it has stopped is off until the
 * next reset of the system: test_mmc_stuck.c. On the one-thread stand-in, whose time is virtual.
 * 읽기, 쓰기, 연결의 각 레지스터 접근 뒤에 컨트롤러가 동작하지 않거나 멈추는 경우와 인터럽트 선이 임의의 접근 횟수만큼 늦는
 * 경우를 시험한다. 모든 호출은 정해진 시간 안에 반환하고 하드웨어가 동작하는 즉시 호스트도 동작할 수 있어야 한다. 내부 DMA용
 * 버퍼를 받았으나 정지를 확인하지 않은 컨트롤러만 다음 시스템 리셋까지 꺼져 있다(test_mmc_stuck.c). 가상 시간을 쓰는 단일
 * 스레드 대역에서 실행한다. */
#include "mmc_fixture.h"
#include "mmc_shell.h"

#ifndef SWEEP_DELAYS
#define SWEEP_DELAYS 400u               /* more accesses than a transfer of two blocks has
                                         * 두 블록을 전송할 때보다 많은 접근 횟수 */
#endif
/* The longest call: KW_CFG_EMMC_RETRIES + 2 attempts, each with a wait of a minute behind it, and one initialisation.
 * 가장 긴 호출은 KW_CFG_EMMC_RETRIES + 2번의 시도와 매번 뒤따르는 1분 대기, 초기화 한 번이다. */
#define LONGEST_MS ((KW_CFG_EMMC_RETRIES + 3u) * 70000u)

#define ODD (KW_CFG_MMC_DMA ? 0u : 1u)       /* an odd address goes by the processor / 홀수 주소는 프로세서가 처리한다. */

enum { READ, WRITE, ATTACH, JOBS };

static int run(int job)
{
    switch (job) {
    case READ:
        return kw_emmc_read(HOST, USER, 100, mmc_back + ODD, 2);
    case WRITE:
        return kw_emmc_write(HOST, USER, 200, mmc_buf + ODD, 2);
    default:
        (void)kw_dev_init(1);                           /* it does not count a device that is not there as a failure
                                                         * 없는 장치는 실패로 세지 않는다. */
        return kw_dev_is_ready(HOST) ? KW_OK : kw_dev_error(HOST);
    }
}

static void prepare(int job)
{
    if (job == ATTACH) {
        mmc_power_on('A');
        return;
    }
    if (kw_dev_state(HOST) != KW_DEV_READY || H->card.state != KW_EMMC_ST_READY || H->stuck != 0u)
        CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_put(USER, 100, 2, 5);
    mmc_fill(mmc_buf + ODD, 2, 6);
}

/* The next command is CMD0, and nobody can keep it from a device that has just got CMD23 when the controller fails.
 * 다음 명령은 CMD0이다. 컨트롤러가 실패할 때 막 CMD23을 받은 장치로 CMD0이 가는 것을 아무도 막을 수 없다. */
static void forgive(void)
{
    if (mmc_card.what != NULL && strcmp(mmc_card.what, "eMMC: a command between CMD23 and its transfer") == 0 &&
        mmc_card.violations == 1u && kw_sim_violations == 1u) {
        mmc_card.violations = kw_sim_violations = 0;
        mmc_card.what = NULL;
    }
}

/* How often the identification of the device was begun since the log is empty.
 * 로그를 비운 뒤 장치 식별을 시작한 횟수 */
static uint32_t starts(void)
{
    const uint32_t slow = mmc_hw_hz(400000);
    uint32_t i, n = 0, hz = mmc_card.before.hz;

    for (i = 0; i < mmc_card.nlog && i < EMMC_LOG_MAX; i++) {
        n += mmc_card.log[i].hz == slow && hz != slow;
        hz = mmc_card.log[i].hz;
    }
    return n;
}

/* The host as a call has to leave it, and it works again: at once, not only because the subsystem tries its restart twice.
 * 호출이 끝날 때 요구되는 호스트 상태를 확인하고 즉시 다시 동작하는지 본다. 서브시스템이 재시작을 두 번 시도해서만 동작하는
 * 경우는 안 된다. */
static int alive(int job)
{
    int r;

    if (H->lock.owner != NULL || !mmc_hw_idle())
        return 0;
    if (job == ATTACH) {
        memset(HOST->state, 0, sizeof *HOST->state);    /* a new probe, of a controller that nobody has reset
                                                         * 아무도 리셋하지 않은 컨트롤러를 다시 probe한다. */
        r = mmc_probe();
    } else {
        emmc_card_log_clear(&mmc_card);
        r = kw_emmc_restart(HOST);
        if (starts() > 1u)
            r = KW_EIO;
    }
    forgive();
    if (r != KW_OK || !mmc_sound())
        return 0;
    return kw_emmc_write(HOST, USER, 300, mmc_buf + ODD, 2) == KW_OK && mmc_holds(USER, 300, 2, 6) &&
           kw_emmc_read(HOST, USER, 300, mmc_back, 2) == KW_OK && mmc_same(mmc_back, 2, 6);
}

/* Places in the healthy run where a fault tells something new: every access, but in a row of accesses to one register, the data
 * port or a poll, only each sixteenth.
 * 정상 실행 중 오류를 넣어 새로운 정보를 얻을 수 있는 지점이다. 모든 접근을 시험하되 데이터 포트나 폴링처럼 한 레지스터를 연속
 * 접근하면 16번째마다 한 번만 시험한다. */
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

/* What masters the bus stops for good.
 * 버스 마스터가 완전히 멈춘다. */
static void fault(void *arg)
{
    if (KW_CFG_MMC_DMA)
        mmc_hw_stop_dma();
    mmc_shell_set(*(const int *)arg);
}

static void sweep(int job, int state)
{
    static int how;
    uint64_t start;
    uint32_t n, failed = 0, tried = 0, bad = 0;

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
        ok = r <= KW_OK && mmc_now_ms() - start < LONGEST_MS;
        failed += r != KW_OK;
        mmc_shell_set(SHELL_OPEN);
        if (H->stuck != 0u)
            ok = ok && KW_CFG_MMC_DMA && r != KW_OK && H->stuck == KW_MMC_STUCK_FENCED && !mmc_hw_running() && mmc_hw_idle() &&
                 H->lock.owner == NULL;
        else if (r != KW_OK || job != ATTACH)
            ok = ok && alive(job);
        if (!ok) {
            printf("  job %d, fault %d behind access %u of %u: %d after %u ms\n", job, state, n, places, r,
                   (unsigned)(mmc_now_ms() - start));
            bad++;
        }
    }
    CHECK(bad == 0u && failed >= tried / 2u);
}

static void test_dead_read(void) { sweep(READ, SHELL_DEAD); }
static void test_dead_write(void) { sweep(WRITE, SHELL_DEAD); }
static void test_dead_attach(void) { sweep(ATTACH, SHELL_DEAD); }
static void test_stuck_read(void) { sweep(READ, SHELL_STUCK); }
static void test_stuck_write(void) { sweep(WRITE, SHELL_STUCK); }
static void test_stuck_attach(void) { sweep(ATTACH, SHELL_STUCK); }

static void test_late_interrupt(void)
{
    uint32_t n, odd;

    CHECK(mmc_start('A') == KW_DEV_READY);
    for (n = 0; n <= SWEEP_DELAYS; n++)
        for (odd = 0; odd < 2u; odd++) {
            mmc_shell_irq_delay(n);
            mmc_fill(mmc_buf + odd, 2, n);
            CHECK(kw_emmc_write(HOST, USER, 40, mmc_buf + odd, 2) == KW_OK && mmc_holds(USER, 40, 2, n));
            CHECK(kw_emmc_read(HOST, USER, 40, mmc_back + odd, 2) == KW_OK && mmc_same(mmc_back + odd, 2, n));
        }
    mmc_shell_irq_delay(0);
    CHECK(mmc_sound() && mmc_card.commands[25] == 2u * (SWEEP_DELAYS + 1u) && mmc_card.commands[0] == 0u);     /* no repeat
         * 재시도 없음 */
}

MMC_SUITE_BEGIN(mmc_sweep)
    KW_TEST(test_late_interrupt)
    KW_TEST(test_dead_read)
    KW_TEST(test_dead_write)
    KW_TEST(test_dead_attach)
    KW_TEST(test_stuck_read)
    KW_TEST(test_stuck_write)
    KW_TEST(test_stuck_attach)
MMC_SUITE_END(mmc_sweep)

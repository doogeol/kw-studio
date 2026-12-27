/* The CPU time of threads, counted with the cycle counter of each core (DWT_CYCCNT): a thread that never waits gets the time
 * that nobody else takes, one that sleeps gets next to none, and a counter that starts again at 0 changes nothing.
 * 코어별 사이클 카운터(DWT_CYCCNT)로 스레드의 CPU 시간을 센다. 한 번도 기다리지 않는 스레드는 남이 쓰지 않은 시간을 모두 얻고
 * 잠드는 스레드는 거의 얻지 못한다. 카운터가 0부터 다시 시작해도 결과는 같다. */
#include "test_image.h"

#define DEMCR  (*(volatile uint32_t *)0xE000EDFCu)
#define CYCCNT (*(volatile uint32_t *)0xE0001004u)
#define TICKS  60u
#define WHOLE  (TICKS * 1000000u / KW_CFG_TICK_HZ)      /* the measured time in microseconds / 마이크로초 단위로 측정한 시간 */

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, busy_us, quiet_us, wrapped;

static kw_thread_t tmain, tbusy, tquiet;
static uint32_t smain[160], sbusy[96], squiet[128];

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

static void busy(void *arg)
{
    (void)arg;
    for (;;)
        if (CYCCNT < 0x80000000u)
            wrapped = 1;
}

static void quiet(void *arg)
{
    (void)arg;
    for (;;)
        (void)kw_thread_sleep(10);
}

static uint32_t time_of(kw_thread_t *t)
{
    kw_thread_info_t info;

    MUST(kw_thread_get_info(t, &info) == KW_OK);
    return (uint32_t)info.run_us;
}

static void main_thread(void *arg)
{
    uint32_t a, b;

    (void)arg;
    (void)kw_thread_sleep(15);                  /* both have been switched out: their times are of now, or nearly
                                                 * 둘 다 전환으로 실행을 멈췄으므로 시간 값은 현재 또는 거의 현재 기준이다 */
    a = time_of(&tbusy);
    b = time_of(&tquiet);
    (void)kw_thread_sleep(TICKS);
    busy_us = time_of(&tbusy) - a;
    quiet_us = time_of(&tquiet) - b;
    MUST(wrapped == 1u);
    MUST(busy_us > WHOLE - WHOLE / 8u && busy_us <= WHOLE + WHOLE / 32u);
    MUST(quiet_us > 0u && quiet_us < WHOLE / 16u);
    finish(0);
}

int main(void)
{
    const uint32_t core = 1u << (KW_CFG_NUM_CORES - 1u);        /* the last one: not that of the ticks, if there are two
                                                                 * 마지막 코어다. 둘이면 틱을 담당하지 않는 쪽이다 */

    DEMCR |= 1u << 24;
    CYCCNT = 0u - 30u * (KW_CFG_CPU_HZ / KW_CFG_TICK_HZ);       /* of core 0: wraps in the measured time
                                                                 * 코어 0의 카운터는 측정 시간 안에 0으로 돌아간다 */
    kw_kernel_init();
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, 1u);
    (void)kw_thread_create(&tbusy, "busy", busy, NULL, sbusy, sizeof(sbusy), 8, core);
    (void)kw_thread_create(&tquiet, "quiet", quiet, NULL, squiet, sizeof(squiet), 6, core);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

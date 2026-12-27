/* A blocking call must not rely on the inter-processor interrupt of another core having arrived: thread `tg` (core 1)
 * gives two semaphores of core 0 in quick succession, so core 0 blocks again while a reschedule request for it is still
 * on its way. Run with a late interrupt (run_checks.py ... ipi=<steps>). Exit code: bit 0 a take returned without a
 * give, bit 1 a thread stayed blocked.
 * With a third core: it calls a function on core 0 all the time, so that its requests meet those of core 1 in every phase
 * of the handler there. Core 1 asks for nothing more until a call has come to its end: otherwise its next request would
 * hide that one has been lost. Bit 0: a call took too long, too.
 * 블로킹 호출은 다른 코어의 프로세서 간 인터럽트가 이미 도착했다고 가정하면 안 된다. 코어 1의 스레드 `tg`가 코어 0의 세마포어
 * 두 개를 연달아 줘서 코어 0은 재스케줄 요청이 도착하기 전에 다시 블로킹된다. 인터럽트를 지연시켜 실행한다(run_checks.py ...
 * ipi=<steps>). 종료 코드의 비트 0은 give 없이 take가 복귀했음을, 비트 1은 스레드가 계속 블로킹됐음을 뜻한다. 세 번째 코어가
 * 있으면 코어 0에 계속 함수를 호출해 핸들러의 모든 단계에서 코어 1의 요청과 겹치게 한다. 코어 1은 호출이 끝날 때까지 더
 * 요청하지 않는다. 다음 요청이 이전 요청의 유실을 감출 수 있기 때문이다. 호출이 너무 오래 걸려도 비트 0을 설정한다. */
#include "test_image.h"

KW_USED volatile uint32_t rounds, woken;        /* both threads of core 0 have run / 코어 0의 두 스레드가 모두 실행됐다 */
#if KW_CFG_NUM_CORES > 2
KW_USED volatile uint32_t calls;                /* made and answered / 요청과 응답이 끝났다 */
static volatile uint32_t called;
#define CALLS 6000u
static kw_thread_t tc;
static uint32_t stc[128];
#endif

static volatile uint32_t takes, gives, bad;
static kw_sem_t s, u;
static kw_thread_t t0, tu, tg;
static uint32_t st0[128], stu[128], stg[128];

FATAL_ENDS_THE_RUN

static void spin(uint32_t n)
{
    for (; n; n--)
        __asm volatile("nop");
}

static void f0(void *arg)
{
    (void)arg;
    for (;;) {
        if (kw_sem_take(&s, KW_FOREVER) != KW_OK || takes >= gives)
            bad++;
        else
            takes++;
    }
}

static void fu(void *arg)
{
    (void)arg;
    for (;;) {
        (void)kw_sem_take(&u, KW_FOREVER);
        woken++;
    }
}

#if KW_CFG_NUM_CORES > 2
static void count(void *arg)
{
    (void)arg;
    called++;
}

static void fc(void *arg)
{
    (void)arg;
    while (calls < CALLS) {
        if (kw_smp_call(1u, count, NULL) != KW_OK || called != calls + 1u)
            bad++;
        calls++;
        spin(calls % 61u);
    }
    for (;;)
        (void)kw_thread_sleep(100);
}
#endif

static void fg(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < 3000u; i++) {
        gives++;
        (void)kw_sem_give(&s);
        spin(i & 127u);
        (void)kw_sem_give(&u);                  /* wakes the more urgent thread of core 0
                                                 * 코어 0에서 우선순위가 더 높은 스레드를 깨운다 */
        spin(60u + (i & 31u));
#if KW_CFG_NUM_CORES > 2
        {
            uint32_t before = calls, n;

            for (n = 0; n < 20000u && calls == before && before < CALLS; n++) { }
            if (n == 20000u)
                finish(1);
        }
#endif
        rounds++;
    }
    for (i = 0; i < 400u && takes < gives && !bad; i++)
        (void)kw_thread_sleep(1);
#if KW_CFG_NUM_CORES > 2
    while (calls < CALLS)
        (void)kw_thread_sleep(1);
#endif
    finish((bad ? 1u : 0u) | (takes < gives ? 2u : 0u));
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&s, 0, 0);
    kw_sem_init(&u, 0, 0);
    (void)kw_thread_create(&t0, "t0", f0, NULL, st0, sizeof(st0), 8, 1u);
    (void)kw_thread_create(&tu, "tu", fu, NULL, stu, sizeof(stu), 6, 1u);
    (void)kw_thread_create(&tg, "tg", fg, NULL, stg, sizeof(stg), 5, 2u);
#if KW_CFG_NUM_CORES > 2
    (void)kw_thread_create(&tc, "call", fc, NULL, stc, sizeof(stc), 5, 4u);
#endif
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

/* After kw_arch_irq_disable() + kw_arch_irq_sync() from another core no handler of the line starts or still runs. Thread
 * `ta` (core 1) enables, disables and syncs the line again and again while the runner pends it all the time and ordinary
 * reschedule requests keep the IPI handler of core 0 busy (run_checks.py ... line=<gap>).
 *
 * v_late: a handler ran to its end after a sync. Without the driver core the handler is the one here and sees more:
 * v_start: it started, v_end: it still ran. v_alone: it ran long after a disable without a sync. All must stay 0.
 *
 * With MOVES the thread goes to the interrupt core between the disable and the sync, faster than its request, which the
 * runner holds back (ipi=<steps>): the sync then has to serve the request itself.
 * 다른 코어에서 kw_arch_irq_disable()과 kw_arch_irq_sync()를 차례로 호출한 뒤에는 이 라인의 핸들러가 새로 시작되거나 계속
 * 실행되면 안 된다. 코어 1의 스레드 `ta`가 라인을 반복해 켜고 끄고 동기화한다. 한편 실행기는 계속 라인에 요청을 걸고 일반
 * 재스케줄 요청으로 코어 0의 IPI 핸들러를 바쁘게 한다(run_checks.py ... line=<gap>). v_late는 동기화 뒤에 핸들러가 실행을
 * 마쳤음을 뜻한다. 드라이버 코어가 없으면 여기의 핸들러로 더 자세히 본다. v_start는 새로 시작한 경우, v_end는 여전히 실행
 * 중이던 경우다. v_alone은 동기화 없이 비활성화한 뒤 한참 지나서 실행한 경우다. 모두 0이어야 한다. MOVES를 쓰면 실행기가
 * 요청을 지연시키는 동안(ipi=<steps>) 스레드가 비활성화와 동기화 사이에 요청보다 먼저 인터럽트 코어로 이동한다. 이때는 동기화
 * 호출이 요청을 직접 처리해야 한다. */
#include "test_image.h"

#ifdef MOVES
#define ROUNDS 300u
#else
#define ROUNDS 3000u
#endif
#define HANDLER_TURNS 40u

KW_USED volatile uint32_t v_start, v_end, v_late, v_alone, rounds, served;

static volatile uint32_t gone, woken;
static kw_sem_t k;
static kw_thread_t ta, tk;
static uint32_t sa[160], sk[128];

FATAL_ENDS_THE_RUN

static void spin(uint32_t n)
{
    for (; n; n--)
        __asm volatile("nop");
}

#if KW_CFG_DRIVER_MODEL                 /* the driver core masks and counts a line that nobody serves
                                         * 아무도 처리하지 않는 라인을 드라이버 코어가 마스킹하고 횟수를 센다 */
#include <kw/device.h>
static uint32_t line_runs(void) { return *(volatile uint32_t *)&kw_irq_spurious; }
#else
static volatile uint32_t runs;
static uint32_t line_runs(void) { return runs; }
void kw_irq_dispatch(uint32_t line)
{
    if (line != TEST_LINE)
        finish(0xE002);
    if (gone)
        v_start++;
    spin(HANDLER_TURNS);
    if (gone)
        v_end++;
    runs++;
}
#endif

static void fk(void *arg)
{
    (void)arg;
    for (;;) {
#ifdef MOVES
        kw_thread_yield();                      /* core 0 looks for threads without being asked
                                                 * 코어 0이 요청 없이 스레드를 찾는다 */
#else
        (void)kw_sem_take(&k, KW_FOREVER);
        woken++;
#endif
    }
}

static void fa(void *arg)
{
    uint32_t i, n;

    (void)arg;
    for (i = 0; i < ROUNDS; i++) {
        gone = 0;
        kw_arch_mb();
        if (kw_arch_irq_enable(TEST_LINE, 1) != KW_OK)
            finish(0xE001);
        spin(i % 97u);
        (void)kw_sem_give(&k);                  /* an ordinary reschedule request for core 0
                                                 * 코어 0에 보내는 일반 재스케줄 요청 */
        spin(i % 31u);
        kw_arch_irq_disable(TEST_LINE);         /* what the driver core does before remove()
                                                 * remove() 전에 드라이버 코어가 하는 일 */
#ifdef MOVES
        (void)kw_thread_migrate(NULL, 0);
#endif
        kw_arch_irq_sync(TEST_LINE);
        gone = 1;                               /* remove(), then the memory of the driver goes
                                                 * remove() 후 드라이버 메모리가 사라진다 */
        kw_arch_mb();
        n = line_runs();
        spin(300u);
        if (line_runs() != n)
            v_late++;
#ifdef MOVES
        (void)kw_thread_migrate(NULL, 1);
#endif
        rounds++;
    }
    served = line_runs();
    gone = 0;
    for (i = 0; i < 20u; i++) {
        (void)kw_arch_irq_enable(TEST_LINE, 1);
        spin(1000u);
        kw_arch_irq_disable(TEST_LINE);
        spin(5000u);                            /* The interrupt core has had time to serve the request. Not less: its handlers
                                                 * of the line take nearly all of its time and keep the request waiting.
                                                 * 인터럽트 코어가 요청을 처리할 시간을 충분히 줬다. 라인 핸들러가 거의 모든
                                                 * 시간을 써서 요청을 기다리게 하므로 이보다 줄이면 안 된다. */
        n = line_runs();
        spin(1000u);
        if (line_runs() != n)
            v_alone++;
    }
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&k, 0, 0);
    (void)kw_thread_create(&ta, "ta", fa, NULL, sa, sizeof(sa), 5, 2u);
    (void)kw_thread_create(&tk, "tk", fk, NULL, sk, sizeof(sk), 6, 1u);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

/* Same binary sources, two DTs. Count real IPI and PendSV entries without adding probes to the kernel.
 * 같은 소스를 두 DT로 빌드한다. 커널에 계측 코드를 넣지 않고 실제 IPI와 PendSV 진입 횟수를 센다. */
#include "../kernel/test_image.h"

#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)
#define ROUNDS 256u
#define WAITER 7u
#define IDLE 13u

static kw_thread_t control, remote;
static uint32_t control_stack[192], remote_stack[144];
static kw_sem_t bell;
static uint32_t ipis[16], swaps[16], completed, callbacks;

KW_USED uint32_t call_ipis, call_swaps, work_ipis, work_swaps, wake_ipis, wake_cycles, total_cycles;

FATAL_ENDS_THE_RUN

void *__real_kw_sched_swap(void *sp);
void *__wrap_kw_sched_swap(void *sp);
void __real_kw_ipi_isr(void);
void __wrap_kw_ipi_isr(void);

void *__wrap_kw_sched_swap(void *sp)
{
    uint32_t c = kw_arch_core_id();
    kw_arch_store(&swaps[c], swaps[c] + 1u);
    return __real_kw_sched_swap(sp);
}

void __wrap_kw_ipi_isr(void)
{
    uint32_t c = kw_arch_core_id();
    __real_kw_ipi_isr();
    kw_arch_store(&ipis[c], ipis[c] + 1u);
}

/* Read the down-counter on the tick CPU at both ends. Compare virtual time only at the same icount shift.
 * 틱 코어에서 시작과 끝에 하향 카운터를 읽는다. 같은 icount shift의 가상 시간만 비교한다. */
static uint32_t now(void)
{
    uint32_t tick, value, reload = KW_CFG_CPU_HZ / KW_CFG_TICK_HZ;
    do {
        tick = (uint32_t)kw_tick_get();
        value = *(volatile uint32_t *)0xE000E018u;
    } while (tick != (uint32_t)kw_tick_get());
    return tick * reload + (reload - 1u - value);
}

static void callback(void *arg)
{
    (void)arg;
    MUST(kw_arch_core_id() == IDLE && kw_arch_in_isr());
    ++callbacks;
}

static void wait_for_sleep(void)
{
    int asleep;
    do {
        kw_key_t key = kw_lock();
        asleep = remote.state == KW_ST_BLOCKED && remote.cpu == KW_CPU_NONE;
        kw_unlock(key);
    } while (!asleep);
}

static void wakee(void *arg)
{
    uint32_t i;
    (void)arg;
    for (i = 1; i <= ROUNDS; i++) {
        MUST(kw_sem_take(&bell, KW_FOREVER) == KW_OK);
        kw_arch_store(&completed, i);
    }
}

static void run(void *arg)
{
    uint32_t base_ipi, base_swap, begin, t, i;
    (void)arg;
    MUST(kw_core_id() == KW_CFG_TICK_CORE);
    while (kw_cores_online() != 0xFFFFu)
        kw_arch_cpu_relax();
    wait_for_sleep();
    kw_thread_sleep(2);

    base_ipi = kw_arch_load(&ipis[IDLE]);
    base_swap = kw_arch_load(&swaps[IDLE]);
    for (i = 0; i < ROUNDS; i++)
        MUST(kw_smp_call(KW_CORE(IDLE), callback, NULL) == KW_OK);
    kw_thread_sleep(2);
    call_ipis = kw_arch_load(&ipis[IDLE]) - base_ipi;
    call_swaps = kw_arch_load(&swaps[IDLE]) - base_swap;
    MUST(callbacks == ROUNDS && call_ipis == ROUNDS);

    /* Leave the device line disabled. Only the remote pending operation can run on the idle CPU.
     * 장치 라인을 비활성 상태로 두어 유휴 코어가 원격 pending 요청만 처리하도록 한다. */
    base_ipi = kw_arch_load(&ipis[IDLE]);
    base_swap = kw_arch_load(&swaps[IDLE]);
    for (i = 1; i <= ROUNDS; i++) {
        kw_arch_irq_pend(IDLE);
        while (kw_arch_load(&ipis[IDLE]) - base_ipi < i)
            kw_arch_cpu_relax();
    }
    kw_thread_sleep(2);
    work_ipis = kw_arch_load(&ipis[IDLE]) - base_ipi;
    work_swaps = kw_arch_load(&swaps[IDLE]) - base_swap;
    MUST(work_ipis == ROUNDS);
#if KW_IPI_PACKETS
    MUST(!call_swaps && !work_swaps);
#else
    MUST(call_swaps && work_swaps);
#endif

    base_ipi = kw_arch_load(&ipis[WAITER]);
    begin = now();
    for (i = 1; i <= ROUNDS; i++) {
        wait_for_sleep();
        t = now();
        MUST(kw_sem_give(&bell) == KW_OK);
        while (kw_arch_load(&completed) != i)
            kw_arch_cpu_relax();
        wake_cycles += now() - t;
    }
    total_cycles = now() - begin;
    wake_ipis = kw_arch_load(&ipis[WAITER]) - base_ipi;
    MUST(wake_ipis == ROUNDS && wake_cycles && total_cycles >= wake_cycles);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&bell, 0, 1);
    MUST(kw_thread_create(&control, "measure", run, NULL, control_stack, sizeof control_stack, 2, KW_CORE(0)) == KW_OK);
    MUST(kw_thread_create(&remote, "wait", wakee, NULL, remote_stack, sizeof remote_stack, 2, KW_CORE(WAITER)) == KW_OK);
    MUST(kw_arch_start_secondaries() == 0xFFFFu);
    kw_kernel_start();
    return 0;
}

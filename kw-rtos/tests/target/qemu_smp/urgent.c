/* A priority-0 thread keeps CPU 7 busy. Only a one-shot request can run the
 * lowest-priority thread. Test from a thread, an ISR, and another CPU.
 * 코어 7을 우선순위 0 스레드가 점유한다. 최하위 스레드는 긴급 요청으로만 실행된다.
 * 같은 코어의 스레드와 IRQ, 다른 코어에서 각각 요청한다. */
#include "../kernel/test_image.h"

#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)
#define CPU 7u
static kw_thread_t judge, target, sender, spare;
static uint32_t stacks[4][256], request, release, start_us;
KW_USED uint32_t phase, irq, remote, ticks, elapsed_us;
KW_USED uint32_t grants, missed, missed_us, missed_ticks;
static uint32_t accounted;
FATAL_ENDS_THE_RUN

#ifdef STALL_DISPATCH
/* Stop after the third dispatch, before returning from PendSV. The pending
 * SysTick must end the grant on wall time, without charging the old tick.
 * 세 번째 전환에서 PendSV를 빠져나가기 전에 정지한다. 이전 틱 차감 없이 만료해야 한다. */
void *__real_kw_sched_swap(void *sp);
void *__wrap_kw_sched_swap(void *sp);

void *__wrap_kw_sched_swap(void *sp)
{
    void *next = __real_kw_sched_swap(sp);
    if (kw_arch_core_id() == CPU && kw_current() == &target && target.switches == 3u) {
        uint32_t start = kw_cpu_ptr(CPU)->urgent_start;
        while (kw_board_time_us32() - start < 2150u)
            kw_arch_cpu_relax();
    }
    return next;
}
#endif

/* A busy MT host can stop this vCPU even before the first instruction.
 * Require proof of a real dispatch and expiration. Only the test controller
 * may issue one fresh request to finish the scenario. icount expects none
 * except in the explicit stall case. A missing switch or early loss fails.
 * 호스트가 코어를 멈출 수 있다. 실제 전환과 만료를 입증한 경우에만 시험 코드가
 * 새 요청을 한 번 보낸다. 전환 누락이나 조기 반납은 실패로 처리한다. */
static void check_grant(uint32_t step, int state)
{
    struct kw_cpu *cpu = kw_cpu_ptr(CPU);
    for (;;) {
        uint32_t used = (uint32_t)target.run_ticks - accounted;
        uint32_t age = kw_board_time_us32() - cpu->urgent_start;
        accounted = (uint32_t)target.run_ticks;
        grants++;
        MUST(target.switches == grants && target.prio == KW_PRIO_LOWEST);
        MUST(!cpu->urgent && !cpu->urgent_left);
        MUST(used <= KW_CFG_TICK_HZ / 500u);
        if (phase == step && kw_thread_state(&target) == state) {
            if (step == 3u)
                MUST(used == KW_CFG_TICK_HZ / 500u || age >= 2000u);
            return;
        }
        MUST(!missed && (phase + 1u == step || phase == step));
        MUST(kw_thread_state(&target) == KW_THREAD_READY);
        missed = step;
        missed_us = age;
        missed_ticks = used;
        MUST(used == KW_CFG_TICK_HZ / 500u || age >= 2000u);
        MUST(kw_thread_preempt_once(&target) == KW_OK);
    }
}

static void low(void *arg)
{
    (void)arg;
    MUST(kw_arch_core_id() == CPU && target.prio == KW_PRIO_LOWEST);
    MUST(kw_thread_preempt_once(&spare) == KW_EBUSY);
    /* Publish phase 1 and request the yield before a pending tick can intervene.
     * 1단계 기록과 양보 요청 사이에 틱이 끼지 않도록 한다. */
    kw_key_t key = kw_arch_irq_save();
    phase = 1;
    kw_thread_yield();
    kw_arch_irq_restore(key);
    MUST(irq == 1);
    phase = 2;
    MUST(kw_thread_notify_wait(1, KW_FOREVER, NULL) == KW_OK);

    start_us = (uint32_t)kw_time_us();
    ticks = (uint32_t)target.run_ticks;
    phase = 3;
    while (!kw_arch_load(&release))
        kw_arch_cpu_relax();
    phase = 4;
    MUST(kw_thread_suspend(NULL) == KW_OK);
    phase = 5;
}

void kw_irq_dispatch(uint32_t line)
{
    MUST(line == CPU && kw_arch_core_id() == CPU && kw_arch_in_isr());
    irq++;
    MUST(kw_thread_preempt_once(&target) == KW_OK);
}

static void send(void *arg)
{
    (void)arg;
    while (!kw_arch_load(&request))
        kw_arch_cpu_relax();
    MUST(kw_thread_preempt_once(&target) == KW_OK);
    kw_arch_store(&remote, 1);
}

static void unexpected(void *arg)
{
    (void)arg;
    finish(__LINE__);
}

static void run(void *arg)
{
    (void)arg;
    MUST(kw_thread_preempt_once(NULL) == KW_EINVAL);
    MUST(kw_thread_preempt_once(&target) == KW_EINVAL);
    MUST(kw_thread_create(&target, "render", low, NULL, stacks[1], sizeof stacks[1],
                          KW_PRIO_LOWEST, KW_CORE(CPU)) == KW_OK);
    MUST(kw_thread_create(&spare, "spare", unexpected, NULL, stacks[3], sizeof stacks[3],
                          2, KW_CORE(CPU)) == KW_OK);
    kw_sched_lock();
    MUST(kw_thread_preempt_once(&target) == KW_OK);
    MUST(kw_thread_preempt_once(&target) == KW_EBUSY);
    MUST(kw_thread_suspend(&target) == KW_OK);
    MUST(kw_thread_preempt_once(&target) == KW_EAGAIN);
    MUST(kw_thread_preempt_once(&spare) == KW_OK);
    MUST(kw_thread_abort(&spare) == KW_OK);
    MUST(kw_thread_create(&spare, "again", unexpected, NULL, stacks[3], sizeof stacks[3],
                          2, KW_CORE(CPU)) == KW_OK);
    MUST(kw_thread_resume(&target) == KW_OK);
    MUST(kw_thread_preempt_once(&target) == KW_OK);
    MUST(!phase);
    kw_sched_unlock();
    check_grant(1, KW_THREAD_READY);
    MUST(kw_thread_abort(&spare) == KW_OK);

    MUST(kw_arch_irq_enable(CPU, 1) == KW_OK);
    kw_arch_irq_pend(CPU);
    while (!kw_arch_load(&irq))
        kw_arch_cpu_relax();
    check_grant(2, KW_THREAD_BLOCKED);
    MUST(kw_thread_preempt_once(&target) == KW_EAGAIN);
    MUST(kw_thread_notify(&target, 1) == KW_OK);
    /* PendSV wins a tie with SysTick. The old pending tick must not cost
     * the resumed thread its first period, even with round robin disabled.
     * PendSV와 동시에 대기한 이전 틱을 새 실행의 몫에서 빼지 않는다. */
    kw_key_t key = kw_arch_irq_save();
    *(volatile uint32_t *)0xE000ED04u = 1u << 26; /* PENDSTSET */
    MUST(kw_thread_preempt_once(&target) == KW_OK);
    kw_arch_irq_restore(key);
    check_grant(3, KW_THREAD_READY);
    elapsed_us = (uint32_t)kw_time_us() - start_us;
    ticks = (uint32_t)target.run_ticks - ticks;
    kw_arch_store(&release, 1);
    kw_arch_store(&request, 1);
    while (!kw_arch_load(&remote) || kw_arch_load(&target.switches) == grants)
        kw_arch_cpu_relax();
    check_grant(4, KW_THREAD_SUSPENDED);
    MUST(kw_thread_resume(&target) == KW_OK);
    MUST(kw_thread_preempt_once(&target) == KW_OK);
    check_grant(5, KW_THREAD_DEAD);
    MUST(kw_thread_join(&target, KW_NO_WAIT) == KW_OK);
    MUST(kw_thread_preempt_once(&target) == KW_EINVAL);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_thread_create(&judge, "busy", run, NULL, stacks[0], sizeof stacks[0], 0, KW_CORE(CPU)) == KW_OK);
    MUST(kw_thread_create(&sender, "ipi", send, NULL, stacks[2], sizeof stacks[2], 1, KW_CORE(0)) == KW_OK);
    MUST(kw_arch_start_secondaries() == KW_CORE_MASK_ALL);
    kw_kernel_start();
    return 0;
}

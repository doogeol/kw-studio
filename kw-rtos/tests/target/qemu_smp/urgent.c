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
FATAL_ENDS_THE_RUN

static void low(void *arg)
{
    (void)arg;
    MUST(kw_arch_core_id() == CPU && target.prio == KW_PRIO_LOWEST);
    MUST(kw_thread_preempt_once(&spare) == KW_EBUSY);
    phase = 1;
    kw_thread_yield();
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
    MUST(phase == 1 && target.prio == KW_PRIO_LOWEST);
    MUST(kw_thread_abort(&spare) == KW_OK);

    MUST(kw_arch_irq_enable(CPU, 1) == KW_OK);
    kw_arch_irq_pend(CPU);
    while (!kw_arch_load(&irq))
        kw_arch_cpu_relax();
    MUST(phase == 2 && kw_thread_preempt_once(&target) == KW_EAGAIN);
    MUST(kw_thread_notify(&target, 1) == KW_OK);
    MUST(kw_thread_preempt_once(&target) == KW_OK);
    elapsed_us = (uint32_t)kw_time_us() - start_us;
    ticks = (uint32_t)target.run_ticks - ticks;
    MUST(phase == 3 && target.prio == KW_PRIO_LOWEST);
    MUST(kw_thread_state(&target) == KW_THREAD_READY);
    kw_arch_store(&release, 1);
    kw_arch_store(&request, 1);
    while (!kw_arch_load(&remote) || kw_thread_state(&target) != KW_THREAD_SUSPENDED)
        kw_arch_cpu_relax();
    MUST(phase == 4);
    MUST(kw_thread_resume(&target) == KW_OK);
    MUST(kw_thread_preempt_once(&target) == KW_OK);
    MUST(phase == 5 && kw_thread_join(&target, KW_NO_WAIT) == KW_OK);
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

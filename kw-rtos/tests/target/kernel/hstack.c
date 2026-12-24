/* How deep the handlers of the kernel go on the handler stack: device lines of three priorities, the tick with two timers
 * and the inter-processor interrupt, all of which call the kernel as drivers and applications do, and threads that make it
 * switch. The runner follows every instruction (tests/emu/kernel/run_stack.py). */
#include "test_image.h"
#include <kw/drv_arch.h>
#include <kw/kw_work.h>

#define LINES 3u                        /* of lines.overlay.dts: FIRST_LINE + n has priority n */
#define FIRST_LINE KW_DT_LINE0_IRQ
#define ROUNDS 400u

/* The runner reads these. */
KW_USED volatile uint32_t handled[LINES], ticks_seen, worked, rounds;

static kw_sem_t sem;
static kw_workq_t wq;
static kw_work_t work;
static kw_timer_t once, periodic;
static uint32_t items[4];
static kw_msgq_t queue;
static kw_thread_t taker, reader, tmain;
static uint32_t staker[128], sreader[128], smain[160], swq[160];

FATAL_ENDS_THE_RUN

/* What a handler may ask of the kernel; none of it waits. */
static void ask(uint32_t n)
{
    (void)kw_sem_give(&sem);
    (void)kw_msgq_send(&queue, &n, 0);
    (void)kw_work_submit(&wq, &work);
    (void)kw_timer_start(&once, 1u + n, 0);
}

int kw_soc_irq(uint32_t line)
{
    if (line - FIRST_LINE >= LINES)
        return 0;
    ask(line - FIRST_LINE);
    handled[line - FIRST_LINE]++;
    return 1;
}

static void on_time(void *arg)
{
    ask((uint32_t)(uintptr_t)arg);
    ticks_seen++;
}

static void do_work(kw_work_t *w) { (void)w; worked++; }

static void take(void *arg)
{
    (void)arg;
    for (;;)
        (void)kw_sem_take(&sem, KW_FOREVER);
}

static void read(void *arg)
{
    uint32_t item;

    (void)arg;
    for (;;)
        (void)kw_msgq_recv(&queue, &item, 3);
}

static void main_thread(void *arg)
{
    uint32_t n;

    (void)arg;
    for (n = 0; n < LINES; n++)
        if (kw_arch_irq_enable(FIRST_LINE + n, n) != KW_OK)
            finish(0xE001);
    (void)kw_timer_start(&periodic, 1, 2);
    for (; rounds < ROUNDS; rounds++) {
        (void)kw_sem_give(&sem);
        if (rounds % 8u == 0)
            (void)kw_thread_sleep(1);
    }
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&sem, 0, 0);
    kw_msgq_init(&queue, items, sizeof(items[0]), 4);
    kw_work_init(&work, do_work);
    kw_timer_init(&once, on_time, (void *)0);
    kw_timer_init(&periodic, on_time, (void *)1);
    (void)kw_workq_start(&wq, "wq", swq, sizeof(swq), 4, KW_AFFINITY_ANY);
    (void)kw_thread_create(&taker, "take", take, NULL, staker, sizeof(staker), 5, KW_AFFINITY_ANY);
    (void)kw_thread_create(&reader, "read", read, NULL, sreader, sizeof(sreader), 6, KW_AFFINITY_ANY);
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 7, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

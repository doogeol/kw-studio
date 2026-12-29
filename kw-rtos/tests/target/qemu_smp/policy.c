/* Two equal threads per core, created before any CPU goes online. The first
 * cannot make progress until the other gets a slice. Only an explicit request
 * may move either thread, even after sleep and yield.
 * 부팅 전에 만든 같은 우선순위의 두 스레드를 코어마다 배치한다. 첫 스레드는 짝이
 * 실행돼야 진행한다. 양보와 수면 후에도 명시적인 요청으로만 코어를 바꾼다. */
#include "../kernel/test_image.h"

#define MUST(c) do { if (!(c)) finish(__LINE__); } while (0)
#define N (2u * KW_CFG_NUM_CORES)
static kw_thread_t workers[N], judge;
static uint32_t stacks[N][160], judge_stack[192];
static uint32_t home[N], first[N], partner[N], started[N];
KW_USED uint32_t load[KW_CFG_NUM_CORES], stable, moved, slice_us, tick_cycles;
FATAL_ENDS_THE_RUN

static void worker(void *arg)
{
    uint32_t id = (uint32_t)(uintptr_t)arg;
    uint32_t i, c = kw_arch_core_id();

    MUST(c == home[id]);
    uint32_t cycles = *(volatile uint32_t *)0xE000E014u + 1u;   /* SysTick reload / 시스틱 리로드 */
    MUST(KW_CFG_CPU_HZ == 150000000u && cycles == 150000u);
    if (!id)
        tick_cycles = cycles;
    kw_arch_store(&started[id], 1);
    while (!kw_arch_load(&started[partner[id]]))
        kw_arch_cpu_relax();
    for (i = 0; i < 5; ++i) {
        kw_thread_yield();
        MUST(kw_arch_core_id() == c);
        MUST(kw_thread_sleep(1) == KW_OK);
        MUST(kw_arch_core_id() == c);
    }
    MUST(workers[id].migrations == 0);
    if (!id) {
        c = (c + 5u) % KW_CFG_NUM_CORES;
        MUST(kw_thread_migrate(NULL, c) == KW_OK);
        MUST(kw_thread_sleep(2) == KW_OK);
        MUST(kw_arch_core_id() == c && workers[id].migrations == 1);
        moved = 1;
    }
    MUST(kw_thread_get_affinity(&workers[id]) == KW_CORE(c));
}

/* A pending SysTick at exception return is older than the selected thread.
 * Leave only this tick pending so the test is independent of host speed.
 * 전환 전에 대기한 틱 하나만 남겨 둔다. 호스트 속도와 무관하게 첫 실행 기회를 확인한다. */
static kw_thread_t newcomer;
static uint32_t new_stack[160];
KW_USED uint32_t first_turn;

static void first_run(void *arg)
{
    (void)arg;
    MUST(newcomer.switches == 1u && newcomer.run_ticks == 0u);
    kw_arch_store(&first_turn, 1u);
}

static void check_first_turn(void)
{
    const uint32_t pending = (1u << 26) | (1u << 28);
    volatile uint32_t *const systick = (volatile uint32_t *)0xE000E010u;
    volatile uint32_t *const icsr = (volatile uint32_t *)0xE000ED04u;
    kw_key_t key = kw_arch_irq_save();
    uint32_t control = *systick;

    *systick = 0;
    MUST(kw_thread_create(&newcomer, "new", first_run, NULL, new_stack, sizeof new_stack, 1, KW_CORE(0)) == KW_OK);
    *icsr = 1u << 26;                         /* PENDSTSET */
    kw_thread_yield();                        /* PENDSVSET */
    MUST((*icsr & pending) == pending);
    kw_arch_irq_restore(key);
    MUST(kw_arch_load(&first_turn) == 1u);
    *systick = control;
}

static void run(void *arg)
{
    uint32_t i;
    (void)arg;
    for (i = 0; i < N; ++i) {
        MUST(kw_thread_join(&workers[i], KW_FOREVER) == KW_OK);
        stable++;
    }
    check_first_turn();
    finish(0);
}

int main(void)
{
    uint32_t i, mask;
    kw_kernel_init();
    slice_us = (1000000u / KW_CFG_TICK_HZ) * KW_CFG_TIME_SLICE_TICKS;
    for (i = 0; i < N; ++i) {
        MUST(kw_thread_create(&workers[i], "pair", worker, (void *)(uintptr_t)i, stacks[i],
                              sizeof stacks[i], 2, KW_AFFINITY_ANY) == KW_OK);
        mask = kw_thread_get_affinity(&workers[i]);
        MUST(mask && !(mask & (mask - 1u)));
        home[i] = (uint32_t)__builtin_ctz(mask);
        if (!load[home[i]]++)
            first[home[i]] = i;
        else {
            MUST(load[home[i]] == 2);
            partner[i] = first[home[i]];
            partner[partner[i]] = i;
        }
    }
    MUST(kw_thread_create(&judge, "judge", run, NULL, judge_stack, sizeof judge_stack, 1, KW_CORE(0)) == KW_OK);
    MUST(kw_arch_start_secondaries() == KW_CORE_MASK_ALL);
    kw_kernel_start();
    return 0;
}

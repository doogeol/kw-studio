/* Two promises of kw/kw.h at their ends. A thread with the least stack, KW_ARCH_STACK_MIN_WORDS, runs and is switched away
 * from by the tick, whatever the alignment of that stack, with a stack guard and with FP registers in use as well; when it
 * is removed for a fault of its own, that ends it. And kw_busy_wait() takes any number of microseconds.
 * kw/kw.h가 보장하는 두 조건의 경계를 시험한다. 스택 크기가 최솟값 KW_ARCH_STACK_MIN_WORDS인 스레드도 정렬과 관계없이 실행되고
 * 틱에 의해 전환된다. 스택 가드와 FP 레지스터를 쓸 때도 같다. 자체 폴트로 제거되면 해당 스레드가 끝난다. kw_busy_wait()는 어떤
 * 마이크로초 값도 받을 수 있다. */
#include "test_image.h"
#include <kw/kw_fault.h>

#define LEAST  KW_ARCH_STACK_MIN_WORDS
#define PLACES 65u                              /* words by which the stack moves: more than any alignment of a guard
                                                 * 스택을 옮기는 워드 수로 어떤 가드의 정렬 단위보다도 크다 */

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, stacks_ok, killed, returned;

static volatile uint32_t turns, passed, wanted_fault;
static kw_thread_t tleast, tother, tmain;
static uint32_t m[1u + PLACES + LEAST + 1u] TEST_STACK;
static uint32_t sother[LEAST + 64u] TEST_STACK, smain[LEAST + 160u] TEST_STACK;

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

FATAL_ENDS_THE_RUN

int kw_fault_hook(const kw_fault_info_t *f)
{
    if (f->thread != &tleast || !wanted_fault || f->stack_overflow)
        finish(0xE001);
    return KW_FAULT_KILL_THREAD;
}

/* In a thread by itself, with nothing on its stack but the return address into the kernel: three ticks long.
 * 스택에 커널로 돌아갈 주소만 둔 별도 스레드에서 세 틱 동안 실행한다. */
static void least(void *arg)
{
    uint32_t until = turns + 3u;

    (void)arg;
#if KW_CFG_FPU
    __asm volatile("vmov s0, %0\n vmov s16, %0" : : "r"(until) : "s0", "s16");
#endif
    while ((int32_t)(turns - until) < 0) { }
    if (wanted_fault)
        __asm volatile("udf #0");
    passed = 1;
}

/* The same priority: the end of every time slice is a switch between the two.
 * 우선순위가 같아 매 시간 할당량이 끝날 때마다 두 스레드가 교대한다. */
static void other(void *arg)
{
    uint32_t last = 0;

    (void)arg;
    for (;;) {
        uint32_t now = (uint32_t)kw_tick_get();

        if (now != last)
            turns++;
        last = now;
    }
}

static void waits_long(void *arg)
{
    (void)arg;
    kw_busy_wait((uint32_t)(0x100000000u / (KW_CFG_CPU_HZ / 1000000u)) + 1u);      /* the cycles do not fit 32 bits
         * 사이클 수가 32비트에 들어가지 않는다 */
    returned = 1;
}

static void main_thread(void *arg)
{
    uint32_t i, place;

    (void)arg;
    for (wanted_fault = 0; wanted_fault < 2u; wanted_fault++) {
        for (place = 0; place < PLACES; place++) {
            uint32_t *stack = m + 1u + place;

            for (i = 0; i < sizeof(m) / sizeof(m[0]); i++)
                m[i] = 0x5A5A5A5Au;
            passed = 0;
            MUST(kw_thread_create(&tleast, "least", least, NULL, stack, 4u * LEAST - 1u, 8, KW_AFFINITY_ANY) == KW_EINVAL);
            MUST(kw_thread_create(&tleast, "least", least, NULL, stack, 4u * LEAST, 8, KW_AFFINITY_ANY) == KW_OK);
            MUST(kw_thread_join(&tleast, 200) == KW_OK);
            MUST(passed != wanted_fault);
            MUST(stack[-1] == 0x5A5A5A5Au && stack[LEAST] == 0x5A5A5A5Au);
            if (wanted_fault)
                killed++;
            else
                stacks_ok++;
        }
    }
    MUST(kw_thread_abort(&tother) == KW_OK && kw_thread_join(&tother, 100) == KW_OK);
    MUST(kw_thread_create(&tleast, "waits", waits_long, NULL, m, sizeof(m), 8, KW_AFFINITY_ANY) == KW_OK);
    (void)kw_thread_sleep(20);
    MUST(!returned && kw_thread_state(&tleast) == KW_THREAD_READY);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, KW_AFFINITY_ANY);
    (void)kw_thread_create(&tother, "other", other, NULL, sother, sizeof(sother), 8, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

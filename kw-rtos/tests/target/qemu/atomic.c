/* The atomic operations of one core, with LDREX / STREX (KW_ATOMIC_NATIVE) or with the interrupts masked (KW_ATOMIC_UP):
 * their results, and that none gets lost when threads that preempt each other and an interrupt handler add to one word.
 * The handler comes from a timer whose period has nothing to do with the loop, so it meets every instruction of an
 * operation, also the one between LDREX and STREX.
 * 단일 코어에서 LDREX / STREX(KW_ATOMIC_NATIVE) 또는 인터럽트 마스킹(KW_ATOMIC_UP)을 쓰는 원자 연산을 시험한다. 연산 결과와
 * 서로 선점하는 스레드 및 인터럽트 핸들러가 한 워드에 더할 때 유실이 없는지 확인한다. 핸들러의 타이머 주기는 루프와 무관하므로
 * LDREX와 STREX 사이의 명령을 포함해 연산의 모든 명령에서 인터럽트가 발생한다. */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>

#ifndef ADDS
#define ADDS     60000u         /* of each thread; fewer on a slow machine / 각 스레드의 횟수다. 느린 장비에서는 줄인다 */
#endif
#define THREADS  3u
#define TIMER0   ((volatile uint32_t *)KW_DT_TIMER0_REG_BASE)      /* CTRL, VALUE, RELOAD, INTCLEAR
     * 레지스터는 CTRL, VALUE, RELOAD, INTCLEAR다 */

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, handled, lost;

static kw_atomic_t sum, flags;
static uint32_t plain;
static kw_spinlock_t lock;
static kw_thread_t th[THREADS], tmain;
static uint32_t st[THREADS][96], smain[200];

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

static void check_results(void)
{
    static const uint32_t v[] = { 0, 1, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu };
    kw_atomic_t bits[2] = { 0, 0 };
    uint32_t i, j, word = 0;

    for (i = 0; i < 5; i++)
        for (j = 0; j < 5; j++) {
            kw_atomic_t a = v[i];

            MUST(kw_atomic_add(&a, v[j]) == v[i] && a == v[i] + v[j]);
            a = v[i];
            MUST(kw_atomic_sub(&a, v[j]) == v[i] && a == v[i] - v[j]);
            a = v[i];
            MUST(kw_atomic_or(&a, v[j]) == v[i] && a == (v[i] | v[j]));
            a = v[i];
            MUST(kw_atomic_and(&a, v[j]) == v[i] && a == (v[i] & v[j]));
            a = v[i];
            MUST(kw_atomic_xor(&a, v[j]) == v[i] && a == (v[i] ^ v[j]));
            a = v[i];
            MUST(kw_atomic_xchg(&a, v[j]) == v[i] && a == v[j]);
            a = v[i];
            MUST(kw_atomic_cas(&a, v[j], 5u) == (v[i] == v[j]) && a == (v[i] == v[j] ? 5u : v[i]));
            a = v[i];
            MUST(kw_atomic_rmw(&a, 0xFF00FF00u, 0x0F0F0F0Fu, 3u) == v[i] && a == ((v[i] & 0xFF00FF00u) ^ 0x0F0F0F0Fu) + 3u);
            a = v[i];
            MUST(kw_atomic_cas_val(&a, v[j], 9u) == v[i] && kw_atomic_load(&a) == (v[i] == v[j] ? 9u : v[i]));
            kw_atomic_set(&a, v[j]);
            MUST(kw_atomic_get(&a) == v[j] && kw_atomic_inc(&a) == v[j] && kw_atomic_dec(&a) == v[j] + 1u && a == v[j]);
        }
    MUST(!kw_atomic_test_and_set_bit(bits, 33) && kw_atomic_test_bit(bits, 33) && bits[0] == 0 && bits[1] == 2u);
    MUST(kw_atomic_test_and_clear_bit(bits, 33) && !kw_atomic_test_bit(bits, 33));
    MUST(kw_atomic_tas(&word) == 0 && word == 1 && kw_atomic_tas(&word) == 1);
    kw_atomic_release(&word);
    MUST(word == 0);
}

static void adder(void *arg)
{
    uint32_t bit = 1u << (uint32_t)(uintptr_t)arg, i;
    kw_key_t key;

    for (i = 0; i < ADDS; i++) {
        (void)kw_atomic_inc(&sum);
        if (kw_atomic_or(&flags, bit) & bit)            /* its own bit: nobody else changes it
                                                         * 자기 비트는 다른 쪽이 바꾸지 않는다 */
            bad(__LINE__);
        if (!(kw_atomic_and(&flags, ~bit) & bit))
            bad(__LINE__);
        if (i % 8u == 0) {
            key = kw_spin_lock(&lock);
            plain = plain + 1;
            kw_spin_unlock(&lock, key);
        }
    }
}

void kw_irq_dispatch(uint32_t line)
{
    kw_key_t key;

    if (line != TEST_LINE)
        finish(0xDEADu);                                /* the time limit of bench.c / bench.c의 제한 시간 */
    TIMER0[3] = 1u;
    (void)kw_atomic_inc(&sum);
    (void)kw_atomic_xor(&flags, 0x80000000u);
    key = kw_spin_lock(&lock);
    plain = plain + 1;
    kw_spin_unlock(&lock, key);
    handled++;
}

static void main_thread(void *arg)
{
    uint32_t n;

    (void)arg;
    check_results();
    TIMER0[1] = TIMER0[2] = 1009u;
    MUST(kw_arch_irq_enable(TEST_LINE, 3) == KW_OK);
    for (n = 0; n < THREADS; n++)
        MUST(kw_thread_create(&th[n], "add", adder, (void *)(uintptr_t)n, st[n], sizeof(st[n]), 8, KW_AFFINITY_ANY) == KW_OK);
    for (n = 0; n < THREADS; n++)
        MUST(kw_thread_join(&th[n], KW_FOREVER) == KW_OK);
    kw_arch_irq_disable(TEST_LINE);
    lost = THREADS * ADDS + handled - sum;
    MUST(lost == 0u && plain == THREADS * (ADDS / 8u) + handled && (flags & 0x7FFFFFFFu) == 0u && handled > 1000u);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

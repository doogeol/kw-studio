/* The lock layer of the atomic operations alone: no kernel runs. Every simulated core is a host thread that executes
 * bursts of handler code with kw_sim_isr() and nothing else, so all cores are inside the lock words all the time, and
 * a lock that fails cannot hang the test in the kernel: it ends with failed checks. That makes this file the negative
 * control for the barriers, too (KW_SIM_NO_BARRIER).
 * 커널을 실행하지 않고 원자 연산의 잠금 계층만 시험한다. 각 모의 코어는 kw_sim_isr()로 핸들러 코드를 연속 실행하기만 하는
 * 호스트 스레드다. 모든 코어가 계속 잠금 워드를 다루므로 잠금이 잘못돼도 테스트가 커널에서 멈추지 않고 검사 실패로 끝난다.
 * 따라서 이 파일은 배리어의 음성 대조군(KW_SIM_NO_BARRIER)으로도 쓰인다. */
#include <pthread.h>
#include "kw_test.h"
#include <kw/kw_arch.h>
#include <kw/kw_atomic.h>
#include "kw_sim.h"

#define NTHREADS (NCORES > 1 ? NCORES : 2)      /* one core: two sources of interrupts take turns on it
                                                 * 코어 하나에서는 두 인터럽트 소스가 번갈아 실행한다 */
/* Rounds of all threads together, about. Few where 16 threads spin for a lock on fewer processors.
 * 모든 스레드의 대략적인 총 반복 횟수다. 프로세서가 16개 미만인데 스레드 16개가 잠금을 기다리며 돌 때는 적게 잡는다. */
#define TOTAL    (NCORES > 4 ? 40000u : 400000u)
#define BURST    50u
#define BURSTS   (TOTAL / BURST / NTHREADS)

int kw_test_checks, kw_test_failures;

#define OWN_LINE _Alignas(256)                   /* of the host's cache: only then can stores overtake each other
                                                  * 호스트의 캐시 단위다. 그래야 저장 순서가 뒤바뀔 수 있다 */
static OWN_LINE kw_atomic_t sum;
static OWN_LINE kw_atomic_t cas_sum;
static OWN_LINE kw_atomic_t bits;
static OWN_LINE uint32_t lock_word;             /* kw_spin_acquire(), kw_spin_release()
                                                 * kw_spin_acquire()와 kw_spin_release() 호출 */
static OWN_LINE uint32_t tas_word;              /* one attempt at a time: kw_atomic_tas()
                                                 * kw_atomic_tas()로 한 번에 한 번만 시도한다 */
static OWN_LINE kw_atomic_t turn;               /* word that a store and an add share: see set_burst()
                                                 * 저장과 덧셈이 공유하는 워드로 set_burst() 참조 */
static OWN_LINE uint32_t under_lock[4][64];     /* one counter per line, all the same / 라인마다 카운터 하나이며 모두 같다 */
static OWN_LINE uint32_t under_tas;
static OWN_LINE uint32_t inside, broken;
static uint32_t done[NCORES > 1 ? NCORES : 2];  /* bursts, by thread / 스레드별 연속 실행 횟수 */
static uint32_t tas_won[NCORES > 1 ? NCORES : 2];

void kw_test_fail(const char *file, int line, const char *condition)
{
    (void)__atomic_add_fetch(&kw_test_failures, 1, __ATOMIC_RELAXED);
    printf("  FAIL %s:%d: %s\n", file, line, condition);
}

/* Handler context on core `who` % NCORES.
 * `who` % NCORES 코어의 핸들러 문맥. */
static void burst(void *arg)
{
    uint32_t who = (uint32_t)(uintptr_t)arg, i, old;

    for (i = 0; i < BURST; i++) {
        (void)kw_atomic_add(&sum, 3u);

        do {
            old = kw_atomic_get(&cas_sum);
        } while (!kw_atomic_cas(&cas_sum, old, old + 1u));

        kw_spin_acquire(&lock_word);
        if (__atomic_exchange_n(&inside, 1u, __ATOMIC_RELAXED))
            (void)__atomic_add_fetch(&broken, 1, __ATOMIC_RELAXED);
        for (old = 0; old < 4u; old++)          /* plain: a barrier that is missing shows as a lost count
                                                 * 일반 접근이므로 배리어가 빠지면 횟수가 누락된다 */
            under_lock[(old + i) % 4u][0]++;
        __atomic_store_n(&inside, 0u, __ATOMIC_RELAXED);
        kw_spin_release(&lock_word);

        if (kw_atomic_tas(&tas_word) == 0u) {
            under_tas = under_tas + 1;
            tas_won[who]++;
            kw_atomic_release(&tas_word);
        }

        if (kw_atomic_or(&bits, 1u << who) & (1u << who))       /* the own bit: nobody else touches it
                                                                 * 자기 비트라 다른 쪽은 건드리지 않는다 */
            (void)__atomic_add_fetch(&broken, 1, __ATOMIC_RELAXED);
        if (!(kw_atomic_and(&bits, ~(1u << who)) & (1u << who)))
            (void)__atomic_add_fetch(&broken, 1, __ATOMIC_RELAXED);
    }
    done[who]++;
}

/* Thread 0 stores ever larger numbers in the upper half, the others add to the lower half: whatever value thread 0 sees
 * after its store, the store is in it.
 * 스레드 0이 상위 절반에 점점 큰 수를 저장하고 다른 스레드는 하위 절반에 더한다. 저장 후 스레드 0이 읽는 어떤 값에도 그 저장
 * 결과가 반영돼야 한다. */
static void set_burst(void *arg)
{
    uint32_t who = (uint32_t)(uintptr_t)arg, i, v;
    static uint32_t next;

    for (i = 0; i < BURST; i++) {
        if (who != 0u) {
            (void)kw_atomic_add(&turn, 1u);
            continue;
        }
        v = (next++ & 0x7FFFu) << 16;
        kw_atomic_set(&turn, v);
        if (kw_atomic_get(&turn) - v >= 0x10000u)
            (void)__atomic_add_fetch(&broken, 1, __ATOMIC_RELAXED);
    }
}

static void (*volatile phase)(void *);
static uint32_t waiting;                        /* threads that have reached the start line / 출발점에 도달한 스레드 수 */

static void *core_thread(void *arg)
{
    uint32_t who = (uint32_t)(uintptr_t)arg, i;

    (void)__atomic_add_fetch(&waiting, 1, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&waiting, __ATOMIC_SEQ_CST) < NTHREADS)
        kw_arch_cpu_relax();
    for (i = 0; i < BURSTS; i++)
        kw_sim_isr(who % NCORES, phase, arg);
    return NULL;
}

static void run(const char *name, void (*fn)(void *))
{
    pthread_t p[NCORES > 1 ? NCORES : 2];
    int before = kw_test_failures;
    uint32_t i;

    printf("%-28s", name);
    fflush(stdout);
    phase = fn;
    waiting = 0;
    broken = 0;
    for (i = 0; i < NTHREADS; i++)
        if (pthread_create(&p[i], NULL, core_thread, (void *)(uintptr_t)i) != 0)
            kw_sim_die("no more host threads");
    for (i = 0; i < NTHREADS; i++)
        (void)pthread_join(p[i], NULL);
    CHECK(broken == 0);
    if (fn == burst) {
        uint32_t n = 0, won = 0;
        for (i = 0; i < NTHREADS; i++) {
            n += done[i] * BURST;
            won += tas_won[i];
        }
        CHECK(n == BURSTS * BURST * NTHREADS);
        CHECK(sum == 3u * n);
        CHECK(cas_sum == n);
        CHECK(under_lock[0][0] == n && under_lock[1][0] == n && under_lock[2][0] == n && under_lock[3][0] == n);
        CHECK(won > 0 && under_tas == won);
        CHECK(bits == 0 && lock_word == 0 && tas_word == 0);
    }
    printf(kw_test_failures == before ? "ok\n" : "%-28sFAILED\n", name);
}

int main(void)
{
    kw_kernel_init();                           /* clears the lock words; kw_kernel_start() is never called
                                                 * 잠금 워드를 지운다. kw_kernel_start()는 호출하지 않는다 */
    run("test_exclusion", burst);
    run("test_set_against_add", set_burst);
    printf("\n%d cores, %d checks, %d failures\n", NCORES, kw_test_checks, kw_test_failures);
    return kw_test_failures ? 1 : 0;
}

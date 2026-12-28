/* Do all cores run threads at the same time, and does what they share stay exact? For the machine kw-emu-m3 of QEMU, where
 * every core is a thread of the host, so that the accesses of the cores really overlap.
 *
 * - `pinned`, one thread for each core, meet at the start: none goes on before all of them have been seen, each on its own
 *   core and with interrupts masked, so no core has served two of them. meet_mask must then have a bit for every core.
 * - Then every one adds ROUNDS times to a plain counter under a spinlock and to another one with kw_atomic_inc(), and less
 *   often to a third one under a mutex; it gives a semaphore to its neighbour, which wakes a thread there (an interrupt
 *   between the cores), and calls a function on all cores.
 * - `roaming` threads move themselves from core to core and take part in the spinlock and the atomic counter.
 *
 * Exit code: 0 good; else a bit for each check, see check(). The console names what is wrong. A planted fault
 * (../../emu/qemu/planted_smp.py) must not end with 0: NO_LOCK leaves the spinlock out.
 * 모든 코어가 동시에 스레드를 실행하고 공유 데이터의 값이 정확히 유지되는지 확인한다. QEMU의 kw-emu-m3 머신용이다. 여기서는 코어
 * 하나가 호스트 스레드 하나라 코어들의 접근이 실제로 겹친다. 코어마다 하나씩 있는 `pinned` 스레드는 시작할 때 모두 모인다.
 * 각자 자기 코어에서 인터럽트를 막은 채 전부 확인될 때까지 아무도 나아가지 않으므로 한 코어가 둘을 처리할 수 없다. 이때
 * meet_mask에는 모든 코어의 비트가 있어야 한다. 그다음 각 스레드는 ROUNDS번씩 스핀락으로 보호한 일반 카운터와 kw_atomic_inc()
 * 카운터를 더하고, 더 드물게 뮤텍스로 보호한 카운터를 더한다. 이웃 코어의 스레드를 세마포어로 깨우고(코어 간 인터럽트) 모든
 * 코어에서 함수를 호출한다. `roaming` 스레드는 스스로 코어를 옮겨 다니며 스핀락과 원자적 카운터에 참여한다. 종료 코드는 0이면
 * 정상이고 아니면 검사마다 비트 하나다. check()를 본다. 콘솔에 틀린 항목이 나온다. 일부러 심은 결함은 0으로 끝나면 안 된다.
 * NO_LOCK을 정의하면 스핀락을 쓰지 않는다. */
#include "../kernel/test_image.h"

#ifndef ROUNDS
#define ROUNDS 20000u
#endif
#define CORES        KW_CFG_NUM_CORES
#define ROAMERS      8u
#define MUTEX_EVERY  16u
#define SEM_EVERY    32u
#define CALL_EVERY   512u
#define MOVE_EVERY   16u

KW_USED volatile uint32_t meet_mask, ran_on[CORES], woken[CORES], called[CORES], moves, wrong_core, torn;
KW_USED volatile uint32_t spin_count, spin_copy, mutex_count;
KW_USED kw_atomic_t atomic_count, met;

static kw_spinlock_t lock;
static kw_mutex_t mutex;
static kw_sem_t bell[CORES], done;
static kw_thread_t pinned[CORES], sleeper[CORES], roaming[ROAMERS], judge;
static uint32_t s_pinned[CORES][128], s_sleeper[CORES][96], s_roaming[ROAMERS][128], s_judge[160];

FATAL_ENDS_THE_RUN

/* Two words that belong together: another core between them would be seen.
 * 함께 바뀌어야 하는 두 워드다. 그 사이에 다른 코어가 끼어들면 드러난다. */
static void add_locked(void)
{
#ifndef NO_LOCK
    uint32_t key = kw_spin_lock(&lock);
#endif
    uint32_t n = spin_count;

    if (n != spin_copy)
        torn++;
    spin_count = n + 1u;
    spin_copy = n + 1u;
#ifndef NO_LOCK
    kw_spin_unlock(&lock, key);
#endif
}

static void count_call(void *arg)
{
    (void)arg;
    called[kw_arch_core_id()]++;                /* interrupts are masked here / 여기서는 인터럽트가 막혀 있다 */
}

static void f_pinned(void *arg)
{
    uint32_t me = (uint32_t)(uintptr_t)arg, i;
    kw_key_t key = kw_arch_irq_save();

    if (kw_arch_core_id() != me)
        wrong_core++;
    (void)kw_atomic_inc(&met);
    while (kw_atomic_get(&met) != CORES)        /* does not end unless every core runs its thread now
                                                 * 모든 코어가 지금 자기 스레드를 실행해야 끝난다 */
        kw_arch_cpu_relax();
    kw_arch_irq_restore(key);

    key = kw_spin_lock(&lock);
    meet_mask |= 1u << kw_arch_core_id();
    kw_spin_unlock(&lock, key);

    for (i = 0; i < ROUNDS; i++) {
        add_locked();
        (void)kw_atomic_inc(&atomic_count);
        if (i % MUTEX_EVERY == 0u) {
            (void)kw_mutex_lock(&mutex, KW_FOREVER);
            mutex_count++;
            (void)kw_mutex_unlock(&mutex);
        }
        if (i % SEM_EVERY == 0u)
            (void)kw_sem_give(&bell[(me + 1u) % CORES]);
        if (i % CALL_EVERY == 0u && kw_smp_call(KW_CORE_MASK_ALL, count_call, NULL) != KW_OK)
            finish(0xE001);
        if (kw_core_id() != me)
            wrong_core++;
        ran_on[me]++;
    }
    (void)kw_sem_give(&done);
}

static void f_sleeper(void *arg)
{
    uint32_t me = (uint32_t)(uintptr_t)arg;

    for (;;) {
        (void)kw_sem_take(&bell[me], KW_FOREVER);
        if (kw_core_id() != me)
            wrong_core++;
        woken[me]++;
    }
}

static void f_roaming(void *arg)
{
    uint32_t to = (uint32_t)(uintptr_t)arg, i;

    for (i = 0; i < ROUNDS; i++) {
        if (i % MOVE_EVERY == 0u) {
            to = (to + 5u) % CORES;
            if (kw_thread_migrate(NULL, to) != KW_OK)
                finish(0xE002);
            if (kw_core_id() != to)
                wrong_core++;
            (void)kw_atomic_inc((kw_atomic_t *)&moves);
        }
        add_locked();
        (void)kw_atomic_inc(&atomic_count);
    }
    (void)kw_sem_give(&done);
}

static uint32_t failed;

static void print(const char *text)
{
    while (*text)
        test_putc(*text++);
}

static void print_number(uint32_t n)
{
    char line[11];
    uint32_t i = sizeof(line) - 1u;

    line[i] = '\0';
    do {
        line[--i] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n != 0u);
    print(&line[i]);
}

static void check(uint32_t bit, const char *name, uint32_t have, uint32_t want)
{
    print(have == want ? "ok   " : "BAD  ");
    print(name);
    print(" ");
    print_number(have);
    if (have != want) {
        print(", expected ");
        print_number(want);
        failed |= 1u << bit;
    }
    print("\n");
}

static void f_judge(void *arg)
{
    uint32_t i, busy = 0, calls = 0;
    const uint32_t adds = (CORES + ROAMERS) * ROUNDS;

    (void)arg;
    for (i = 0; i < CORES + ROAMERS; i++)
        (void)kw_sem_take(&done, KW_FOREVER);
    for (i = 0; i < CORES; i++) {
        busy += ran_on[i] == ROUNDS && woken[i] != 0u;
        calls += called[i];
    }
    check(0, "cores that met", meet_mask, KW_CORE_MASK_ALL);
    check(1, "cores that did all their rounds and were woken", busy, CORES);
    check(2, "count under the spinlock", spin_count, adds);
    check(3, "pairs seen half written", torn, 0);
    check(4, "atomic count", kw_atomic_get(&atomic_count), adds);
    check(5, "count under the mutex", mutex_count, CORES * ((ROUNDS + MUTEX_EVERY - 1u) / MUTEX_EVERY));
    check(6, "calls on other cores", calls, CORES * CORES * ((ROUNDS + CALL_EVERY - 1u) / CALL_EVERY));
    check(7, "moves", moves, ROAMERS * ((ROUNDS + MOVE_EVERY - 1u) / MOVE_EVERY));
    check(8, "threads on a wrong core", wrong_core, 0);
    finish(failed);
}

int main(void)
{
    uint32_t i;

    kw_kernel_init();
    kw_mutex_init(&mutex);
    kw_sem_init(&done, 0, 0);
    (void)kw_thread_create(&judge, "judge", f_judge, NULL, s_judge, sizeof(s_judge), 2, KW_AFFINITY_ANY);
    for (i = 0; i < CORES; i++) {
        kw_sem_init(&bell[i], 0, 0);
        (void)kw_thread_create(&sleeper[i], "sleeper", f_sleeper, (void *)(uintptr_t)i, s_sleeper[i], sizeof(s_sleeper[i]), 4,
                               KW_CORE(i));
        (void)kw_thread_create(&pinned[i], "pinned", f_pinned, (void *)(uintptr_t)i, s_pinned[i], sizeof(s_pinned[i]), 6,
                               KW_CORE(i));
    }
    for (i = 0; i < ROAMERS; i++)
        (void)kw_thread_create(&roaming[i], "roaming", f_roaming, (void *)(uintptr_t)i, s_roaming[i], sizeof(s_roaming[i]), 6,
                               KW_AFFINITY_ANY);
    if (kw_arch_start_secondaries() != KW_CORE_MASK_ALL)
        finish(0xE003);
    kw_kernel_start();
    return 0;
}

/* Level 2: one core with its clock, its interrupts, its switch between threads and its faults. */
#include "port_items.h"
#include <kw/kw_atomic.h>
#include <kw/kw_fault.h>
#include <kw/mline.h>
#include "port_ctx.h"
#include "drv/port_fix.h"

/* ---- time ------------------------------------------------------------------------------------------ */
#if !KW_CFG_SIM_BUS
/* `have` within 2 % of `want`. */
static int near(uint64_t have, uint64_t want) { return have * 50u >= want * 49u && have * 50u <= want * 51u; }
#endif

/* A port may count ticks and take its microseconds from them; the cycle counter, where there is one, runs by itself. */
void item_tick_rate(void)
{
#if KW_CFG_SIM_BUS
    PORT_SKIP(PORT_SKIP_HARDWARE);      /* the ticks of the simulated cores come from the scheduler of the host */
#else
    uint64_t us;
    uint32_t cycles;
    kw_tick_t end;

    PORT_NEED(kw_thread_migrate(NULL, kw_core_id()) == KW_OK);  /* the counter belongs to the core */
    end = kw_tick_get() + 1u;
    while (kw_tick_get() < end)
        ;
    us = kw_arch_time_us();
    cycles = kw_arch_cycles_local();
    while (kw_tick_get() < end + 100u)                          /* awake: some cycle counters stop in a sleeping core */
        ;
    cycles = kw_arch_cycles_local() - cycles;
    us = kw_arch_time_us() - us;
    PORT_CHECK(near(us, 100u * (1000000u / KW_CFG_TICK_HZ)));
    if (cycles != 0u)
        PORT_CHECK(near(kw_arch_cycles_to_us(cycles), 100u * (1000000u / KW_CFG_TICK_HZ)));
#endif
}

void item_tick_tickless(void)
{
#if !KW_CFG_TICKLESS
    PORT_SKIP(PORT_SKIP_OPTION);
#else
    kw_tick_t start = kw_tick_get(), took;

    PORT_CHECK(kw_thread_sleep(KW_MS(500)) == KW_OK);
    took = kw_tick_get() - start;
    PORT_CHECK(took >= KW_MS(500));
    PORT_CHECK(took <= KW_MS(500) + PORT_LATE);
#endif
}

#define HAVE_CLOCK (!KW_CFG_SIM_BUS && !PORT_FIX_ABSENT_CLOCK)
#if HAVE_CLOCK
#define CLOCK_SECONDS 10u               /* long enough for a stopwatch, and below the time limit of an item */

static void print_clock(uint32_t seconds)
{
    struct kw_mline m;

    kw_mline_begin(&m, 'T');
    kw_mline_word(&m, "clock");
    kw_mline_hex(&m, seconds);
    PORT_CHECK(port_write(m.buf, kw_mline_end(&m)));
}
#endif

/* Whether KW_CFG_CPU_HZ is the clock that the CPU has. Where ticks, microseconds and the loop of kw_arch_busy_wait() all count
 * that clock, they are wrong by the same factor and agree with each other: only a clock outside the chip can tell. Somebody
 * measures the time between the two lines. */
void item_time_clock(void)
{
#if !HAVE_CLOCK
    PORT_SKIP(PORT_SKIP_HARDWARE);
#else
    port_skip(PORT_SKIP_OPERATOR);
    print_clock(0u);
    PORT_CHECK(kw_thread_sleep(KW_MS(CLOCK_SECONDS * 1000u)) == KW_OK);
    print_clock(CLOCK_SECONDS);
#endif
}

/* ---- registers and stacks --------------------------------------------------------------------------- */
/* Runs `step` for `turns` times with a pattern in every register that a function has to keep, a new one each time. */
static uint32_t keep_registers(uint32_t seed, uint32_t turns, void (*step)(void), int (*held)(const uint32_t *, void (*)(void)))
{
    uint32_t pattern[PORT_CTX_WORDS], bad = 0, i;

    while (turns-- > 0u) {
        for (i = 0; i < PORT_CTX_WORDS; i++)
            pattern[i] = seed + turns * 0x01010101u + i;
        bad += held(pattern, step) == 0;
    }
    return bad;
}

static void wait_tick(void)
{
    kw_tick_t now = kw_tick_get();

    while (kw_tick_get() == now)
        ;
}

static void sleep_tick(void) { (void)kw_thread_sleep(1); }

typedef int (*held_fn)(const uint32_t *, void (*)(void));

struct swap {
    held_fn held;
    volatile uint32_t bad;
};

static void partner_yields(void *arg)
{
    struct swap *s = arg;

    s->bad = keep_registers(0xC0000000u, 500u, kw_thread_yield, s->held);
}

static void partner_preempts(void *arg)
{
    struct swap *s = arg;

    s->bad = keep_registers(0xE0000000u, 20u, sleep_tick, s->held);
}

/* Threads that give way to each other a thousand times, then one that takes the core from the other in the middle of its
 * code: there the registers hold their patterns while the switch is made. */
static void check_registers(held_fn held)
{
    struct swap s = { held, 1u };
    uint32_t core, switches;
    kw_thread_info_t info;

    PORT_NEED(kw_thread_migrate(NULL, kw_core_id()) == KW_OK);
    core = KW_CORE(kw_core_id());
    PORT_CHECK(kw_thread_get_info(kw_thread_self(), &info) == KW_OK);
    switches = info.switches;
    port_spawn(0, partner_yields, &s, PORT_PRIO_ITEM, core);
    PORT_CHECK(keep_registers(0x10000000u, 500u, kw_thread_yield, held) == 0u);
    PORT_CHECK(port_join(KW_MS(5000)));
    PORT_CHECK(s.bad == 0u);
    PORT_CHECK(kw_thread_get_info(kw_thread_self(), &info) == KW_OK);
    PORT_CHECK(info.switches - switches >= 450u);               /* they did take turns */

    s.bad = 1u;
    port_spawn(0, partner_preempts, &s, PORT_PRIO_HIGH, core);
    PORT_CHECK(keep_registers(0x20000000u, 20u, wait_tick, held) == 0u);
    PORT_CHECK(port_join(KW_MS(5000)));
    PORT_CHECK(s.bad == 0u);
}

void item_ctx_callee(void) { check_registers(port_ctx_held); }

void item_ctx_fpu(void)
{
#if !KW_CFG_FPU
    PORT_SKIP(PORT_SKIP_OPTION);
#else
    check_registers(port_ctx_fpu_held);
#endif
}

#if !KW_CFG_SIM_BUS
#define DEEP 256u

static void __attribute__((noinline)) shallow(void *arg) { *(volatile uint32_t *)arg += 1u; }

static void __attribute__((noinline)) deep(void *arg)
{
    volatile uint8_t room[DEEP];
    uint32_t i;

    for (i = 0; i < DEEP; i++)
        room[i] = (uint8_t)i;
    *(volatile uint32_t *)arg += room[DEEP - 1u];
}
#endif

/* The mark that shows how much of a stack was never used follows the use. MORE: what the first and the last function of a thread
 * and an interrupt with a switch add. */
void item_ctx_stack(void)
{
#if KW_CFG_SIM_BUS
    PORT_SKIP(PORT_SKIP_HARDWARE);      /* a thread of the host does not run on the stack of the kernel */
#else
    enum { MORE = KW_CFG_FPU ? 400 : 200 };
    volatile uint32_t count = 0;
    uint32_t used;
    const kw_thread_t *t = port_spawn(0, shallow, (void *)(uintptr_t)&count, PORT_PRIO_HIGH, KW_AFFINITY_ANY);

    PORT_NEED(port_join(KW_MS(100)));
    used = PORT_STACK - kw_thread_stack_unused(t);
    PORT_CHECK(used > 0u && used <= MORE);
    (void)port_spawn(0, deep, (void *)(uintptr_t)&count, PORT_PRIO_HIGH, KW_AFFINITY_ANY);
    PORT_NEED(port_join(KW_MS(100)));
    used = PORT_STACK - kw_thread_stack_unused(t);
    PORT_CHECK(used >= DEEP && used <= DEEP + MORE);
#endif
}

/* ---- the kernel on this port ------------------------------------------------------------------------ */
static struct {
    kw_mutex_t mutex;
    kw_sem_t go, done;
    volatile uint32_t got;
} sync;

static void sync_partner(void *arg)
{
    (void)arg;
    sync.got = kw_mutex_lock(&sync.mutex, 2) == KW_ETIMEOUT ? 1u : 0u;  /* the item has it */
    (void)kw_sem_give(&sync.done);
    if (kw_mutex_lock(&sync.mutex, KW_MS(1000)) == KW_OK) {             /* until the item gives it back */
        sync.got += 2u;
        (void)kw_mutex_unlock(&sync.mutex);
    }
    if (kw_sem_take(&sync.go, KW_MS(1000) + PORT_LATE) == KW_OK)
        sync.got += 4u;
    (void)kw_sem_give(&sync.done);
}

void item_sync_basic(void)
{
    kw_tick_t start;

    kw_mutex_init(&sync.mutex);
    kw_sem_init(&sync.go, 0, 1);
    kw_sem_init(&sync.done, 0, 1);
    sync.got = 0;
    start = kw_tick_get();
    PORT_CHECK(kw_sem_take(&sync.go, 5) == KW_ETIMEOUT);
    PORT_CHECK(kw_tick_get() - start >= 5u);
    PORT_CHECK(kw_tick_get() - start <= 5u + PORT_LATE);
    PORT_CHECK(kw_mutex_lock(&sync.mutex, KW_FOREVER) == KW_OK);
    port_spawn(0, sync_partner, NULL, PORT_PRIO_HIGH, KW_AFFINITY_ANY);
    PORT_CHECK(kw_sem_take(&sync.done, 10u + PORT_LATE) == KW_OK);
    PORT_CHECK(sync.got == 1u);
    PORT_CHECK(kw_mutex_unlock(&sync.mutex) == KW_OK);
    PORT_CHECK(kw_sem_give(&sync.go) == KW_OK);
    PORT_CHECK(kw_sem_take(&sync.done, 10u + PORT_LATE) == KW_OK);
    PORT_CHECK(sync.got == 7u);
    PORT_CHECK(port_join(10u + PORT_LATE));
}

/* Nothing is ready while this thread sleeps: the core is in its idle thread, and the interrupt of the clock ends that. */
void item_idle_wake(void)
{
    kw_core_info_t before, after;
    kw_tick_t start;

    PORT_NEED(kw_thread_migrate(NULL, kw_core_id()) == KW_OK);
    PORT_CHECK(kw_core_get_info(kw_core_id(), &before) == KW_OK);
    start = kw_tick_get();
    PORT_CHECK(kw_thread_sleep(20) == KW_OK);
    PORT_CHECK(kw_tick_get() - start >= 20u);
    PORT_CHECK(kw_tick_get() - start <= 20u + PORT_LATE);
    PORT_CHECK(kw_core_get_info(kw_core_id(), &after) == KW_OK);
    PORT_CHECK(after.idle_ticks - before.idle_ticks >= 10u);
}

/* Every operation with the value that it returns and the one that it leaves. */
void item_atomic_one(void)
{
    static kw_atomic_t a[2];

    kw_atomic_set(&a[0], 0xF0u);
    PORT_CHECK(kw_atomic_get(&a[0]) == 0xF0u);
    PORT_CHECK(kw_atomic_xchg(&a[0], 0x10u) == 0xF0u);
    PORT_CHECK(kw_atomic_add(&a[0], 5u) == 0x10u);
    PORT_CHECK(kw_atomic_sub(&a[0], 0x16u) == 0x15u);
    PORT_CHECK(kw_atomic_or(&a[0], 0xFFu) == 0xFFFFFFFFu);
    PORT_CHECK(kw_atomic_and(&a[0], 0x0FF0u) == 0xFFFFFFFFu);
    PORT_CHECK(kw_atomic_xor(&a[0], 0x0F0Fu) == 0x0FF0u);
    PORT_CHECK(kw_atomic_inc(&a[0]) == 0x00FFu);
    PORT_CHECK(kw_atomic_dec(&a[0]) == 0x0100u);
    PORT_CHECK(kw_atomic_cas(&a[0], 0xFEu, 1u) == 0 && kw_atomic_get(&a[0]) == 0xFFu);
    PORT_CHECK(kw_atomic_cas(&a[0], 0xFFu, 1u) != 0 && kw_atomic_get(&a[0]) == 1u);
    kw_atomic_set(&a[1], 0u);
    kw_atomic_set_bit(a, 33u);
    PORT_CHECK(kw_atomic_test_bit(a, 33u) != 0 && kw_atomic_get(&a[1]) == 2u);
    kw_atomic_clear_bit(a, 33u);
    PORT_CHECK(kw_atomic_test_bit(a, 33u) == 0 && kw_atomic_get(&a[1]) == 0u && kw_atomic_get(&a[0]) == 1u);
}

/* ---- faults ------------------------------------------------------------------------------------------ */
#if !KW_CFG_SIM_BUS
static void run_undefined(void *arg)
{
    (void)arg;
    port_ctx_undefined();
}
#endif

/* The report names the instruction, only the thread ends, and the kernel goes on. */
void item_fault_report(void)
{
#if KW_CFG_SIM_BUS
    PORT_SKIP(PORT_SKIP_HARDWARE);
#else
    kw_thread_t *t;

    port_faults_wanted = 1;
    t = port_spawn(0, run_undefined, NULL, PORT_PRIO_HIGH, KW_AFFINITY_ANY);
    PORT_CHECK(port_join(KW_MS(100)));
    PORT_NEED(kw_last_fault.thread == t);
    PORT_CHECK(kw_last_fault.frame_valid == 1u && kw_last_fault.from_thread == 1u && kw_last_fault.recoverable == 1u);
    PORT_CHECK(kw_last_fault.stack_overflow == 0u);
    PORT_CHECK((kw_last_fault.pc & ~1u) == ((uint32_t)(uintptr_t)port_ctx_undefined & ~1u));
#if defined(__riscv)
    PORT_CHECK(kw_last_fault.vector == 2u);                     /* illegal instruction */
#elif defined(__ARM_ARCH_6M__)
    PORT_CHECK(kw_last_fault.vector == KW_FAULT_HARD);
#else
    PORT_CHECK(kw_last_fault.vector == KW_FAULT_USAGE);
#endif
    PORT_CHECK(kw_thread_sleep(2) == KW_OK);
#endif
}

#if KW_CFG_MPU_STACK_GUARD && !KW_CFG_SIM_BUS
/* Down to the guard and no further. If there is no guard, it goes through the stack below, which nobody uses now. */
static uint32_t __attribute__((noinline)) dig(volatile uint32_t *above, uint32_t n)
{
    volatile uint32_t room[8];

    room[0] = n;
    return n == 0u ? above[0] : dig(room, n - 1u) + room[0];
}

static void run_overflow(void *arg)
{
    volatile uint32_t top[1] = { 0 };

    *(volatile uint32_t *)arg = dig(top, PORT_STACK / 32u);     /* 32 bytes and more each */
}
#endif

void item_fault_stack(void)
{
#if !KW_CFG_MPU_STACK_GUARD
    PORT_SKIP(PORT_SKIP_OPTION);
#elif KW_CFG_SIM_BUS
    PORT_SKIP(PORT_SKIP_HARDWARE);
#else
    volatile uint32_t end = 0;
    kw_thread_t *t;

    port_faults_wanted = 1;
    t = port_spawn(1, run_overflow, (void *)(uintptr_t)&end, PORT_PRIO_HIGH, KW_AFFINITY_ANY);
    PORT_CHECK(port_join(KW_MS(100)));
    PORT_NEED(kw_last_fault.thread == t);
    PORT_CHECK(end == 0u && kw_last_fault.stack_overflow == 1u);
#endif
}

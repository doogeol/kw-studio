/* Level 3: the cores of the chip run one kernel. With one core every item is skipped: there is nothing to prove. */
#include "port_items.h"
#include <kw/kw_atomic.h>

#if KW_CFG_NUM_CORES == 1
#define ITEM(name) void name(void) { PORT_SKIP(PORT_SKIP_HARDWARE); }
ITEM(item_smp_online)
ITEM(item_smp_run)
ITEM(item_smp_ipi)
ITEM(item_smp_atomic)
ITEM(item_smp_spin)
ITEM(item_smp_mutex)
ITEM(item_smp_lockstep)
ITEM(item_smp_migrate)
ITEM(item_smp_tick)
#else

#define CORES   KW_CFG_NUM_CORES
#define ALL     ((1u << CORES) - 1u)
#define ADDS    10000u
#define ROUNDS  8u
#define LONG    KW_MS(15000)            /* for the loops, on the slowest simulator */

/* No item may wait for a core that never started. */
#define NEED_ALL_CORES() PORT_NEED(kw_cores_online() == ALL)
/* Nor for one that runs no thread, which smp.run has found: every item after it would come to its end by its time limit only. */
#define NEED_THREADS()   do { NEED_ALL_CORES(); PORT_NEED(smp.reached != 0u); } while (0)

static struct {
    volatile uint32_t ran[CORES];       /* 1 + the core on which the helper has seen itself */
    uint32_t reached;                   /* 1: smp.run has passed */
    kw_atomic_t sum;
    volatile uint32_t plain;            /* only under a lock */
    volatile kw_tick_t start;
    kw_spinlock_t spin;
    kw_mutex_t mutex;
    kw_sem_t ask;
} smp;

/* One helper on each core with the number of its core as the argument; waits `ticks` for all
 * of them. */
static void on_every_core(void (*fn)(void *), uint8_t prio, uint32_t ticks)
{
    uint32_t c;

    for (c = 0; c < CORES; c++)
        port_spawn(c, fn, (void *)(uintptr_t)c, prio, KW_CORE(c));
    PORT_CHECK(port_join(ticks));
}

void item_smp_online(void) { PORT_CHECK(kw_cores_online() == ALL); }

static void note_core(void *arg)
{
    uint32_t c = (uint32_t)(uintptr_t)arg;

    smp.ran[c] = 1u + kw_core_id();
}

void item_smp_run(void)
{
    uint32_t c;

    NEED_ALL_CORES();
    for (c = 0; c < CORES; c++)
        smp.ran[c] = 0;
    on_every_core(note_core, PORT_PRIO_HIGH, KW_MS(1000) + PORT_LATE);
    smp.reached = 1;
    for (c = 0; c < CORES; c++)
        if (smp.ran[c] != 1u + c) {
            smp.reached = 0;
            PORT_CHECK(smp.ran[c] == 1u + c);
        }
}

static void answer(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < ROUNDS; i++) {
        if (kw_sem_take(&smp.ask, KW_MS(1000) + PORT_LATE) != KW_OK)
            return;
        (void)kw_atomic_inc(&smp.sum);
    }
}

/* The other core sleeps and has to be told. Its own tick would tell it, too, but only at the beginning of the next one: from
 * the beginning of a tick the answer comes within the same one if the interrupt works. */
void item_smp_ipi(void)
{
    uint32_t c, i, soon;

    NEED_ALL_CORES();
    PORT_NEED(kw_thread_migrate(NULL, 0) == KW_OK);
    for (c = 1; c < CORES; c++) {
        kw_sem_init(&smp.ask, 0, 1);
        kw_atomic_set(&smp.sum, 0u);
        port_spawn(0, answer, NULL, PORT_PRIO_HIGH, KW_CORE(c));
        for (i = soon = 0; i < ROUNDS; i++) {
            kw_tick_t start;

            (void)kw_thread_sleep(2);                           /* now is the beginning of a tick, and the helper waits */
            start = kw_tick_get();
            PORT_CHECK(kw_sem_give(&smp.ask) == KW_OK);
            while (kw_atomic_get(&smp.sum) == i && kw_tick_get() - start <= PORT_LATE)
                kw_arch_cpu_relax();
            PORT_CHECK(kw_atomic_get(&smp.sum) == i + 1u);
            soon += kw_tick_get() == start;
        }
#if !KW_CFG_SIM_BUS
        PORT_CHECK(soon >= ROUNDS - 2u);
#endif
        PORT_CHECK(port_join(KW_MS(100) + PORT_LATE));
    }
}

static void add_atomic(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < ADDS; i++)
        (void)kw_atomic_add(&smp.sum, 1u);
}

void item_smp_atomic(void)
{
    NEED_THREADS();
    kw_atomic_set(&smp.sum, 0u);
    on_every_core(add_atomic, PORT_PRIO_LOW, LONG);
    PORT_CHECK(kw_atomic_get(&smp.sum) == CORES * ADDS);
}

static void add_spin(void *arg)
{
    uint32_t i, key;

    (void)arg;
    for (i = 0; i < ADDS; i++) {
        key = kw_spin_lock(&smp.spin);
        smp.plain++;
        kw_spin_unlock(&smp.spin, key);
    }
}

void item_smp_spin(void)
{
    NEED_THREADS();
    smp.plain = 0;
    on_every_core(add_spin, PORT_PRIO_LOW, LONG);
    PORT_CHECK(smp.plain == CORES * ADDS);
}

static void add_mutex(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < ADDS; i++) {
        if (kw_mutex_lock(&smp.mutex, KW_FOREVER) != KW_OK)
            return;
        smp.plain++;
        (void)kw_mutex_unlock(&smp.mutex);
    }
}

void item_smp_mutex(void)
{
    NEED_THREADS();
    kw_mutex_init(&smp.mutex);
    smp.plain = 0;
    on_every_core(add_mutex, PORT_PRIO_LOW, LONG);
    PORT_CHECK(smp.plain == CORES * ADDS);
}

/* Every core begins the same loop of locks in the same tick: cores that wait for each other in step would never end. */
static void lock_in_step(void *arg)
{
    uint32_t i, key;

    (void)arg;
    while (kw_tick_get() < smp.start)
        ;
    for (i = 0; i < 1000u; i++) {
        key = kw_spin_lock(&smp.spin);
        smp.plain++;
        kw_spin_unlock(&smp.spin, key);
        (void)kw_atomic_inc(&smp.sum);
    }
}

void item_smp_lockstep(void)
{
    NEED_THREADS();
    smp.plain = 0;
    kw_atomic_set(&smp.sum, 0u);
    smp.start = kw_tick_get() + 5u;
    on_every_core(lock_in_step, PORT_PRIO_LOW, LONG);
    PORT_CHECK(smp.plain == CORES * 1000u && kw_atomic_get(&smp.sum) == CORES * 1000u);
}

void item_smp_migrate(void)
{
    volatile uint32_t mine = 0x5AFE0000u;       /* on a stack that goes from core to core */
    uint32_t c, i;

    NEED_THREADS();
    for (i = 0; i < 2u * CORES; i++) {
        c = (i + 1u) % CORES;
        PORT_CHECK(kw_thread_migrate(NULL, c) == KW_OK);
        PORT_CHECK(kw_core_id() == c);
        mine++;
    }
    PORT_CHECK(mine == 0x5AFE0000u + 2u * CORES);
    PORT_CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

static void sleep_often(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < 5u; i++)
        (void)kw_thread_sleep(1);
}

void item_smp_tick(void)
{
    uint32_t before[CORES], c;
    kw_core_info_t info;

    NEED_THREADS();
    for (c = 0; c < CORES; c++) {
        PORT_CHECK(kw_core_get_info(c, &info) == KW_OK && info.online != 0u);
        before[c] = info.switches;
    }
    on_every_core(sleep_often, PORT_PRIO_HIGH, LONG);
    for (c = 0; c < CORES; c++) {
        PORT_CHECK(kw_core_get_info(c, &info) == KW_OK);
        PORT_CHECK(info.switches - before[c] >= 5u);
    }
}
#endif /* KW_CFG_NUM_CORES > 1 */

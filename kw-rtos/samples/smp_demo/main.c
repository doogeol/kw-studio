/* kw-rtos SMP demo.
 *
 * - worker threads: equal priority, any core -> round robin across all cores
 * - sensor actor:   pinned to core 1 (core 0 when there is no other), samples on
 *                   a periodic time event and publishes a pooled event
 * - logger actor:   subscribes to the samples; a line on the console for every hundredth
 *
 * Boot flow, the one of every firmware: core 0 runs main(), brings the console up with kw_dev_init(0), creates the
 * threads, starts the other cores with kw_arch_start_secondaries() and enters the scheduler. No thread runs before that
 * last call, on any core. A board without a console runs the same demo in silence. */
#include <kw/console.h>
#include <kw/device.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_fault.h>
#include <kw/kw_fw.h>

/* Relative to the lowest, because a board chooses the number of levels. The sensor, whose samples have a period, comes
 * before everything else; the workers are always ready to run. */
#define SENSOR_PRIO (KW_PRIO_LOWEST / 4)
#define LOGGER_PRIO (KW_PRIO_LOWEST / 2)
#define WORKER_PRIO (KW_PRIO_LOWEST - 2)
_Static_assert(SENSOR_PRIO < LOGGER_PRIO && LOGGER_PRIO <= WORKER_PRIO && WORKER_PRIO < KW_PRIO_LOWEST,
               "every KW_CFG_PRIO_LEVELS must give the threads of the demo this order");
#define SENSOR_CORE (KW_CFG_NUM_CORES > 1 ? 1 : 0)

/* ---- plain threads ----------------------------------------------------- */
#define NWORKERS 20
static kw_thread_t workers[NWORKERS];
static uint32_t worker_stacks[NWORKERS][128];
static kw_mutex_t stats_lock;
/* Rounds of the workers on each core. KW_USED: nothing in the image reads it, only a debugger or the test that runs the
 * demo on the simulator. */
KW_USED uint32_t work_done[KW_CFG_NUM_CORES];

static void worker(void *arg)
{
    (void)arg;
    for (;;) {
        volatile uint32_t i;
        for (i = 0; i < 10000; i++) { }         /* CPU-bound work */
        kw_mutex_lock(&stats_lock, KW_FOREVER);
        work_done[kw_core_id()]++;
        kw_mutex_unlock(&stats_lock);
    }
}

/* ---- event-driven part ------------------------------------------------- */
enum { SIG_SAMPLE_TICK = KW_SIG_USER, SIG_SAMPLE };
typedef struct { kw_event_t super; uint32_t value; kw_tick_t when; } sample_evt_t;

typedef struct { kw_actor_t super; kw_tevent_t tick; uint32_t seq; } sensor_t;
typedef struct { kw_actor_t super; } logger_t;

static sensor_t sensor;
static logger_t logger;
KW_USED uint32_t samples_received, last_sample;         /* as work_done */
static const kw_event_t *sensor_q[8], *logger_q[16];
static uint32_t sensor_stack[192], logger_stack[192];
static void *event_pool[16][4];

static int sensor_run(kw_actor_t *a, const kw_event_t *e)
{
    sensor_t *me = (sensor_t *)a;
    switch (e->sig) {
    case KW_SIG_ENTRY:
        kw_tevent_init(&me->tick, a, SIG_SAMPLE_TICK);
        kw_tevent_arm(&me->tick, KW_MS(10), KW_MS(10));
        return KW_HANDLED;
    case SIG_SAMPLE_TICK: {
        sample_evt_t *s = (sample_evt_t *)kw_event_new(sizeof(*s), SIG_SAMPLE);
        if (s) {
            s->value = me->seq++;
            s->when = kw_tick_get();
            kw_publish(&s->super);
        }
        return KW_HANDLED;
    }
    }
    return KW_IGNORED;
}

#define LINE_EVERY 100u         /* samples: a line per second */

static void print_sample(uint32_t n)
{
    char line[12];                      /* ten digits and the line feed */
    uint32_t i = sizeof line;

    line[--i] = '\n';
    do {
        line[--i] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n != 0u);
    kw_console_write("sample ", 7);
    kw_console_write(line + i, sizeof line - i);
}

static int logger_run(kw_actor_t *a, const kw_event_t *e)
{
    (void)a;
    if (e->sig == SIG_SAMPLE) {
        samples_received++;
        last_sample = ((const sample_evt_t *)e)->value;
        if (last_sample % LINE_EVERY == 0u)
            print_sample(last_sample);
        return KW_HANDLED;
    }
    return KW_IGNORED;
}

/* ---- a fault ----------------------------------------------------------- */
#ifdef KW_DT_CONSOLE
/* Prints the record. A thread that crashed ends, and the rest of the demo goes on. */
int kw_fault_hook(const kw_fault_info_t *info)
{
    kw_fault_print(info, kw_console_fault_putc, NULL);
    kw_console_fault_end();
    return KW_FAULT_KILL_THREAD;
}
#endif

/* ---- boot -------------------------------------------------------------- */
int main(void)
{
    uint32_t i;

    kw_kernel_init();
#if KW_CFG_DRIVER_MODEL
    (void)kw_dev_init(0);               /* the console, and what it needs */
#endif
    kw_console_puts("kw-rtos smp_demo\n");
    kw_fw_init();

    kw_mutex_init(&stats_lock);
    for (i = 0; i < NWORKERS; i++)
        if (kw_thread_create(&workers[i], "worker", worker, 0, worker_stacks[i],
                             sizeof(worker_stacks[i]), WORKER_PRIO,
                             KW_AFFINITY_ANY) != KW_OK)
            kw_fatal_hook(2, &workers[i]);

    if (kw_fw_pool_add(event_pool, sizeof(event_pool[0]), 16) != KW_OK ||
        kw_actor_start(&sensor.super, "sensor", SENSOR_PRIO, KW_CORE(SENSOR_CORE),
                       sensor_stack, sizeof(sensor_stack), sensor_q, 8,
                       sensor_run) != KW_OK ||
        kw_actor_start(&logger.super, "logger", LOGGER_PRIO, KW_AFFINITY_ANY,
                       logger_stack, sizeof(logger_stack), logger_q, 16,
                       logger_run) != KW_OK)
        kw_fatal_hook(2, NULL);
    kw_subscribe(&logger.super, SIG_SAMPLE);

    (void)kw_arch_start_secondaries();  /* a core that does not answer is left out */
    kw_kernel_start();                  /* never returns */
    return 0;
}

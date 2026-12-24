/* The ways that a program goes most often, one after another, with nobody else at work: tests/emu/paths/test_paths.py follows
 * every instruction and compares cycles, bytes, jumps through pointers, locks and reads of device states with
 * budgets.tsv. A new path is a function here (or in module.c, which calls the same from a loadable module), a line in
 * the table and a row in budgets.tsv. */
#include "../kernel/test_image.h"
#include "devicetree_generated.h"
#include <kw/kw_export.h>
#include <kw/kw_module.h>
#include "pathdev.h"
#include "paths.h"

#define DATA ((volatile struct pathdev_data *)kw_dev_path0.data)

/* The runner writes the module file and its length before the first instruction. */
KW_USED KW_NOINIT uint8_t path_file[4096];
KW_USED KW_NOINIT uint32_t path_file_size;
/* The runner reads these. */
KW_USED const struct path *path_rows[2];
KW_USED uint32_t path_counts[2];
KW_USED volatile uint32_t failed_row;
KW_USED volatile uint32_t path_line;

static KW_NOINIT uint8_t arena[4096] __attribute__((aligned(8)));
static kw_thread_t main_t, high_t;
static uint32_t main_stack[256], high_stack[128];

static kw_spinlock_t lock;
static kw_atomic_t word, other;
static kw_sem_t sem, gate;
static kw_mutex_t mutex;
static kw_msgq_t queue;
static uint32_t queue_buf[4], in[4] = { 1, 2, 3, 4 }, out[4];
static uint32_t woken;

FATAL_ENDS_THE_RUN

/* ---- the calls ----------------------------------------------------------------------------------- */
PATH(run_irq_lock, uint32_t key = kw_irq_lock(); kw_irq_unlock(key))
PATH(run_spin, uint32_t key = kw_spin_lock(&lock); kw_spin_unlock(&lock, key))
PATH(run_self, __asm volatile("" : : "r"(kw_thread_self())))
PATH(run_atomic, (void)kw_atomic_inc(&word))
PATH(run_give, (void)kw_sem_give(&sem))
PATH(run_take, (void)kw_sem_take(&sem, KW_FOREVER))
PATH(run_mutex, (void)kw_mutex_lock(&mutex, KW_FOREVER); (void)kw_mutex_unlock(&mutex))
PATH(run_msgq, (void)kw_msgq_send(&queue, in, KW_FOREVER); (void)kw_msgq_recv(&queue, out, KW_FOREVER))
PATH(run_wake, (void)kw_sem_give(&gate))
PATH(run_device, (void)kw_path_set(&kw_dev_path0, 7))
PATH(run_line, __asm volatile("nop"))          /* the runner raises the line meanwhile */

/* ---- around them --------------------------------------------------------------------------------- */
static void before_atomic(void) { kw_atomic_set(&word, 0); }
static int after_atomic(void) { return kw_atomic_get(&word) == 1u; }
static void before_give(void) { kw_sem_init(&sem, 0, 0); }
static void before_take(void) { kw_sem_init(&sem, 1, 0); }
static int after_give(void) { return sem.count == 1u; }
static int after_take(void) { return sem.count == 0u; }
static void before_mutex(void) { kw_mutex_init(&mutex); }
static int after_mutex(void) { return mutex.owner == NULL && kw_thread_self()->mutexes == 0u; }
static void before_msgq(void) { kw_msgq_init(&queue, queue_buf, sizeof(in), 1); }
static int after_msgq(void) { return out[0] == 1u && out[3] == 4u; }
static void before_wake(void) { woken = 0; }
static int after_wake(void) { return woken == 1u; }
static void before_device(void) { DATA->value = 0; }
static int after_device(void) { return DATA->value == 7u; }
static void before_line(void) { DATA->handled = 0; }
static int after_line(void) { return DATA->handled == 1u; }

static const struct path rows[] = {
    { "kw_irq_lock+unlock",     NULL,          run_irq_lock, NULL },
    { "kw_spin_lock+unlock",    NULL,          run_spin,     NULL },
    { "kw_thread_self",         NULL,          run_self,     NULL },
    { "kw_atomic_inc",          before_atomic, run_atomic,   after_atomic },
    { "kw_sem_give",            before_give,   run_give,     after_give },
    { "kw_sem_take",            before_take,   run_take,     after_take },
    { "kw_mutex_lock+unlock",   before_mutex,  run_mutex,    after_mutex },
    { "kw_msgq_send+recv 16 B", before_msgq,   run_msgq,     after_msgq },
    { "wake and back",          before_wake,   run_wake,     after_wake },
    { "one-jump class call",    before_device, run_device,   after_device },
    { "line to handler",        before_line,   run_line,     after_line },
};

/* ---- what the module uses ------------------------------------------------------------------------ */
void path_add(const struct path *more, uint32_t count)
{
    path_rows[1] = more;
    path_counts[1] = count;
}

/* More urgent than the thread that measures: it runs as soon as the gate opens, and waits there again. */
static void high_thread(void *arg)
{
    (void)arg;
    for (;;) {
        (void)kw_sem_take(&gate, KW_FOREVER);
        woken++;
    }
}

/* The runner measures from the entry of run() to its return. */
KW_USED __attribute__((noinline, noclone)) void path_call(void (*run)(void))
{
    run();
    __asm volatile("" : : : "memory");
}

static void main_thread(void *arg)
{
    uint32_t t, i, turn;

    (void)arg;
    path_line = KW_DT_PATH0_IRQ;
    if (kw_dev_init(1) != 0)
        finish(1);
    if (path_file_size != 0u &&
        (kw_mod_init(arena, sizeof(arena)) != KW_OK || kw_mod_load(path_file, path_file_size, 0, NULL) != KW_OK))
        finish(2);
    kw_thread_yield();                          /* the thread of the module adds its rows and waits */
    if (path_file_size != 0u && path_counts[1] == 0u)
        finish(3);
    path_rows[0] = rows;
    path_counts[0] = sizeof(rows) / sizeof(rows[0]);
    for (t = 0; t < 2u; t++)
        for (i = 0; i < path_counts[t] * KW_CFG_NUM_CORES; i++) {
            const struct path *p = &path_rows[t][i / KW_CFG_NUM_CORES];

            failed_row = 100u * t + i / KW_CFG_NUM_CORES + 1u;
            if (p->before != NULL)
                p->before();
            /* The way through the software lock depends on whose turn it is, and each operation passes the turn on: every
             * path runs once for each. */
            for (turn = i % KW_CFG_NUM_CORES; turn != 0u; turn--)
                (void)kw_atomic_inc(&other);
            path_call(p->run);
            if (p->after != NULL && !p->after())
                finish(4);
        }
    failed_row = 0;
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    if (kw_dev_init(0) != 0)
        finish(5);
    kw_sem_init(&gate, 0, 1);
    (void)kw_thread_create(&high_t, "high", high_thread, NULL, high_stack, sizeof(high_stack), 1, KW_CORE(0));
    (void)kw_thread_create(&main_t, "main", main_thread, NULL, main_stack, sizeof(main_stack), 3, KW_CORE(0));
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

/* ---- for the module ------------------------------------------------------------------------------- */
KW_EXPORT_HEADER(app, "paths.h");
KW_EXPORT_HEADER(app, "pathdev.h");
KW_EXPORT(app, path_add);
KW_EXPORT_THIN(app, kw_path_set);

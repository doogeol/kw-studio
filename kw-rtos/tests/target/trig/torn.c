/* A frame starts at any instruction of the soft stage between two entries of a standing list. The first entry takes longer
 * than soft_deadline, so the second one is always late: past the deadline of its own frame, or behind the start of the next.
 * It must never run. The runner, tests/emu/run_torn.py, raises the line of the source one instruction later in every round. */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>
#include <kw/kw_trig.h>

#define ROUNDS 160u             /* more than there are instructions between the two entries */

/* `armed` is set by a round and cleared by the runner when it has raised the line. */
KW_USED volatile uint32_t failed_at, armed, rounds, ran, deadlines, drops;

static kw_trig_t trig;
static kw_thread_t t_main;
static uint32_t s_main[224];

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

int kw_soc_irq(uint32_t line)
{
    MUST(line == KW_DT_SOURCE_IRQ);
    kw_trig_fire(&trig);
    return 1;
}

KW_USED void fn_long(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t t = kw_arch_cycles_local();

    (void)arg;
    (void)c;
    while (kw_arch_cycles_local() - t < 3000u) { }
}

static void fn_second(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    (void)c;
    ran++;
}

static void on_miss(const kw_trig_ctx_t *c, int reason)
{
    if (c->ent != NULL && c->ent->fn == fn_second) {
        deadlines += reason == KW_TRIG_MISS_DEADLINE;
        drops += reason == KW_TRIG_MISS_DROP;
    }
}

static const kw_trig_cfg_t cfg = { .on_miss = on_miss, .max_hard = 1, .max_soft = 1, .max_jobs = 1, .soft_deadline = 2000 };
static const kw_trig_ent_t ent[] = { { fn_long, NULL, 0, KW_TRIG_SOFT, 0, 0 }, { fn_second, NULL, 0, KW_TRIG_SOFT, 0, 0 } };
static const kw_trig_set_t set = { ent, 0, 2, 0 };

static void run(void *arg)
{
    (void)arg;
    MUST(kw_trig_set_swap(&trig, &set, NULL) == 0);
    MUST(kw_arch_irq_enable(KW_DT_SOURCE_IRQ, KW_DT_SOURCE_IRQ_PRIO) == KW_OK);
    for (rounds = 0; rounds < ROUNDS; rounds++) {
        uint32_t n = kw_trig_frame(&trig) + 1u;

        armed = 1;
        kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
        MUST(kw_trig_wait(&trig, n, 1000) == KW_OK);
        armed = 0;                      /* the last rounds find no instruction left */
        MUST(kw_trig_wait(&trig, kw_trig_frame(&trig), 1000) == KW_OK);
    }
    MUST(ran == 0u && drops != 0u && deadlines != 0u);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_trig_init(&trig, &cfg) == KW_OK);
    (void)kw_thread_create(&t_main, "main", run, NULL, s_main, sizeof(s_main), 8, KW_AFFINITY_ANY);
    kw_kernel_start();
    return 0;
}

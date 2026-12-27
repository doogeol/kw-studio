/* See doc_snip.h.
 * doc_snip.h를 본다. */
#include <stdarg.h>
#include "doc_snip.h"
#include <kw/fmt.h>
#include <kw/kw_arch.h>

#if KW_CFG_SIM_BUS
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "kw_sim.h"
static void put(char c) { putchar(c); }
static void leave(void) { fflush(stdout); exit(0); }
#else                                                   /* scripts/kwemu or QEMU / scripts/kwemu 또는 QEMU */
#include "../target/test_host.h"
static void put(char c) { test_putc(c); }
static void leave(void) { test_exit(0u); }
#endif

static int flush(struct kw_fmt_out *o)
{
    uint32_t i;

    for (i = 0; i < o->len; i++)
        put(o->buf[i]);
    o->len = 0;
    return 0;
}

void doc_print(const char *fmt, ...)
{
    char buf[32];
    struct kw_fmt_out o = { buf, 0, sizeof buf, flush, NULL };
    va_list ap;

    va_start(ap, fmt);
    (void)kw_vfmt(&o, fmt, ap);
    va_end(ap);
}

struct call {
    void (*fn)(void *);
    void *arg;
    kw_sem_t done;
};

static void expired(void *p)
{
    struct call *c = p;

    c->fn(c->arg);
    (void)kw_sem_give(&c->done);
}

void doc_interrupt(void (*fn)(void *), void *arg)
{
    struct call c = { .fn = fn, .arg = arg };
    kw_timer_t t;

    kw_sem_init(&c.done, 0, 1);
    kw_timer_init(&t, expired, &c);
    (void)kw_timer_start(&t, 1, 0);
    (void)kw_sem_take(&c.done, KW_FOREVER);
}

static kw_thread_t main_thread;
static uint32_t main_stack[384] __attribute__((aligned(8)));

static void run(void *arg)
{
    (void)arg;
    doc_main();
    leave();
}

int main(void)
{
    kw_kernel_init();
    if (kw_thread_create(&main_thread, "main", run, NULL, main_stack, sizeof main_stack, DOC_PRIO, KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, NULL);
#if KW_CFG_SIM_BUS
    kw_sim_boot(KW_CFG_NUM_CORES);
    kw_sim_start_ticker(300);
    for (;;)
        pause();
#else
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
#endif
    return 0;
}

/* See mmc_shell.h. The bus calls a model with its lock held, so nothing here needs one. */
#include <stddef.h>
#include "mmc_shell.h"

static struct {
    struct kw_sim_region inner;
    int state;
    uint32_t seen[0x400];               /* by offset / 4: the last value read there */
    uint32_t delay, left;               /* of the interrupt line; accesses to go, 0: none is on its way */
    uint32_t line;
    int level;                          /* what the model says */
} s;

static void irq_out(int level) { kw_sim_host_env.irq_set(kw_sim_host_env.host, s.line, level); }

static void irq_set(void *host, uint32_t line, int level)
{
    (void)host;
    s.line = line;
    if (level != 0 && s.level != 0)
        return;                         /* on its way, or there */
    s.level = level;
    s.left = level != 0 ? s.delay : 0u;
    if (s.left == 0u && s.state == SHELL_OPEN)
        irq_out(level);
}

static void step(void)
{
    if (s.left != 0u && --s.left == 0u)
        irq_out(1);
}

static uint32_t shell_read(void *model, uint32_t off, uint32_t width)
{
    uint32_t v;

    (void)model;
    if (s.state != SHELL_OPEN)
        return s.state == SHELL_DEAD ? 0u : s.seen[off / 4u % 0x400u] >> 8u * (off % 4u);
    v = s.inner.ops->read(s.inner.model, off, width);
    s.seen[off / 4u % 0x400u] = v << 8u * (off % 4u);
    step();
    return v;
}

static void shell_write(void *model, uint32_t off, uint32_t width, uint32_t value)
{
    (void)model;
    if (s.state != SHELL_OPEN)
        return;
    s.inner.ops->write(s.inner.model, off, width, value);
    step();
}

static void shell_tick(void *model)
{
    (void)model;
    if (s.state != SHELL_OPEN)
        return;
    if (s.inner.ops->tick != NULL)
        s.inner.ops->tick(s.inner.model);
    if (s.left != 0u) {
        s.left = 0;                     /* time passes: the processor waits, and nothing keeps the interrupt from it */
        irq_out(1);
    }
}

struct kw_sim_region mmc_shell(const struct kw_sim_region *r)
{
    static const struct kw_sim_model_ops ops = { .read = shell_read, .write = shell_write, .tick = shell_tick };
    struct kw_sim_region outer = *r;

    s.inner = *r;
    outer.ops = &ops;
    outer.model = &s;
    return outer;
}

const struct kw_sim_env *mmc_shell_env(void)
{
    static struct kw_sim_env env;

    env = kw_sim_host_env;
    env.irq_set = irq_set;
    return &env;
}

static void set(void *arg)
{
    s.state = *(const int *)arg;
    if (s.state == SHELL_OPEN && s.inner.ops->tick != NULL)
        s.inner.ops->tick(s.inner.model);       /* it learns that time has passed */
    if (s.level != 0 && s.left == 0u)
        irq_out(s.state == SHELL_OPEN);
}

struct access { uint32_t off, width, value; };
static void poke(void *arg)
{
    const struct access *a = arg;

    s.inner.ops->write(s.inner.model, a->off, a->width, a->value);
}

void mmc_shell_poke(uint32_t off, uint32_t width, uint32_t value)
{
    struct access a = { off, width, value };

    kw_sim_bus_call(poke, &a);
}

void mmc_shell_set(int state) { kw_sim_bus_call(set, &state); }
void mmc_shell_irq_delay(uint32_t n) { s.delay = n; }

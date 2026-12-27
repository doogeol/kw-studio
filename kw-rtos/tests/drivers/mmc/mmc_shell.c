/* See mmc_shell.h. The bus calls a model with its lock held, so nothing here needs one.
 * mmc_shell.h를 참조한다. 버스가 잠금을 잡고 모델을 호출하므로 여기서는 따로 잠금이 필요 없다. */
#include <stddef.h>
#include "mmc_shell.h"

static struct {
    struct kw_sim_region inner;
    int state;
    uint32_t seen[0x400];               /* by offset / 4: the last value read there / 오프셋 / 4별로 마지막에 읽은 값 */
    uint32_t delay, left;               /* of the interrupt line; accesses to go, 0: none is on its way
                                         * 인터럽트 선의 상태와 남은 접근 횟수. 0이면 오는 중인 인터럽트가 없다. */
    uint32_t line;
    int level;                          /* what the model says / 모델이 알리는 값 */
    struct { uint32_t off, width, mask, left, bits; } reset[2];     /* bits read 1 for `left` more reads
         * 앞으로 `left`번 더 읽을 때까지 비트가 1로 읽힌다. */
    uint32_t slow, accesses;
    uint64_t moved;                     /* the last step of time that reached the model / 모델에 전달된 마지막 시간 단계 */
    int (*on)(void);
    int quiet;
} s;

static int clocked(void) { return s.on == NULL || s.on(); }
static int frozen(void) { return s.state == SHELL_DEAD || s.state == SHELL_STUCK || !clocked(); }

/* 1: the access goes nowhere, whatever the state.
 * 1이면 어떤 상태에서도 접근이 전달되지 않는다. */
static int refused(uint32_t off)
{
    s.accesses++;
    if (clocked())
        return 0;
    kw_sim_host_env.violation(kw_sim_host_env.host, "mmc_shell: access while the bus clock of the controller is off", off, 0);
    return 1;
}

/* The reset bits among the `width` bytes at off, as they read now.
 * off부터 `width`바이트 안의 리셋 비트가 지금 읽히는 값 */
static uint32_t reset_bits(uint32_t off, uint32_t width)
{
    uint32_t i, v = 0;

    for (i = 0; i < 2u; i++) {
        if (s.reset[i].mask == 0u || off != s.reset[i].off || width != s.reset[i].width)
            continue;
        if (s.state == SHELL_RESET_LIVE)
            v |= s.reset[i].mask;
        else if (s.reset[i].left != 0u && s.reset[i].left-- != 0u)
            v |= s.reset[i].bits;
    }
    return v;
}

static void irq_out(int level) { kw_sim_host_env.irq_set(kw_sim_host_env.host, s.line, level); }

static void irq_set(void *host, uint32_t line, int level)
{
    (void)host;
    s.line = line;
    if (level != 0 && s.level != 0)
        return;                         /* on its way, or there / 오는 중이거나 이미 도착했다. */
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
    if (refused(off) || s.state == SHELL_DEAD || s.state == SHELL_DEAD_LIVE)
        return 0u;
    if (s.state != SHELL_OPEN)
        return s.seen[off / 4u % 0x400u] >> 8u * (off % 4u) | reset_bits(off, width);
    v = s.inner.ops->read(s.inner.model, off, width) | reset_bits(off, width);
    s.seen[off / 4u % 0x400u] = v << 8u * (off % 4u);
    step();
    return v;
}

static void shell_write(void *model, uint32_t off, uint32_t width, uint32_t value)
{
    uint32_t i;

    (void)model;
    if (s.quiet)
        kw_sim_host_env.violation(kw_sim_host_env.host, "mmc_shell: a write to a controller that nobody may use now", off, value);
    if (refused(off) || s.state != SHELL_OPEN)
        return;
    for (i = 0; i < 2u; i++)
        if (s.slow != 0u && off == s.reset[i].off && width == s.reset[i].width && (value & s.reset[i].mask) != 0u) {
            s.reset[i].left = s.slow;
            s.reset[i].bits = value & s.reset[i].mask;
        }
    s.inner.ops->write(s.inner.model, off, width, value);
    step();
}

/* With a fault that leaves the bus side alive: so slow that a transfer is still under way when its driver gives up.
 * 버스 쪽은 동작하는 오류다. 너무 느려 드라이버가 포기할 때도 전송이 진행 중이다. */
#define LIVE_US 1200000u

static void shell_tick(void *model)
{
    const uint64_t now = kw_sim_host_env.now_us(kw_sim_host_env.host);

    (void)model;
    if (frozen() || (s.state != SHELL_OPEN && now - s.moved < LIVE_US))
        return;
    s.moved = now;
    if (s.inner.ops->tick != NULL)
        s.inner.ops->tick(s.inner.model);
    if (s.left != 0u && s.state == SHELL_OPEN) {
        s.left = 0;                     /* time passes: the processor waits, and nothing keeps the interrupt from it
                                         * 시간이 흐른다. 프로세서는 기다리고 인터럽트 전달을 막는 것은 없다. */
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
    s.moved = kw_sim_host_env.now_us(kw_sim_host_env.host);
    if (s.state == SHELL_OPEN && clocked() && s.inner.ops->tick != NULL)
        s.inner.ops->tick(s.inner.model);       /* it learns that time has passed / 시간이 지난 것을 알게 된다. */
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
void mmc_shell_quiet(int on) { s.quiet = on; }
void mmc_shell_irq_delay(uint32_t n) { s.delay = n; }
void mmc_shell_slow_reset(uint32_t n) { s.slow = n; }
void mmc_shell_clocked(int (*on)(void)) { s.on = on; }
uint32_t mmc_shell_accesses(void) { return s.accesses; }

void mmc_shell_reset_bits(uint32_t off, uint32_t width, uint32_t mask)
{
    const uint32_t i = s.reset[0].mask != 0u && s.reset[0].off != off;

    s.reset[i].off = off;
    s.reset[i].width = width;
    s.reset[i].mask = mask;
}

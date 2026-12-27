/* See target_bench.h.
 * target_bench.h 참조 */
#include <stdlib.h>
#include "target_bench.h"

int checks, failures;
void (*bench_on_hold)(void);
int bench_broken;

void world_step(void) { kw_sim_time_advance(1); }

void bench_stop(const char *file, int line, const char *what)
{
    printf("FAIL %s:%d %s\n%d cores, %d checks, %d failures\n", file, line, what, KW_CFG_NUM_CORES, checks, failures);
    exit(1);
}

uint32_t rnd(void)
{
    static uint64_t s = 88172645463325252ull;

    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return (uint32_t)(s >> 16);
}

void bench_reset(int prefetch, int auto_ack)
{
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof(struct kw_devstate));
    memset(DATA, 0, sizeof *DATA);
    world_power_on();
    hw.prefetch = (uint8_t)prefetch;
    hw.auto_ack = (uint8_t)auto_ack;
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(BUS));
    if (auto_ack)
        DATA->bus.tcaps &= (uint8_t)~KW_I2C_TCAP_ADDR_NACK;
    bench_on_hold = NULL;
    bench_broken = 0;
}

static void settle(void)
{
    uint32_t left = 100;

    while (kw_sim_irq_level(KW_DT_I2C0_IRQ)) {
        CHECK(left-- != 0u);
        world_step();
    }
}

static int command(enum xi2c_model_ext what, uint32_t arg)
{
    uint32_t left = 200;
    int r = -1;

    bench_broken = 0;
    other_begin(what, arg);
    while (!xi2c_model_ext_done(&hw, &r)) {
        CHECK(left-- != 0u);                        /* the clock would be held for ever / 클록을 끝없이 잡게 된다. */
        if (DATA->held != 0u) {
            CHECK(bench_on_hold != NULL);
            bench_on_hold();
        }
        world_step();
    }
    settle();
    return r;
}

int  bench_start(uint32_t addr, int read) { return command(XI2C_EXT_START, addr << 1 | (read != 0)); }
int  bench_write(uint32_t byte)           { return command(XI2C_EXT_WRITE, byte); }
int  bench_read(int ack)                  { return command(XI2C_EXT_READ, ack != 0); }
void bench_stop_condition(void)           { (void)command(XI2C_EXT_STOP, 0); }

void bench_error(void)
{
    int r;

    other_begin(XI2C_EXT_ERROR, 0);
    while (!xi2c_model_ext_done(&hw, &r))
        world_step();
    settle();
    bench_broken = 1;
}

void bench_pass_ms(uint32_t ms)
{
    while (ms-- != 0u)
        kw_sim_time_advance(1000);
}

int bench_put(uint32_t addr, const void *buf, int n, int stop)
{
    const uint8_t *b = buf;
    int i = 0;

    if (bench_start(addr, 0))
        while (i < n && bench_write(b[i]))
            i++;
    if (stop)
        bench_stop_condition();
    return i;
}

int bench_get(uint32_t addr, uint8_t *buf, int n)
{
    int i, ack = bench_start(addr, 1);

    for (i = 0; ack && i < n; i++)
        buf[i] = (uint8_t)bench_read(i != n - 1);
    bench_stop_condition();
    return ack ? n : 0;
}

/* The examples of samples/i2c_target on one or two simulated cores. The other controller of the bus is tests/emu/kernel/run_i2c.py;
 * it chooses with `want` which own addresses are served and looks at the results in RAM. */
#include "../kernel/test_image.h"
#include "../../../samples/i2c_target/examples.h"
#include "devicetree_generated.h"

FATAL_ENDS_THE_RUN

/* A table of 256 lines with one byte each, for the time that a lookup takes. */
#define L1(n)   { .sub = (n), .len = 1, .flags = KW_I2C_L_RW, .mem = &big_mem[n] }
#define L4(n)   L1(n), L1((n) + 1), L1((n) + 2), L1((n) + 3)
#define L16(n)  L4(n), L4((n) + 4), L4((n) + 8), L4((n) + 12)
#define L64(n)  L16(n), L16((n) + 16), L16((n) + 32), L16((n) + 48)
static uint8_t big_mem[256];
static const struct kw_i2c_line big_lines[] = { L64(0), L64(64), L64(128), L64(192) };
KW_I2C_MAP_DEFINE(big_map, big_lines, 2, 0);
static struct kw_i2c_port big_port;

KW_USED volatile uint32_t ready, want, have;    /* the runner may begin; set of addresses that it wants, and that is served */
KW_USED volatile int32_t e6_result;
static kw_thread_t main_thread, line_thread;
static uint32_t main_stack[256] TEST_STACK, line_stack[256] TEST_STACK;
static kw_sem_t line_go;

#define MUST(c) do { if (!(c)) finish(0x100u + __LINE__); } while (0)

static void line(void *arg)
{
    (void)arg;
    while (kw_sem_take(&line_go, KW_FOREVER) == KW_OK)
        e6_result = e6_wait(400);
}

static void serve(void *arg)
{
    const struct kw_device *bus = KW_DT_ALIAS_I2C0;

    (void)arg;
    MUST(kw_dev_init(1) == 0 && kw_dev_is_ready(bus));
    ready = 1;
    for (;;) {
        switch (want) {
        case 1:
            MUST(e1_start(bus) == KW_OK && e2_start(bus) == KW_OK && e3_start(bus) == KW_OK);
            break;
        case 2:
            e1_set_status(0xBEEF);
            (void)kw_sem_give(&line_go);
            break;
        case 3:
            e1_stop();
            e2_stop();
            e3_stop();
            MUST(e5_start(bus) == KW_OK && e7_start(bus) == KW_OK);
            MUST(kw_i2c_map_bind(&big_port, &big_map, bus, 0x51, NULL, 0) == KW_OK);
            break;
        case 4:
            e5_stop();
            e7_stop();
            MUST(kw_i2c_map_unbind(&big_port) == KW_OK && bus->state->refs == 0u);
            finish(0);
        default:
            break;
        }
        have = want;
        while (want == have)
            (void)kw_thread_sleep(1);
    }
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_dev_init(0) == 0);
    kw_sem_init(&line_go, 0, 1);
    MUST(examples_init(8) == KW_OK);
    MUST(kw_thread_create(&main_thread, "serve", serve, NULL, main_stack, sizeof main_stack, 6, KW_CORE(0)) == KW_OK);
    MUST(kw_thread_create(&line_thread, "line", line, NULL, line_stack, sizeof line_stack, 7, KW_AFFINITY_ANY) == KW_OK);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

/* The simulated bus of the tests of class spmi, see spmi_world.h.
 * spmi 클래스 테스트의 시뮬레이션 버스다. spmi_world.h를 참조한다. */
#include "spmi_world.h"

struct xspmi_model hw;
struct spmi_bus_model wires;
struct spmi_slave *s3, *s5, *s6, *s7;
uint32_t clockless;
static uint32_t seen;                           /* sequences that world_trace() has returned / world_trace()가 반환한 시퀀스 */

static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width; (void)value; (void)is_write;
    if (addr - KW_DT_SPMI0_REG_BASE < KW_DT_SPMI0_REG_SIZE && simclk_on[1] <= 0)
        clockless++;
}

void world_power_on(void)
{
    static const struct kw_sim_region region = {
        KW_DT_SPMI0_REG_BASE, KW_DT_SPMI0_REG_SIZE, &xspmi_model_ops, &hw, "spmi0"
    };
    const struct kw_sim_model_cfg none = { .irq = { 0 } };
    const struct kw_sim_model_cfg cfg = { .irq = { KW_DT_SPMI0_IRQ }, .link = { &wires } };

    spmi_bus_model_init(&wires, &kw_sim_host_env, &none);
    s3 = spmi_bus_model_add(&wires, 3, 0, 1u << 9);
    s5 = spmi_bus_model_add(&wires, 5, 1, 0);
    s6 = spmi_bus_model_add(&wires, 6, 1, 0);
    s7 = spmi_bus_model_add(&wires, 7, 0, 1u << 9);
    xspmi_model_init(&hw, &kw_sim_host_env, &cfg);
    CHECK(kw_sim_bus_map(&region) == KW_OK);
    kw_sim_watch(watch, NULL);
    clockless = 0;
    seen = 0;
    memset(simclk_on, 0, sizeof simclk_on);
    simclk_fail = KW_OK;
}

const char *world_trace(void)
{
    static char text[SPMI_TRACE * 20u];
    uint32_t n = 0;

    text[0] = '\0';
    for (; seen < wires.count; seen++) {
        const struct spmi_trace *t = &wires.trace[seen % SPMI_TRACE];

        n += (uint32_t)snprintf(text + n, sizeof text - n, "%s%02X/%u%s", n != 0u ? " " : "", t->cmd, t->id,
                                t->group ? "g" : "");
        if (t->cmd < 0x10u || (t->cmd >= 0x20u && t->cmd < 0x40u))
            n += (uint32_t)snprintf(text + n, sizeof text - n, "@%X", t->addr);
        if (n >= sizeof text - 20u)
            break;
    }
    seen = wires.count;
    return text;
}

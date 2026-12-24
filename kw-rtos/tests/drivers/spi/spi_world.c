/* The controllers of spi.overlay.dts on the simulated bus. */
#include "devicetree_generated.h"
#include "kw_sim_bus.h"
#include <kw/dtcfg/xspi.h>
#include "spi_world.h"

struct xspi_model spi_hw[4];

void spi_world_map(const struct kw_sim_env *env)
{
    static const uintptr_t base[4] = { KW_DT_SPI0_REG_BASE, KW_DT_SPI1_REG_BASE, KW_DT_SPI2_REG_BASE, KW_DT_SPI3_REG_BASE };
    static const char *const name[4] = { "spi0", "spi1", "spi2", "spi3" };
    static struct kw_sim_region r[4];
    uint32_t i;

    for (i = 0; i < 4u; i++) {
        struct kw_sim_model_cfg cfg = { .param = { SPI_WORLD_HZ, i == 0u ? ((const struct xspi_cfg *)kw_dev_spi0.cfg)->lines : i == 1u ? 1u : 4u } };

        xspi_model_init(&spi_hw[i], env, &cfg);
        r[i] = (struct kw_sim_region){ base[i], 0x10u, &xspi_model_ops, &spi_hw[i], name[i] };
        if (kw_sim_bus_map(&r[i]) != KW_OK)
            kw_sim_violation("spi_world: cannot map a model", base[i], i);
    }
}

/* Chip models behind the controllers of the SPI test world (nor_world.h).
 * SPI 테스트 환경의 컨트롤러에 연결된 칩 모델이다(nor_world.h). */
#include <string.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "nor_world.h"
#include "spi/spi_owner.h"

struct nor_chip nor_hw;
uint8_t nor_array[NOR_ARRAY];
struct spi_nor_cfg nor_conf;
struct spi_nor_data nor_priv;
struct kw_devstate nor_state_;
const struct kw_device nor = { &spi_nor_api, &nor_conf, &nor_priv, &nor_state_, &kw_drv_spi_nor };

static void world(const struct kw_device *bus, uint32_t part, uint32_t keep)
{
    static const struct kw_device *const buses[4] = { &kw_dev_spi0, &kw_dev_spi1, &kw_dev_spi2, &kw_dev_spi3 };
    const struct kw_sim_model_cfg cfg = { .param = { part, keep }, .link = { nor_array } };
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    spi_world_map(&kw_sim_host_env);
    nor_chip_init(&nor_hw, &kw_sim_host_env, &cfg);
#if KW_DT_CLASS_DMA > 0
    kw_dev_dma0.state->state = KW_DEV_STARTING;             /* what the driver core does / 드라이버 코어가 하는 일 */
    if (kw_dev_dma0.drv->probe(&kw_dev_dma0) != KW_OK)
        kw_sim_violation("nor_world: the DMA controller does not start", 0, 0);
    kw_dev_dma0.state->state = KW_DEV_READY;
#endif
    for (i = 0; i < 4u; i++) {
        spi_world_attach(i, 0, &nor_hw.pins);
        memset(buses[i]->state, 0, sizeof *buses[i]->state);
        buses[i]->state->state = KW_DEV_STARTING;
        if (buses[i]->drv->probe(buses[i]) != KW_OK)
            kw_sim_violation("nor_world: a controller does not start", i, 0);
        buses[i]->state->state = KW_DEV_READY;
    }
    kw_stub_start();
    memset(&nor_conf, 0, sizeof nor_conf);
    memset(&nor_priv, 0, sizeof nor_priv);
    memset(&nor_state_, 0, sizeof nor_state_);
    nor_conf.bus = bus;
    kw_spi_test_flash = (struct kw_spi_flash_cs){ &nor, bus, 0u };
    nor_conf.max_hz = 50000000u;
    nor_conf.prog_ms = 5u;
    nor_conf.erase_ms = 400u;
    nor_conf.part = nor_hw.p->shared ? nor_hw.p->kw_part : 0u;
    nor_conf.rx_width = nor_conf.tx_width = 4u;
    nor_conf.flags = SPI_NOR_F_PERM;
}
void nor_world(const struct kw_device *bus, uint32_t part) { world(bus, part, 0); }
void nor_world_keep(const struct kw_device *bus, uint32_t part) { world(bus, part, 1); }

int nor_start_(void)
{
    int r;

    nor_state_.state = KW_DEV_STARTING;
    r = nor.drv->probe(&nor);
    nor_state_.state = r == KW_OK ? KW_DEV_READY : KW_DEV_FAILED;
    return r;
}

uint32_t nor_sr_commands(void) { return nor_hw.count[0x01] + nor_hw.count[0x31] + nor_hw.count[0x11]; }

static int is_free(const struct kw_device *bus) { return ((struct kw_spi_bus *)bus->data)->lock.nest == 0u; }
int nor_buses_free(void) { return is_free(&kw_dev_spi0) && is_free(&kw_dev_spi1) && is_free(&kw_dev_spi2) && is_free(&kw_dev_spi3); }

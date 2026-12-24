/* Host test of the clocks of the SPI controllers and of the DMA controller behind them, on the kernel stand-in: every enable is
 * taken back once, on each way out of a probe and of a resume, too. The SPI controller goes to sleep before the DMA controller
 * and wakes up behind it. spi0 and spi1 are an xspi, spi3 is an xqspi. */
#include <stdio.h>
#include <string.h>
#include "devicetree_generated.h"
#include <kw/drivers/spi.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "simclk.h"
#include "spi_world.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 60) \
        printf("FAIL %s:%d %s   [%s]\n", __FILE__, __LINE__, #c, kw_sim_last_violation()); } } while (0)

static const struct { const struct kw_device *dev; uintptr_t base; } spi[3] = {
    { &kw_dev_spi0, KW_DT_SPI0_REG_BASE }, { &kw_dev_spi1, KW_DT_SPI1_REG_BASE }, { &kw_dev_spi3, KW_DT_SPI3_REG_BASE },
};
static uint8_t in[1024] __attribute__((aligned(32)));

/* Every access of a register: the clock of its device is on, and that of the DMA controller. */
static uint32_t dark, accesses;
static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    uint32_t i;

    (void)arg; (void)width; (void)value; (void)is_write;
    for (i = 0; i < 3u; i++) {
        if (addr - spi[i].base < 0x20u) {
            accesses++;
            dark += simclk_on[1u + i] != 1 || simclk_on[0] != 1;
        }
    }
    if (addr - KW_DT_DMA0_REG_BASE < 0x1000u)
        dark += simclk_on[0] != 1;
}
static int all(int n) { return simclk_on[0] == n && simclk_on[1] == n && simclk_on[2] == n && simclk_on[3] == n; }

static uint32_t clock(struct spi_slave *s, uint32_t out, uint32_t driven) { (void)s; (void)out; (void)driven; return 0xFu; }
static void sel(struct spi_slave *s, int on, uint32_t mode, uint32_t hz) { (void)s; (void)on; (void)mode; (void)hz; }
static struct spi_slave ones = { sel, clock };

static int read_from(uint32_t i)                    /* 512 bytes, by DMA */
{
    static const struct kw_spi_config cfg = { 25000000u, KW_SPI_MODE_0, 8u, 0u, 0u };
    const struct kw_spi_mem_op op = { .opcode = 0x03u, .addr_len = 3u, .data.in = in, .len = 512u };
    int r;

    memset(in, 0, sizeof in);
    r = kw_spi_mem(spi[i].dev, &cfg, &op);
    return r == KW_OK && (in[0] != 0xFFu || in[511] != 0xFFu || in[512] != 0u) ? 1 : r;
}

static void world(void)
{
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    spi_world_map(&kw_sim_host_env);
    for (i = 0; i < 4u; i++) {
        spi_world_forget(i);
        spi_world_attach(i, 0, &ones);
    }
    spi_world_unclaim();
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof *kw_devices[i]->state);
    memset(simclk_on, 0, sizeof simclk_on);
    simclk_fail = KW_OK;
    dark = accesses = 0u;
    kw_sim_watch(watch, NULL);
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && all(1));
}
#define CLEAN() CHECK(dark == 0u && accesses != 0u && kw_sim_violations == 0u && kw_sim_dma_live() == SPI_WORLD_MAPPED)

static void test_sleep(void)
{
    uint32_t i, n;

    world();
    for (n = 0; n < 3u; n++) {
        for (i = 0; i < 3u; i++)
            CHECK(read_from(i) == KW_OK);
        CHECK(kw_pm_suspend() == KW_OK && all(0) && read_from(n) == KW_ENODEV);
        CHECK(kw_pm_resume() == 0 && all(1));
    }
    CHECK(spi_world_starts != 0u && spi_world_dma(0)->min == 128u && spi_world_dma(3)->min == 128u);
    CLEAN();
}

/* Suspend and remove wait for the transfer that runs, by taking the lock of the bus. */
static void test_waits(void)
{
    uint32_t i, k;

    for (i = 0; i < 3u; i++) {
        for (k = 0; k < 2u; k++) {
            const struct kw_device *dev = spi[i].dev;
            struct kw_spi_bus *bus = dev->data;

            world();
            bus->lock.owner = (kw_thread_t *)&ones;         /* somebody; the stand-in lets him go when a caller has to wait */
            if (k == 0u)
                CHECK(dev->drv->suspend(dev) == KW_OK);
            else
                dev->drv->remove(dev);
            CHECK(bus->lock.owner == NULL && simclk_on[1u + i] == 0);
            CLEAN();
        }
    }
}

/* A resume that does not work leaves the clock off; the suspend and the remove behind it take nothing back a second time. */
static void test_failed_resume(void)
{
    uint32_t i;

    for (i = 0; i < 3u; i++) {
        const struct kw_device *dev = spi[i].dev;

        world();
        CHECK(dev->drv->suspend(dev) == KW_OK && simclk_on[1u + i] == 0);
        simclk_fail = KW_ETIMEOUT;
        CHECK(dev->drv->resume(dev) == KW_ETIMEOUT && simclk_on[1u + i] == 0);
        simclk_fail = KW_OK;
        if (i == 0u) {                                                      /* nobody answers there: CAPS reads as ones */
            spi_world_kill0(NULL);
            CHECK(dev->drv->resume(dev) == KW_EIO && simclk_on[1u + i] == 0);
        }
        CHECK(dev->drv->suspend(dev) == KW_OK && simclk_on[1u + i] == 0);
        dev->drv->remove(dev);
        CHECK(simclk_on[1u + i] == 0 && simclk_on[0] == 1);
    }
}

/* The probe is refused its channel; a remove, and a new probe. */
static void test_probe(void)
{
    static const uint8_t chan[3] = { 0u, 2u, 4u };
    uint32_t i;

    for (i = 0; i < 3u; i++) {
        const struct kw_device *dev = spi[i].dev;

        world();
        dev->drv->remove(dev);
        CHECK(simclk_on[1u + i] == 0);
        CHECK(kw_dma_request(&kw_dev_dma0, chan[i], 0u, NULL, NULL) == KW_OK);
        CHECK(dev->drv->probe(dev) == KW_EBUSY && simclk_on[1u + i] == 0);
        CHECK(kw_dma_release(&kw_dev_dma0, chan[i]) == KW_OK);
        CHECK(dev->drv->probe(dev) == KW_OK && all(1) && read_from(i) == KW_OK);
        CLEAN();
    }
}

int main(void)
{
    test_sleep();
    test_waits();
    test_failed_resume();
    test_probe();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

/* Host test of kw_storage_sync_all() and of an image without partitions, on the kernel stand-in. The executables differ in
 * their devicetree and in KW_CFG_STORAGE (CMakeLists.txt): block devices and a NOR, a NOR alone, no storage device. */
#include <stddef.h>
#include <string.h>
#include <kw/storage.h>
#include <devicetree_generated.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "sync_test.h"

#if KW_DT_CLASS_FLASH > 0
#include "nor_chip_model.h"
#include "spi_world.h"

static struct nor_chip hw;
static uint8_t array[1 << 22];
static void map(void)
{
    const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find("W25Q32JV") }, .link = { array } };

    spi_world_map(&kw_sim_host_env);
    nor_chip_init(&hw, &kw_sim_host_env, &cfg);
    xspi_model_attach(&spi_hw[0], 0, &hw.pins);
}
#define NOR_CYCLES hw.cycles
#else
static void map(void) { }
#define NOR_CYCLES 0u
#endif

#if KW_DT_CLASS_BLOCK > 0
#include "tblk.h"
#define T0 ((struct tblk_data *)kw_dev_t0.data)
#define T1 ((struct tblk_data *)kw_dev_t1.data)
#define T2 ((struct tblk_data *)kw_dev_t2.data)

static void test_block_devices(void)
{
    uint32_t before = NOR_CYCLES;
    int i;

    CHECK(kw_dev_state(&kw_dev_t1) == KW_DEV_FAILED && kw_dev_is_ready(&kw_dev_t0) && kw_dev_is_ready(&kw_dev_t2));
    CHECK(kw_storage_sync_all() == KW_OK);
    CHECK(T0->syncs == KW_CFG_STORAGE && T1->syncs == 0 && T2->syncs == KW_CFG_STORAGE);       /* ready ones, once each */
    CHECK(NOR_CYCLES == before);                                                               /* no command to the chip */
#if KW_CFG_STORAGE
    T0->sync_result = KW_EIO;                               /* one that fails does not stop the others */
    CHECK(kw_storage_sync_all() == KW_EIO && T0->syncs == 2 && T2->syncs == 2);
    T2->sync_result = KW_ETIMEOUT;                          /* the first error counts */
    CHECK(kw_storage_sync_all() == KW_EIO && T0->syncs == 3 && T2->syncs == 3);
    T0->sync_result = KW_ENODEV;                            /* no error */
    CHECK(kw_storage_sync_all() == KW_ETIMEOUT && T2->syncs == 4);
    T0->sync_result = T2->sync_result = KW_OK;
    for (i = 0; i < 300; i++)                               /* more often than a device can be referenced: none stays */
        CHECK(kw_storage_sync_all() == KW_OK);
    CHECK(kw_dev_t0.state->refs == 0 && T1->syncs == 0);
    CHECK(kw_pm_suspend() == KW_OK && kw_storage_sync_all() == KW_OK && T0->syncs == 304);     /* suspended: skipped */
    CHECK(kw_pm_resume() == 0);
#else
    (void)i;
#endif
}
#endif

#if KW_CFG_STORAGE
/* Nobody has a partition here, but a module may import the calls. */
static void test_no_partitions(void)
{
    static const struct kw_partition none = { .start = 0, .count = 1 };
    struct kw_storage_geometry g;
    struct kw_part_blockdev pb;
    uint8_t b[4] = { 1, 2, 3, 4 };

    CHECK(kw_part_find(0) == NULL && kw_part_find(1) == NULL);
    CHECK(kw_part_read(&none, 0, b, 1) == KW_EINVAL && kw_part_write(&none, 0, b, 1) == KW_EINVAL && b[0] == 1);
    CHECK(kw_part_erase(&none, 0, 1) == KW_EINVAL && kw_part_sync(&none) == KW_EINVAL);
    CHECK(kw_part_geometry(&none, &g) == KW_EINVAL && kw_blockdev_from_partition(&none, &pb, 0) == KW_EINVAL);
}
#endif

int main(void)
{
    _Static_assert(KW_DT_NUM_PARTITIONS == 0, "the overlays of this test have no partition");
    kw_sim_bus_reset();
    kw_stub_reset();
    map();
#if KW_DT_CLASS_BLOCK > 0
    T1->probe_result = KW_EIO;
#endif
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_storage_sync_all() == KW_OK);                  /* nothing is ready yet */
    CHECK(kw_dev_init(1) == (KW_DT_CLASS_BLOCK > 0));
    CHECK(kw_storage_sync_all() == KW_OK);
#if KW_DT_CLASS_BLOCK > 0
    T0->syncs = T2->syncs = 0;
    test_block_devices();
#endif
#if KW_CFG_STORAGE
    test_no_partitions();
#endif
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
    return summary();
}

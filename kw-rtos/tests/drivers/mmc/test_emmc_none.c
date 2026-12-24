/* A board without an eMMC, with the option KW_CFG_EMMC off or on: the storage calls work, and nothing of the subsystem or of a
 * host driver is there (suites.cmake looks at the sources, the linker at the names). */
#include <stdio.h>
#include <devicetree_generated.h>
#include <kw/storage.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "kw_test.h"

int kw_test_checks, kw_test_failures;

void kw_test_fail(const char *file, int line, const char *condition)
{
    kw_test_failures++;
    printf("  FAIL %s:%d: %s\n", file, line, condition);
}

/* Would clash with the subsystem. */
int kw_emmc_attach(const struct kw_device *dev);
int kw_emmc_attach(const struct kw_device *dev) { (void)dev; return KW_ENODEV; }

int main(void)
{
    kw_sim_bus_reset();
    kw_stub_reset();
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_storage_sync_all() == KW_OK && kw_part_find(8) == NULL);
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
    printf("1 cores, %d checks, %d failures\n", kw_test_checks, kw_test_failures);
    return kw_test_failures != 0;
}

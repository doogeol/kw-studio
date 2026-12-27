/* A board without an eMMC, with the option KW_CFG_EMMC off or on: the storage calls work, and nothing of the subsystem or of a
 * host driver is there (suites.cmake looks at the sources, the linker at the names).
 * eMMC 없는 보드에서 KW_CFG_EMMC를 끄거나 켜도 저장장치 호출은 동작하고 서브시스템과 호스트 드라이버는 포함되지 않는다.
 * suites.cmake는 소스를, 링커는 이름을 확인한다. */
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

/* Would clash with the subsystem.
 * 서브시스템과 충돌하게 된다. */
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

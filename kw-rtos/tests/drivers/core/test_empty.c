/* Host test: the driver core of an image whose board has no devices. It still links, and everything that can be asked of
 * it has an answer. Built with and without loadable drivers. */
#include <stdio.h>
#include <kw/kw.h>
#include <kw/class.h>
#include <kw/device.h>
#include <kw/drv_arch.h>
#include "devicetree_generated.h"
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static int probe(const struct kw_device *dev) { (void)dev; return KW_OK; }

int main(void)
{
    static const struct kw_driver drv = { .probe = probe };

    kw_sim_bus_reset();
    kw_stub_reset();
    CHECK(KW_DT_NUM_DEVICES == 0 && KW_DT_NUM_UNBOUND == 0 && KW_DT_NUM_EARLY_DEVICES == 0);
    /* every fact that a class core or a header asks for exists, and no device is chosen */
#if KW_DT_NUM_PARTITIONS || KW_DT_NUM_STORAGE || KW_DT_DMA_SLOTS || KW_DT_CLASS_FLASH || KW_DT_CLASS_BLOCK || KW_DT_CLASS_MMC || \
    KW_DT_CLASS_DMA || defined(KW_DT_CONSOLE) || defined(KW_DT_SYSTEM_TIMER)
    CHECK(!"a set without a board has something");
#endif
    CHECK(KW_DT_NUM_PARTITIONS + KW_DT_NUM_STORAGE + KW_DT_DMA_SLOTS == 0);
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0);
    CHECK(kw_dev_find("uart0") == NULL && kw_dev_find_class("uart0", KW_CLASS_SERIAL) == NULL);
    CHECK(kw_dev_get(NULL) == KW_ENODEV);       /* nobody can have a device */
    kw_dev_put(NULL);
#if KW_CFG_MODULES                              /* the loader asks at every unload */
    CHECK(kw_dev_cb_purge(1, UINTPTR_MAX) == 0 && kw_dev_purge(1, UINTPTR_MAX) == 0);
#endif
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0);
    /* an interrupt that belongs to nobody: counted, and its line is off afterwards */
    CHECK(kw_arch_irq_enable(3, 0) == KW_OK && kw_arch_irq_enable(4, 0) == KW_OK);
    kw_sim_irq_raise(3);
    kw_sim_time_advance(1);
    CHECK(kw_irq_spurious == 1 && kw_irq_spurious_line == 3 && kw_stub_isr_count() == 1);
    kw_sim_irq_raise(3);
    kw_sim_time_advance(1);
    CHECK(kw_irq_spurious == 1 && kw_stub_isr_count() == 1);
    kw_sim_irq_raise(4);                        /* the others are on */
    kw_sim_time_advance(1);
    CHECK(kw_irq_spurious == 2 && kw_irq_spurious_line == 4);
#if KW_CFG_DRIVER_MODULES
    CHECK(kw_driver_register(&drv, 0x12345678u) == KW_ENODEV && kw_driver_unregister(&drv) == KW_ENODEV);
#endif
    CHECK(kw_driver_unregister_range(&drv, &drv + 1) == KW_OK);
    CHECK(kw_sim_violations == 0);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

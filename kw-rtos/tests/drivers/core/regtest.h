/* "kw,sim-regtest": a SYNTHETIC test IP (no real hardware has it), its register map, the data of its driver and the class
 * interface "test". */
#ifndef REGTEST_H
#define REGTEST_H

#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/linker.h>
#include <kw/reg.h>
#include <kw/dtcfg/regtest.h>

#define RT_ID       0x00u           /* RO 32: RT_ID_VALUE */
#define RT_CTRL     0x04u           /* RW 32 */
#define RT_CTRL_EN      KW_BIT(0)
#define RT_CTRL_IRQ_EN  KW_BIT(1)
#define RT_CTRL_START   KW_BIT(2)   /* self-clearing; the operation takes DELAY x 100 us */
#define RT_CTRL_DMA_RX  KW_BIT(3)   /* at completion the device writes 64 bytes to DMA_ADDR */
#define RT_CTRL_DMA_TX  KW_BIT(4)   /* at start the device reads 64 bytes from DMA_ADDR and sums them */
#define RT_CTRL_DELAY   KW_MASK(15, 8)
#define RT_STATUS   0x08u           /* 32, write 1 to clear */
#define RT_STATUS_DONE  KW_BIT(0)
#define RT_STATUS_ERR   KW_BIT(1)
#define RT_DATA     0x0Cu           /* FIFO 32, depth 8 */
#define RT_DMA_ADDR 0x10u           /* RW 32 */
#define RT_SUM      0x14u           /* RO 32 */
#define RT_CFG16    0x18u           /* RW 16 */
#define RT_CFG8     0x1Au           /* RW 8 */
#define RT_BUSY8    0x1Bu           /* RO 8: bit 0 = operation in progress */
#define RT_ID_VALUE 0x4B575254u

struct regtest_data {
    struct kw_drv_wait wait;
    kw_drv_mutex_t lock;            /* one operation at a time */
    kw_drv_spin_t irq_lock;         /* the handler against a last look and against the clean-up after a time-out */
    uint32_t irqs;
    uint8_t error;
};

/* ---- class "test" ----------------------------------------------------------- */
struct kw_test_ops {
    int (*run)(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us);    /* thread, boot */
    int (*put)(const struct kw_device *dev, const void *buf, uint32_t words);     /* optional; thread, boot */
    int (*get)(const struct kw_device *dev, void *buf, uint32_t words);           /* optional; thread, boot */
};
_Static_assert(sizeof(struct kw_test_ops) <= KW_API_NONE_OPS * sizeof(void *), "kw_api_none of the driver core is too short");

/* Starts an operation and waits for it. ctrl: RT_CTRL_DMA_RX / RT_CTRL_DMA_TX or 0.
 * KW_OK, KW_ETIMEOUT, KW_EIO, KW_ENODEV. */
KW_THIN int kw_test_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us);
/* Writes 32-bit words to the FIFO, reads them from it. KW_OK, KW_ENODEV, KW_ENOTSUP. */
KW_THIN int kw_test_put(const struct kw_device *dev, const void *buf, uint32_t words);
KW_THIN int kw_test_get(const struct kw_device *dev, void *buf, uint32_t words);
#ifndef KW_MODULE_BUILD
KW_THIN int kw_test_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us)
{
    return KW_API(dev, struct kw_test_ops)->run(dev, ctrl, timeout_us);
}
KW_THIN int kw_test_put(const struct kw_device *dev, const void *buf, uint32_t words)
{
    const struct kw_test_ops *ops = KW_API(dev, struct kw_test_ops);

    return ops->put != NULL ? ops->put(dev, buf, words) : KW_ENOTSUP;
}
KW_THIN int kw_test_get(const struct kw_device *dev, void *buf, uint32_t words)
{
    const struct kw_test_ops *ops = KW_API(dev, struct kw_test_ops);

    return ops->get != NULL ? ops->get(dev, buf, words) : KW_ENOTSUP;
}
#endif
#if KW_CFG_DRIVER_MODULES
/* Registers a loadable driver of the class; result and context as kw_driver_register(). */
int kw_test_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#endif /* REGTEST_H */

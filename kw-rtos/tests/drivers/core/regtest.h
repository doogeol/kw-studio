/* "kw,sim-regtest": a SYNTHETIC test IP (no real hardware has it), its register map, the data of its driver and the class
 * interface "test".
 * "kw,sim-regtest"는 실제 하드웨어에 없는 가상 테스트 IP다. 레지스터 맵, 드라이버 데이터와 "test" 클래스 인터페이스를
 * 정의한다. */
#ifndef REGTEST_H
#define REGTEST_H

#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/linker.h>
#include <kw/reg.h>
#include <kw/dtcfg/regtest.h>

#define RT_ID       0x00u           /* RO 32: RT_ID_VALUE / 32비트 RO 값은 RT_ID_VALUE다. */
#define RT_CTRL     0x04u           /* RW 32 / 32비트 RW */
#define RT_CTRL_EN      KW_BIT(0)
#define RT_CTRL_IRQ_EN  KW_BIT(1)
#define RT_CTRL_START   KW_BIT(2)   /* self-clearing; the operation takes DELAY x 100 us
                                     * 스스로 지워진다. 작업에 DELAY x 100 us가 걸린다. */
#define RT_CTRL_DMA_RX  KW_BIT(3)   /* at completion the device writes 64 bytes to DMA_ADDR
                                     * 완료 시 장치가 DMA_ADDR에 64바이트를 쓴다. */
#define RT_CTRL_DMA_TX  KW_BIT(4)   /* at start the device reads 64 bytes from DMA_ADDR and sums them
                                     * 시작 시 장치가 DMA_ADDR에서 64바이트를 읽어 합산한다. */
#define RT_CTRL_DELAY   KW_MASK(15, 8)
#define RT_STATUS   0x08u           /* 32, write 1 to clear / 32비트이며 1을 쓰면 지워진다. */
#define RT_STATUS_DONE  KW_BIT(0)
#define RT_STATUS_ERR   KW_BIT(1)
#define RT_DATA     0x0Cu           /* FIFO 32, depth 8 / 32비트 FIFO, 깊이 8 */
#define RT_DMA_ADDR 0x10u           /* RW 32 / 32비트 RW */
#define RT_SUM      0x14u           /* RO 32 / 32비트 RO */
#define RT_CFG16    0x18u           /* RW 16 / 16비트 RW */
#define RT_CFG8     0x1Au           /* RW 8 / 8비트 RW */
#define RT_BUSY8    0x1Bu           /* RO 8: bit 0 = operation in progress / 8비트 RO. 비트 0이 켜지면 작업 중이다. */
#define RT_ID_VALUE 0x4B575254u

struct regtest_data {
    struct kw_drv_wait wait;
    kw_drv_mutex_t lock;            /* one operation at a time / 한 번에 한 동작만 처리 */
    kw_drv_spin_t irq_lock;         /* the handler against a last look and against the clean-up after a time-out
                                     * 마지막 확인과 시간 초과 뒤 정리 작업이 핸들러와 겹치지 않게 한다. */
    uint32_t irqs;
    uint8_t error;
};

/* ---- class "test" -----------------------------------------------------------
 * "test" 클래스 */
struct kw_test_ops {
    int (*run)(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us);    /* thread, boot / 스레드 또는 부팅 중 */
    int (*put)(const struct kw_device *dev, const void *buf, uint32_t words);     /* optional; thread, boot
         * 선택 사항이며 스레드나 부팅 중에 호출한다. */
    int (*get)(const struct kw_device *dev, void *buf, uint32_t words);           /* optional; thread, boot
         * 선택 사항이며 스레드나 부팅 중에 호출한다. */
};
_Static_assert(sizeof(struct kw_test_ops) <= KW_API_NONE_OPS * sizeof(void *), "kw_api_none of the driver core is too short");

/* Starts an operation and waits for it. ctrl: RT_CTRL_DMA_RX / RT_CTRL_DMA_TX or 0.
 * KW_OK, KW_ETIMEOUT, KW_EIO, KW_ENODEV.
 * 작업을 시작하고 완료를 기다린다. ctrl은 RT_CTRL_DMA_RX / RT_CTRL_DMA_TX 또는 0이다. KW_OK, KW_ETIMEOUT, KW_EIO, KW_ENODEV를
 * 반환한다. */
KW_THIN int kw_test_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us);
/* Writes 32-bit words to the FIFO, reads them from it. KW_OK, KW_ENODEV, KW_ENOTSUP.
 * FIFO에 32비트 워드를 쓰고 읽는다. KW_OK, KW_ENODEV, KW_ENOTSUP을 반환한다. */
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
/* Registers a loadable driver of the class; result and context as kw_driver_register().
 * 이 클래스에 로드 가능한 드라이버를 등록한다. 결과와 실행 문맥은 kw_driver_register()와 같다. */
int kw_test_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#endif /* REGTEST_H / REGTEST_H 헤더 가드 끝 */

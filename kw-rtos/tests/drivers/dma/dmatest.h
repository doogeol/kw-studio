/* "kw,sim-dmatest": the driver of the FIFO peripheral dmadev0 (tests/models/dmadev_model.h). It is written as every
 * consumer of class "dma" is: kw_dma_request() and kw_dma_burst() in the probe, one transfer per operation, the outcome from
 * kw_dma_stop() alone. It names no controller: the same source runs on all of them.
 * "kw,sim-dmatest"는 FIFO 주변 장치 dmadev0의 드라이버다(tests/models/dmadev_model.h). "dma" 클래스의 다른 사용자처럼
 * probe에서 kw_dma_request()와 kw_dma_burst()를 호출하고 동작마다 한 번 전송하며 결과는 kw_dma_stop()으로만 판단한다.
 * 컨트롤러를 지정하지 않아 같은 소스가 모든 컨트롤러에서 동작한다. */
#ifndef DMATEST_H
#define DMATEST_H

#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/linker.h>

/* ---- class "test" ----
 * "test" 클래스 */
struct kw_test_ops {
    int (*read)(const struct kw_device *dev, void *buf, uint32_t units, uint32_t timeout_us, uint32_t *left);
};

/* Receives units of 4 bytes into buf, aligned and padded for DMA (KW_DMA_BUF()). *left, always written: the bytes that did not
 * arrive, the whole length when it is not known. KW_OK; KW_ETIMEOUT: the bytes in front of *left are in buf; KW_EIO: the
 * controller or the peripheral reported an error, or the controller did not stop; KW_ENOTSUP: this device uses no DMA (any
 * more); KW_ENODEV: it is not ready. Thread or boot.
 * DMA용으로 정렬하고 패딩한 buf(KW_DMA_BUF())에 4바이트 단위로 받는다. *left에는 항상 도착하지 않은 바이트 수를 쓴다. 모르면
 * 전체 길이를 쓴다. 성공은 KW_OK다. KW_ETIMEOUT이면 *left만큼 남기기 전의 바이트는 buf에 들어 있다. 컨트롤러나 주변 장치가
 * 오류를 보고했거나 컨트롤러가 멈추지 않았으면 KW_EIO다. 장치가 DMA를 쓰지 않거나 사용을 포기했으면 KW_ENOTSUP, 준비되지
 * 않았으면 KW_ENODEV다. 스레드나 부팅 중에 호출한다. */
KW_THIN int kw_test_read(const struct kw_device *dev, void *buf, uint32_t units, uint32_t timeout_us, uint32_t *left);
#ifndef KW_MODULE_BUILD
KW_THIN int kw_test_read(const struct kw_device *dev, void *buf, uint32_t units, uint32_t timeout_us, uint32_t *left)
{
    return KW_API(dev, struct kw_test_ops)->read(dev, buf, units, timeout_us, left);
}
#endif

#define DMATEST_DEPTH 16u           /* units in the FIFO of the peripheral / 주변 장치 FIFO의 단위 수 */

struct dmatest_data {
    struct kw_drv_wait wait;
    kw_drv_mutex_t lock;            /* one operation at a time / 한 번에 한 동작만 처리 */
    kw_drv_spin_t irq_lock;         /* registers of the peripheral and `wait`; taken inside the lock of the controller
                                     * 주변 장치의 레지스터와 `wait`를 보호한다. 컨트롤러 락을 잡은 뒤 잡는다. */
    int32_t dev_status;             /* what the peripheral reported in this operation / 이번 동작에서 주변 장치가 보고한 내용 */
    uint8_t burst;                  /* units per request, for the threshold and for every transfer
                                     * 요청당 단위 수. 임계값과 모든 전송에 쓴다. */
    uint8_t dma_dead;               /* the controller did not stop: its channel has been given back, no DMA any more
                                     * 컨트롤러가 멈추지 않아 채널을 반납했다. 더는 DMA를 쓰지 않는다. */
    uint8_t claimed;                /* DMATEST_* bits / DMATEST_* 비트 */
    uint32_t callbacks;             /* for the test: completions reported to the consumer
                                     * 테스트용으로 사용자에게 보고한 완료 수 */
    uint32_t bus;                   /* for the test: address of the last mapping / 테스트용으로 기록한 마지막 매핑 주소 */
};

/* ---- knobs of the test ----
 * 테스트 조절값 */
#define DMATEST_DEV 1u              /* the probe claims the channel "dev", as a driver does
                                     * 드라이버처럼 probe에서 "dev" 채널을 확보한다. */
#define DMATEST_MEM 2u              /* and the channel "mem" / "mem" 채널도 확보한다. */
extern uint32_t dmatest_claims;     /* read by the probe. 0: the test uses the channels itself
                                     * probe가 읽는다. 0이면 테스트가 채널을 직접 쓴다. */
extern int dmatest_blind;           /* 1: the service function of the wait does not poll the controller, a mistake
                                     * 1이면 대기 중에 서비스 함수가 컨트롤러를 폴링하지 않는 결함을 넣는다. */

#endif /* DMATEST_H / DMATEST_H 헤더 가드 */

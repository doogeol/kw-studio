/* Per-device RAM of the driver for the Arm CoreLink DMA-250.
 * Arm CoreLink DMA-250 드라이버가 장치마다 쓰는 RAM */
#ifndef KW_DMA_DMA250_H
#define KW_DMA_DMA250_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/drivers/dma.h>

struct dma250_data {
    struct kw_dma_ctlr ctlr;                /* first: the class core uses it / 첫 멤버다. 클래스 코어에서 쓴다. */
    uint32_t left[KW_CFG_DMA_CHANNELS];     /* bytes of the transfer that follow the command in progress
                                             * 진행 중인 명령 뒤에 옮길 바이트 수 */
#if KW_CFG_DRIVER_DEBUG
    uint32_t errinfo;                       /* CH_ERRINFO of the last error, read before it was cleared
                                             * 마지막 오류를 지우기 전에 읽은 CH_ERRINFO */
#endif
    uint8_t  bus_log2;                      /* log2 of the bytes of the widest unit (DMA_BUILDCFG0)
                                             * 가장 넓은 단위의 바이트 수에 대한 log2(DMA_BUILDCFG0) */
    uint8_t  has_trig;                      /* 1: the build has trigger inputs / 1이면 트리거 입력이 있는 빌드 */
};

/*
 * Brings the controller up: probe() and resume() of the driver. Can run again at any time at which no transfer runs.
 *   dev  the controller. Its data holds what the hardware reports: channels, bursts, width of the bus, trigger inputs.
 * Returns KW_OK; the error of kw_clk_enable(); KW_ENODEV (IIDR is not a DMA-250, or it reports more than 32 channels);
 * KW_ENOTSUP (a build with TrustZone); KW_EIO (a channel that an earlier image or the boot pin of the IP left running does
 * not stop); KW_EINVAL (the "context" region is smaller than 64 bytes per channel of the hardware). After an error the
 * clock is off again.
 * Context: boot, or the driver core (thread). Never a handler. Busy-waits at most KW_CFG_DMA_TIMEOUT_US / 2 for each
 * channel that is found running.
 * 드라이버의 probe()와 resume()에서 컨트롤러를 가동한다. 전송 중이 아니면 언제든 다시 실행할 수 있다. dev는 컨트롤러다. 장치
 * 데이터에 하드웨어가 알려 준 채널, 버스트, 버스 폭, 트리거 입력을 담는다. KW_OK 또는 kw_clk_enable()의 오류를 반환한다.
 * IIDR이 DMA-250이 아니거나 채널 수가 32를 넘으면 KW_ENODEV, TrustZone 빌드면 KW_ENOTSUP, 이전 이미지나 IP 부트 핀이 실행한
 * 채널이 멈추지 않으면 KW_EIO, "context" 영역이 하드웨어 채널당 64바이트보다 작으면 KW_EINVAL이다. 오류 뒤에는 클록을 다시
 * 끈다. 부팅 중이거나 드라이버 코어(스레드)에서 호출한다. 핸들러에서는 절대 호출하지 않는다. 실행 중이던 채널마다 최대
 * KW_CFG_DMA_TIMEOUT_US / 2 동안 바쁜 대기를 한다. */
int dma250_hw_init(const struct kw_device *dev);

#endif /* KW_DMA_DMA250_H / KW_DMA_DMA250_H 헤더 가드 */

/* Driver of the synthetic DMA controller "kw,sim-dma" (tests/models/simdma_model.h). The smallest complete driver of class
 * "dma": the common suite and the class core are tested with it, and it shows what a driver of the class has to do.
 * 가상 DMA 컨트롤러 "kw,sim-dma"의 드라이버(tests/models/simdma_model.h). "dma" 클래스의 가장 작은 완전한 드라이버다. 공통
 * 테스트와 클래스 코어를 검사하는 데 쓰며 클래스 드라이버가 해야 하는 일을 보여 준다. */
#ifndef SIMDMA_H
#define SIMDMA_H

#include <kw/drivers/dma.h>

struct simdma_data {
    struct kw_dma_ctlr ctlr;            /* first: the class finds it here / 첫 멤버라 클래스가 여기서 찾는다. */
};

/* Brings the controller into its working state, whatever it did before: probe and resume. KW_OK; KW_ENODEV: something else
 * answers at the address; KW_EIO: a channel that was running does not stop. Boot or thread.
 * 이전 동작과 관계없이 probe와 resume에서 컨트롤러를 동작 가능한 상태로 만든다. 성공은 KW_OK, 해당 주소에서 다른 장치가
 * 응답하면 KW_ENODEV, 동작 중이던 채널이 멈추지 않으면 KW_EIO다. 부팅 중이나 스레드에서 호출한다. */
int simdma_hw_init(const struct kw_device *dev);

#endif /* SIMDMA_H / SIMDMA_H 헤더 가드 */

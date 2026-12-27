/* Driver "pl330": Arm CoreLink DMA-330 (PL330), dts/bindings/dma/pl330.json.
 * Arm CoreLink DMA-330(PL330)용 "pl330" 드라이버. dts/bindings/dma/pl330.json 참고 */
#ifndef DRV_PL330_H
#define DRV_PL330_H

#include <kw/dma_map.h>
#include <kw/drivers/dma.h>

#define PL330_SLOTS         (KW_CFG_DMA_CHANNELS < 8 ? KW_CFG_DMA_CHANNELS : 8)     /* the hardware has at most 8 channels
     * 하드웨어에는 채널이 최대 8개다. */
/* Per channel: the longest program that the generator writes has 65 bytes, and no cache line belongs to two channels.
 * 채널마다 생성기가 만드는 가장 긴 프로그램은 65바이트다. 한 캐시 라인을 두 채널이 공유하지 않는다. */
#define PL330_PROG_BYTES    KW_DMA_SIZE(65u)

struct pl330_data {
    struct kw_dma_ctlr ctlr;                /* first: the class finds it here / 첫 멤버라 클래스가 여기서 찾는다. */
    uint32_t prog_bus;                      /* bus address of prog[]; 0 = not mapped yet
                                             * prog[]의 버스 주소. 0이면 아직 매핑하지 않았다. */
    uint32_t end[PL330_SLOTS];              /* memory side of the running transfer: last address + 1
                                             * 진행 중인 전송의 메모리 쪽 마지막 주소 + 1 */
#if KW_CFG_DRIVER_DEBUG
    uint32_t fault[2];                      /* FTRn and CPCn of the last channel fault, read before the kill
                                             * 강제 종료 전에 읽은 마지막 채널 폴트의 FTRn과 CPCn */
#endif
    uint8_t  nperiph;                       /* peripheral request interfaces, 0 = none
                                             * 주변 장치 요청 인터페이스 수. 0이면 없음 */
    uint8_t  ns;                            /* 1: the manager is non-secure, and so are the channels
                                             * 1이면 매니저와 채널 모두 비보안 상태다. */
    uint8_t  by_sar;                        /* bit n: the residue of channel n follows SARn, else DARn
                                             * 비트 n이 켜지면 채널 n의 남은 양은 SARn을, 아니면 DARn을 따른다. */
    uint8_t  copy;                          /* bit n: channel n copies memory, no request paces it
                                             * 비트 n이 켜지면 채널 n은 요청에 맞추지 않고 메모리를 복사한다. */
    uint8_t  late;                          /* bit n: the DMAGO of the running transfer of channel n was not taken in time
                                             * 비트 n이 켜지면 채널 n의 현재 전송에 대한 DMAGO가 제때 접수되지 않았다. */
    /* One program per channel. The controller fetches it from here, as instructions, so this memory has to be one that it
     * can read. Mapped from the first probe that succeeds until the driver is removed.
     * 채널당 프로그램 하나. 컨트롤러가 여기에서 명령으로 가져가므로 읽을 수 있는 메모리에 둔다. 처음 probe에 성공할 때부터
     * 드라이버를 제거할 때까지 매핑을 유지한다. */
    uint8_t  prog[PL330_SLOTS][PL330_PROG_BYTES] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)));
};

/* Brings the controller up, whatever it did before: probe and resume. Can be repeated.
 * KW_OK; the error of kw_clk_enable(); KW_ENODEV: periph_id is not that of a DMA-330, which is also what the non-secure
 * register window of a secure manager shows, because it reads 0; KW_ENOTSUP: revision r0p0; KW_EIO: a fault of the manager
 * thread cannot be removed, or a channel that somebody has left running does not stop; the error of kw_dma_map() for the
 * programs. After an error the clock is off again, and nothing is mapped that was not mapped before the call.
 * Boot or thread, never a handler.
 * 이전 동작과 관계없이 probe와 resume에서 컨트롤러를 가동한다. 반복할 수 있다. KW_OK, kw_clk_enable()의 오류 또는 프로그램에
 * 대한 kw_dma_map()의 오류를 반환한다. periph_id가 DMA-330과 다르면 KW_ENODEV다. 보안 매니저의 비보안 레지스터 창은 0으로
 * 읽히므로 이 경우도 같다. r0p0 리비전이면 KW_ENOTSUP이다. 매니저 스레드의 폴트를 지울 수 없거나 실행 중이던 채널이 멈추지
 * 않으면 KW_EIO다. 오류 뒤에는 다시 클록을 끄고 호출 전부터 있던 매핑만 남긴다. 부팅 중이나 스레드에서 호출하며 핸들러에서는
 * 절대 호출하지 않는다. */
int pl330_hw_init(const struct kw_device *dev);

#endif /* DRV_PL330_H / DRV_PL330_H 헤더 가드 */

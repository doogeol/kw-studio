/* The test host "kw,sim-mmc": the operations of class mmc straight on the model of an eMMC device. It has no registers and no
 * interrupt; a request takes the time that its clocks take on the bus. It does what struct kw_mmc_ops demands of a host and
 * reports a caller that breaks the rules of the class as a violation of the simulated bus.
 * 테스트 호스트 "kw,sim-mmc"는 mmc 클래스의 연산을 eMMC 장치 모델에서 직접 실행한다. 레지스터와 인터럽트가 없으며 요청에는
 * 버스에서 클록이 흐르는 만큼 시간이 걸린다. struct kw_mmc_ops가 호스트에 요구하는 일을 하고 호출자가 클래스 규칙을 어기면
 * 시뮬레이션 버스 위반으로 보고한다. */
#ifndef FAKE_MMC_H
#define FAKE_MMC_H

#include <kw/drivers/mmc.h>
#include "mmc/mmc_owner.h"
#include "emmc_card_model.h"

struct fake_mmc_data {
    struct kw_mmc_host host;            /* first: the class finds it at dev->data
                                         * 클래스가 dev->data에서 찾으므로 맨 앞에 둔다. */
    /* Set by the test before probe(); all zero is a host with nothing behind it.
     * 테스트가 probe() 전에 설정한다. 모두 0이면 연결된 장치가 없는 호스트다. */
    struct emmc_card *card;             /* NULL: every command stays without an answer / NULL이면 어떤 명령에도 응답이 없다. */
    uint8_t  dead;                      /* 1: the controller finishes no command / 1이면 컨트롤러가 어떤 명령도 끝내지 않는다. */
    uint16_t max_blocks;                /* most blocks per request; 0: 256 / 요청당 최대 블록 수. 0이면 256이다. */
    uint8_t  quiet;                     /* 1: whatever reaches the bus is a violation: a test that is refused
                                         * 1이면 거부되어야 하는 테스트라 무엇이든 버스에 도달하면 위반이다. */
    void (*between)(void);              /* NULL, or called before every command: other threads get their turn
                                         * NULL이거나 명령 전에 매번 호출해 다른 스레드에도 차례가 돌아가게 한다. */
    void (*entry)(void);                /* NULL, or called at the start of every request, before it asks for its pass
                                         * NULL이거나 각 요청 시작 시 허가를 요청하기 전에 호출한다. */
    /* What the host has done.
     * 호스트가 수행한 작업 */
    uint32_t requests, resets;
    uint8_t  in_request;
    uint8_t  width;                     /* data lines in force / 사용 중인 데이터 선 수 */
};

#endif /* FAKE_MMC_H / FAKE_MMC_H 헤더 가드 끝 */

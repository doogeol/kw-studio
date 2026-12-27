/* The host of sdhci.overlay.dts with its register model, its clocks and an eMMC device, for the tests of driver dwcmshc. And a
 * hand-made protocol, the few commands that a test needs to bring the device into its transfer state without subsys/emmc.
 * dwcmshc 드라이버 테스트용으로 sdhci.overlay.dts의 호스트, 레지스터 모델, 클록과 eMMC 장치를 제공한다. subsys/emmc 없이
 * 장치를 전송 상태로 만드는 데 필요한 몇 가지 명령도 직접 구현한다. */
#ifndef SDHCI_FIXTURE_H
#define SDHCI_FIXTURE_H

#include "clk_reg_model.h"
#include "devicetree_generated.h"
#include "dwcmshc_model.h"
#include "emmc_card_model.h"
#include "mmc_door.h"
#include <kw/dtcfg/dwcmshc.h>
#include "kw_sim_bus.h"
#include "mmc/dwcmshc.h"
#include "mmc/dwcmshc_regs.h"

#define HOST     (&kw_dev_emmc0)
#define BASE     KW_DT_EMMC0_REG_BASE
#define RCA      0x00010000u            /* the address that the tests give to the device, as an argument
                                         * 테스트가 장치에 인수로 부여하는 주소 */
#define OSC_HZ   200000000u
#define R1       KW_MMC_RSP_R1

extern struct emmc_card card;
extern struct dwcmshc_model hw;
extern struct clk_reg_model clk;

/* Power-on state of the chip and of the RAM of its devices: the bus is reset, the models are mapped, nothing has run. part: of
 * emmc_card_fixture(). adjust: NULL, or changes the parameters of the controller model before it starts.
 * 칩과 각 장치 RAM은 전원을 켠 직후 상태다. 버스는 리셋되고 모델은 매핑되었으며 아직 아무것도 실행되지 않았다. part는
 * emmc_card_fixture()의 값이다. adjust는 NULL이거나 시작 전에 컨트롤러 모델의 매개변수를 바꾼다. */
void sdhci_world(char part, void (*adjust)(struct kw_sim_model_cfg *cfg));
/* Bits 0 and 1: the bus clock and the base clock of the host run.
 * 비트 0과 1은 각각 호스트의 버스 클록과 기준 클록이 동작함을 나타낸다. */
uint32_t sdhci_clocks(void);
/* Violations of the bus, the controller and the device so far.
 * 지금까지 버스, 컨트롤러와 장치의 위반 수 */
uint32_t sdhci_violations(void);

/* One command without data, or with `blocks` blocks at buf; flags: KW_MMC_*. The result of the host; the request is `last`.
 * 데이터가 없거나 buf에 `blocks`개 블록이 있는 명령 하나다. flags는 KW_MMC_*다. 호스트 결과를 반환하며 요청은 `last`에 있다. */
int sdhci_cmd(const struct kw_device *dev, uint8_t opcode, uint32_t arg, uint32_t flags);
int sdhci_data(const struct kw_device *dev, uint8_t opcode, uint32_t arg, uint32_t flags, void *buf, uint32_t blocks);
extern struct kw_mmc_req last;
/* Software limit of the next data phases in ms; 0, as after sdhci_world(): one that no healthy transfer reaches.
 * 다음 데이터 단계에 적용할 소프트웨어 시간 한도(ms)다. 0이면 sdhci_world() 직후처럼 정상 전송으로는 닿지 않는 한도를 쓴다. */
extern uint16_t sdhci_limit_ms;
/* Waits for the end of a busy phase.
 * 사용 중 단계가 끝나기를 기다린다. */
void sdhci_settle(const struct kw_device *dev);
int sdhci_ios(const struct kw_device *dev, uint32_t hz, uint8_t width, uint8_t timing);
/* Reads (dir KW_MMC_DATA_READ) or writes blocks of the user area with CMD23, or one block with CMD17 or CMD24.
 * CMD23으로 사용자 영역의 블록을 읽거나(dir KW_MMC_DATA_READ) 쓴다. 한 블록이면 CMD17 또는 CMD24를 쓴다. */
int sdhci_blocks(const struct kw_device *dev, uint32_t dir, uint32_t block, void *buf, uint32_t blocks);
/* From any state to the transfer state with this width and timing. KW_OK, or the first error.
 * 어떤 상태에서든 지정한 폭과 타이밍의 전송 상태로 이동한다. KW_OK 또는 첫 오류를 반환한다. */
int sdhci_walk(const struct kw_device *dev, uint32_t hz, uint8_t width, uint8_t timing);
/* The device itself after a data phase that failed: CMD12, and its error bits are read.
 * 데이터 단계가 실패한 뒤 장치 자체에 CMD12를 보내고 오류 비트를 읽는다. */
void sdhci_card_recover(const struct kw_device *dev);

/* n blocks of content that depends on seed and place; the same comparison.
 * 시드와 위치에 따라 내용이 달라지는 n블록과 같은 방식의 비교 */
void sdhci_fill(uint8_t *buf, uint32_t blocks, uint32_t seed);
int  sdhci_same(const uint8_t *buf, uint32_t blocks, uint32_t seed);

#endif /* SDHCI_FIXTURE_H / SDHCI_FIXTURE_H 헤더 가드 끝 */

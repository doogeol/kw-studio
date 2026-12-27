/* The DW MSHC of dw.overlay.dts and an eMMC device behind it, on the simulated bus.
 * 시뮬레이션 버스의 dw.overlay.dts에 정의한 DW MSHC와 그 뒤의 eMMC 장치 */
#ifndef DW_FIXTURE_H
#define DW_FIXTURE_H

#include "dw_mshc_model.h"

#define DW_POOL_CHUNKS 256u
extern struct dw_mshc_model dw_hw;
extern struct emmc_card dw_card;

/* Behind kw_sim_bus_reset(): both in power-on state, the controller at KW_DT_EMMC_REG_BASE. part: 'A' to 'C'.
 * What the model must be told differently, a test writes into dw_hw afterwards.
 * kw_sim_bus_reset() 뒤 둘 다 전원 켠 직후 상태이며 컨트롤러는 KW_DT_EMMC_REG_BASE에 있다. part는 'A'~'C'다. 모델에 다르게
 * 알려 줄 값은 이후에 테스트가 dw_hw에 쓴다. */
void dw_fixture_map(char part, uint32_t fifo_depth);

#endif /* DW_FIXTURE_H / DW_FIXTURE_H 헤더 가드 끝 */

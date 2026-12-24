/* The DW MSHC of dw.overlay.dts and an eMMC device behind it, on the simulated bus. */
#ifndef DW_FIXTURE_H
#define DW_FIXTURE_H

#include "dw_mshc_model.h"

#define DW_POOL_CHUNKS 256u
extern struct dw_mshc_model dw_hw;
extern struct emmc_card dw_card;

/* Behind kw_sim_bus_reset(): both in power-on state, the controller at KW_DT_EMMC_REG_BASE. part: 'A' to 'C'.
 * What the model must be told differently, a test writes into dw_hw afterwards. */
void dw_fixture_map(char part, uint32_t fifo_depth);

#endif /* DW_FIXTURE_H */

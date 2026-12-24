/* The host of sdhci.overlay.dts with its register model, its clocks and an eMMC device, for the tests of driver dwcmshc. And a
 * hand-made protocol, the few commands that a test needs to bring the device into its transfer state without subsys/emmc. */
#ifndef SDHCI_FIXTURE_H
#define SDHCI_FIXTURE_H

#include "clk_reg_model.h"
#include "devicetree_generated.h"
#include "dwcmshc_model.h"
#include "emmc_card_model.h"
#include <kw/drivers/mmc.h>
#include <kw/dtcfg/dwcmshc.h>
#include "kw_sim_bus.h"
#include "mmc/dwcmshc.h"
#include "mmc/dwcmshc_regs.h"

#define HOST     (&kw_dev_emmc0)
#define BASE     KW_DT_EMMC0_REG_BASE
#define RCA      0x00010000u            /* the address that the tests give to the device, as an argument */
#define OSC_HZ   200000000u
#define R1       KW_MMC_RSP_R1

extern struct emmc_card card;
extern struct dwcmshc_model hw;
extern struct clk_reg_model clk;

/* Power-on state of the chip and of the RAM of its devices: the bus is reset, the models are mapped, nothing has run. part: of
 * emmc_card_fixture(). adjust: NULL, or changes the parameters of the controller model before it starts. */
void sdhci_world(char part, void (*adjust)(struct kw_sim_model_cfg *cfg));
/* Bits 0 and 1: the bus clock and the base clock of the host run. */
uint32_t sdhci_clocks(void);
/* Violations of the bus, the controller and the device so far. */
uint32_t sdhci_violations(void);

/* One command without data, or with `blocks` blocks at buf; flags: KW_MMC_*. The result of the host; the request is `last`. */
int sdhci_cmd(const struct kw_device *dev, uint8_t opcode, uint32_t arg, uint32_t flags);
int sdhci_data(const struct kw_device *dev, uint8_t opcode, uint32_t arg, uint32_t flags, void *buf, uint32_t blocks);
extern struct kw_mmc_req last;
/* Software limit of the next data phases in ms; 0, as after sdhci_world(): one that no healthy transfer reaches. */
extern uint16_t sdhci_limit_ms;
/* Waits for the end of a busy phase. */
void sdhci_settle(const struct kw_device *dev);
int sdhci_ios(const struct kw_device *dev, uint32_t hz, uint8_t width, uint8_t timing);
/* Reads (dir KW_MMC_DATA_READ) or writes blocks of the user area with CMD23, or one block with CMD17 or CMD24. */
int sdhci_blocks(const struct kw_device *dev, uint32_t dir, uint32_t block, void *buf, uint32_t blocks);
/* From any state to the transfer state with this width and timing. KW_OK, or the first error. */
int sdhci_walk(const struct kw_device *dev, uint32_t hz, uint8_t width, uint8_t timing);
/* The device itself after a data phase that failed: CMD12, and its error bits are read. */
void sdhci_card_recover(const struct kw_device *dev);

/* n blocks of content that depends on seed and place; the same comparison. */
void sdhci_fill(uint8_t *buf, uint32_t blocks, uint32_t seed);
int  sdhci_same(const uint8_t *buf, uint32_t blocks, uint32_t seed);

#endif /* SDHCI_FIXTURE_H */

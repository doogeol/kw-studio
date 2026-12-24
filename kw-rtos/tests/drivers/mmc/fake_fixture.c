/* The host of fake.overlay.dts for the suites of the eMMC subsystem, see mmc_fixture.h. It has no registers. */
#include "fake_mmc.h"
#include "mmc_fixture.h"

void mmc_hw_map(void) { }

void mmc_hw_power_on(void)
{
    memset(HOST->data, 0, sizeof(struct fake_mmc_data));
    memset(NO_CARD->data, 0, sizeof(struct fake_mmc_data));
    ((struct fake_mmc_data *)HOST->data)->card = &mmc_card;
}

void mmc_hw_between(void (*fn)(void)) { ((struct fake_mmc_data *)HOST->data)->between = fn; }
uint32_t mmc_hw_hz(uint32_t most) { return most; }
void mmc_hw_dead(int on) { ((struct fake_mmc_data *)HOST->data)->dead = (uint8_t)on; }

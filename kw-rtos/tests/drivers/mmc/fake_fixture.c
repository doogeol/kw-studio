/* The host of fake.overlay.dts for the suites of the eMMC subsystem, see mmc_fixture.h. It has no registers.
 * eMMC 서브시스템 테스트 모음에 쓰는 fake.overlay.dts의 호스트다. 레지스터가 없다. mmc_fixture.h를 참조한다. */
#include "fake_mmc.h"
#include "mmc_fixture.h"

void mmc_hw_map(void) { }

void mmc_hw_power_on(void)
{
    memset(HOST->data, 0, sizeof(struct fake_mmc_data));
    ((struct fake_mmc_data *)HOST->data)->card = &mmc_card;
}

void mmc_hw_between(void (*fn)(void)) { ((struct fake_mmc_data *)HOST->data)->between = fn; }
int  mmc_hw_entry(void (*fn)(void)) { ((struct fake_mmc_data *)HOST->data)->entry = fn; return 1; }
uint32_t mmc_hw_hz(uint32_t most) { return most; }
int  mmc_hw_running(void) { return 0; }
int  mmc_hw_idle(void) { return !((const struct fake_mmc_data *)HOST->data)->in_request; }
uint32_t mmc_hw_mapped(void) { return 0; }
int  mmc_hw_timing(void) { return 1; }
uint32_t mmc_hw_dma_blocks(void) { return 0; }
void mmc_hw_stop_dma(void) { }
void mmc_hw_quiet(int on) { ((struct fake_mmc_data *)HOST->data)->quiet = (uint8_t)on; }
void mmc_hw_dead(int on) { ((struct fake_mmc_data *)HOST->data)->dead = (uint8_t)on; }

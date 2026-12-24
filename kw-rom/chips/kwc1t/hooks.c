/* Chip "kwc1t", PLACEHOLDER test chip: its hooks, on the invented registers named in chip.h. */
#include "rom.h"
#define GATES (KW_CHIP_SYS_BASE + 0u)
#define CAUSE (KW_CHIP_SYS_BASE + 4u)

void kwc1t_early_init(void)
{
    wr32(GATES, 6u);                    /* SPI and UART; the eMMC host gets its clock when it is used */
}

uint32_t kwc1t_reset_reason(void)
{
    return rd32(CAUSE);                 /* this register happens to hold the codes of contract 5.2 */
}

void kwc1t_emmc_clock_on(void)
{
    wr32(GATES, rd32(GATES) | 1u);
}

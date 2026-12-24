/* SoC "kwref_arm_t", PLACEHOLDER test chip: its hooks, on the invented registers of the node "sys" in soc.dtsi. */
#include <kw/rom.h>
#define GATES (KW_DT_SYS_BASE + 0u)
#define CAUSE (KW_DT_SYS_BASE + 4u)

void kwref_arm_t_early_init(void)
{
    wr32(GATES, 6u);                    /* SPI and UART; the eMMC host gets its clock when it is used */
}

uint32_t kwref_arm_t_reset_reason(void)
{
    return rd32(CAUSE);                 /* this register happens to hold the codes of contract 5.2 */
}

void kwref_arm_t_emmc_clock_on(void)
{
    wr32(GATES, rd32(GATES) | 1u);
}

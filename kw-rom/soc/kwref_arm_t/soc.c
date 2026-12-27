/* SoC "kwref_arm_t", PLACEHOLDER test chip: its hooks, on the invented registers of the node "sys" in soc.dtsi. */
#include <kw/rom.h>
#define GATES (KW_DT_SYS_BASE + 0u)
#define CAUSE (KW_DT_SYS_BASE + 4u)

void kwref_arm_t_early_init(void)
{
    wr32(GATES, 6u);                    /* SPI and UART; the eMMC host gets its clock when it is used
                                         * SPI와 UART용이다. eMMC 호스트는 사용할 때 클럭을 받는다. */
}

uint32_t kwref_arm_t_reset_reason(void)
{
    return rd32(CAUSE);                 /* this register happens to hold the codes of contract 5.2
                                         * 이 레지스터는 마침 규약 5.2의 코드를 그대로 담는다 */
}

void kwref_arm_t_emmc_clock_on(void)
{
    wr32(GATES, rd32(GATES) | 1u);
}

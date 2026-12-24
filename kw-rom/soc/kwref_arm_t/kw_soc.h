/* SoC "kwref_arm_t", PLACEHOLDER test chip: its hooks, C only. include/kw/rom.h says what each must do. */
#ifndef KW_SOC_KWREF_ARM_T_H
#define KW_SOC_KWREF_ARM_T_H
#include <kwref_arm/kw_soc.h>
#include <stdint.h>
void     kwref_arm_t_early_init(void);
uint32_t kwref_arm_t_reset_reason(void);
void     kwref_arm_t_emmc_clock_on(void);
#define soc_early_init()    kwref_arm_t_early_init()
#define soc_reset_reason()  kwref_arm_t_reset_reason()
#define soc_emmc_clock_on() kwref_arm_t_emmc_clock_on()
#endif

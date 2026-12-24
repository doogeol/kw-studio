/* Chip "kwc1t", PLACEHOLDER test chip: its hooks, C only. src/rom.h says what each must do. */
#ifndef KW_HOOKS_KWC1T_H
#define KW_HOOKS_KWC1T_H
#include "../kwc1/hooks.h"
#include <stdint.h>
void     kwc1t_early_init(void);
uint32_t kwc1t_reset_reason(void);
void     kwc1t_emmc_clock_on(void);
#define chip_early_init()    kwc1t_early_init()
#define chip_reset_reason()  kwc1t_reset_reason()
#define chip_emmc_clock_on() kwc1t_emmc_clock_on()
#endif

/* The clocks of the eMMC host under test: "kw,sim-mmcclk", clock 0 for the registers, clock 1 for the card side. */
#ifndef MMCCLK_H
#define MMCCLK_H

#include <stdint.h>

#define MMCCLK_CIU_HZ 104000000u
extern int mmcclk_on[2];            /* enables without their disable */
extern int mmcclk_refuse[2];        /* what the next enable answers, once; 0: it works */
extern uint32_t mmcclk_hz[2];
/* Rates and counts as after a reset. */
void mmcclk_reset(void);

#endif /* MMCCLK_H */

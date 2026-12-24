/* Chip "kwcv", PLACEHOLDER test chip: hook functions of the chip, C only. src/rom.h lists the hooks.
 * A RISC-V core has no reset request of its own, so the chip must name one: here an invented register. */
#ifndef KW_HOOKS_KWCV_H
#define KW_HOOKS_KWCV_H
#define chip_reset() wr32(KW_CHIP_RESET_REG, 1u)
#endif

/* Chip "kwc1t", PLACEHOLDER test chip, never a real part: kwc1 with a reset clock of 12 MHz, and with clock gates in front of
 * the ROM's devices, so that hooks (hooks.h, hooks.c) run in machine code and nothing in ROM and tests depends on 8 MHz.
 * With its sim.py it is also the example of a chip that brings hooks. */
#ifndef KW_CHIP_KWC1T_H
#define KW_CHIP_KWC1T_H
#include "../kwc1/chip.h"
#undef  KW_CHIP_ID
#define KW_CHIP_ID            0x4B72          /* 0x4B70..0x4B7F are kept for test chips: contract 9.2 */
#undef  KW_ROM_VERSION
#define KW_ROM_VERSION        0x7F72          /* outside the register of real masks: a test chip gets none */

#undef  KW_CHIP_RESET_HZ
#define KW_CHIP_RESET_HZ      12000000
#undef  KW_CHIP_EMMC_DIV_ID
#define KW_CHIP_EMMC_DIV_ID   15              /* 400 kHz */
#undef  KW_CHIP_EMMC_DIV_XFER
#define KW_CHIP_EMMC_DIV_XFER 1               /* 6 MHz */
#undef  KW_CHIP_UART_DIV
#define KW_CHIP_UART_DIV      104             /* 115385 baud */

/* Invented block of registers, used by hooks.c only: 0x00 clock gates (bit 0 eMMC host, 1 SPI, 2 UART; 1 = clock on), 0x04
 * cause of the last reset. */
#define KW_CHIP_SYS_BASE      0x40060000
#endif

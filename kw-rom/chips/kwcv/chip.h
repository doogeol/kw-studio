/* Chip "kwcv", PLACEHOLDER test chip, never a real part: two RV32IMC harts, eMMC host DW MSHC.
 * DRAFT: no RISC-V compiler was at hand, so no ROM for this chip was ever built. Every address, clock and divider is invented. The comments of chips/kwc1/chip.h explain the numbers.
 * Numbers only: C, assembly and the linker script include this file. */
#ifndef KW_CHIP_KWCV_H
#define KW_CHIP_KWCV_H

#define KW_CHIP_ID            0x4B7A          /* 0x4B70..0x4B7F are kept for test chips: contract 9.2 */
#define KW_ROM_VERSION        0x7F7A          /* outside the register of real masks: a test chip gets none */
#define KW_CHIP_CPU_ACCEPT    0x00010000      /* CPU kind 0x10 = RV32IMC with Zicsr and Zifencei */

#define KW_CHIP_ROM_BASE      0x00000000
#define KW_CHIP_ROM_SIZE      0x4000
#define KW_CHIP_CODE_BASE     0x10000000
#define KW_CHIP_CODE_SIZE     0x00040000
#define KW_CHIP_DATA_BASE     0x20000000
#define KW_CHIP_DATA_SIZE     0x00020000

#define KW_CHIP_CORES         2
#define KW_CHIP_VECTOR_RELAY  0               /* mtvec is writable: an image installs its own handler */
#define KW_CHIP_RESET_REG     0x40000010      /* used by the invented reset request of hooks.h only */

/* Not measured on this CPU: low guesses, which can only make the waits longer than asked for. */
#define KW_CHIP_RESET_HZ      8000000
#define KW_CHIP_POLL_CYCLES   5
#define KW_CHIP_LOOP_CYCLES   7

#define KW_CHIP_EMMC_BASE     0x40010000
#define KW_CHIP_EMMC_FIFO     0x200
#define KW_CHIP_EMMC_DIV_ID   10
#define KW_CHIP_EMMC_DIV_XFER 0
#define KW_CHIP_EMMC_PWR      0x0F
#define KW_CHIP_EMMC_POWER_MS 36

#define KW_CHIP_SPI_BASE      0x40020000
#define KW_CHIP_UART_BASE     0x40030000
#define KW_CHIP_UART_DIV      69

#define KW_CHIP_ERRATUM_EMMC_RESET_TWICE 0
#endif

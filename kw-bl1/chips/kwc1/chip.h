/* PLACEHOLDER reference chip "kwc1" (Cortex-M0): every address, size and clock number here is invented until a real
 * part exists.
 *
 * Numbers only, without suffix: C, assembly, the linker script and tools/imgargs.in include this file. Chips derived
 * from this one include it and redefine what differs. The boot contract calls these numbers the chip table; the ROM
 * and the firmware hold copies of their own. */
#ifndef KW_CHIP_KWC1_H
#define KW_CHIP_KWC1_H

/* Identity and CPU (contract 9.1, 9.2) */
#define KW_CHIP_ID            0x4B01
#define KW_CHIP_CPU_KIND      0x01            /* the kind this BL1 is compiled for: "cpu" of its own image header */
#define KW_CHIP_CPU_ACCEPT    0x00000002      /* bit n: firmware of CPU kind n runs here */
#define KW_CHIP_VECTOR_RELAY  1               /* 1: CPU without VTOR, exceptions come through the relay word */

/* Memory (contract 6) */
#define KW_CHIP_CODE_BASE     0x10000000
#define KW_CHIP_CODE_SIZE     0x00020000
#define KW_CHIP_LOADER_SIZE   16384           /* loader area at the end of code RAM: where this BL1 lives */
#define KW_CHIP_DATA_BASE     0x20000000
#define KW_CHIP_DATA_SIZE     0x00010000

/* Clock. The two cycle counts turn milliseconds into turns of a loop. A count that is too low only makes a bound or a
 * delay longer, one that is too high makes it too short: take the lowest that the CPU can reach. */
#define KW_CHIP_CLOCK_HZ      8000000         /* highest CPU clock BL1 runs with, the reset clock included */
#define KW_CHIP_POLL_CYCLES   9               /* fewest CPU cycles of one turn of a poll loop */
#define KW_CHIP_LOOP_CYCLES   14              /* fewest CPU cycles of one turn of the loop in bl1_delay_ms() */
#define KW_CHIP_CLK_BASE      0x40000000      /* clock controller */
#define KW_CHIP_PLL_HZ        0               /* CPU clock BL1 sets; 0 = not known yet, the reset clock stays */

/* eMMC host controller */
#define KW_CHIP_EMMC_BASE     0x40010000
#define KW_CHIP_EMMC_FIFO     0x200           /* DW MSHC: offset of the data FIFO; 0x100 before release 2.40a */
#define KW_CHIP_EMMC_DIV_ID   10              /* card clock at most 400 kHz: input clock / (2 * 10) */
#define KW_CHIP_EMMC_DIV_XFER 0               /* card clock at most 20 MHz: 0 = the input clock */
#define KW_CHIP_EMMC_PWR      0x0F            /* DWC_mshc: value of the power control byte */
#define KW_CHIP_EMMC_POWER_MS 1               /* the ROM has waited for the supply; the CMD1 loop covers the rest */

/* Placeholder SPI controller and UART */
#define KW_CHIP_SPI_BASE      0x40020000
#define KW_CHIP_UART_BASE     0x40030000
#define KW_CHIP_UART_DIV      69              /* 115200 baud from 8 MHz */

/* Errata: 0 = this silicon does not have it. A revision that has it redefines the number to 1. */
#define KW_CHIP_ERRATUM_PLL_SLOW_LOCK 0       /* the PLL needs up to 10 ms instead of 1 ms to lock */
#endif

/* Chip "kwc1", PLACEHOLDER reference chip: two Cortex-M0, eMMC host DW MSHC. No real part exists yet: every address,
 * clock and divider below is invented and must be replaced by the numbers of the real chip.
 *
 * Numbers only, without suffix and without casts: C, assembly and the linker script include this file. A derived chip
 * includes it and redefines what differs. */
#ifndef KW_CHIP_KWC1_H
#define KW_CHIP_KWC1_H

#define KW_CHIP_ID            0x4B01
#define KW_ROM_VERSION        1               /* counted in one register across all chips: contract 9.2 */
#define KW_CHIP_CPU_ACCEPT    0x00000002      /* bit n: images of CPU kind n run here (1 = Cortex-M0): contract 9.1 */

/* Memory map (contract 9.3). The ROM may load to all of code RAM; it uses the last 4 KiB of data RAM itself. */
#define KW_CHIP_ROM_BASE      0x00000000
#define KW_CHIP_ROM_SIZE      0x4000
#define KW_CHIP_CODE_BASE     0x10000000
#define KW_CHIP_CODE_SIZE     0x00020000
#define KW_CHIP_DATA_BASE     0x20000000
#define KW_CHIP_DATA_SIZE     0x00010000

#define KW_CHIP_CORES         2
#define KW_CHIP_VECTOR_RELAY  1               /* 1 = the CPU has no VTOR: the ROM table forwards every exception */
#define KW_CHIP_COREID_ADDR   0x40000000      /* read by the invented macro of start.inc only */

/* Time. The two cycle counts turn milliseconds into polls and loop turns. Both are the FEWEST cycles one turn can take
 * on this CPU with this memory: a number that is too small only makes the waits longer, one that is too large makes
 * them too short. Measured for a Cortex-M0 without wait states; tests/sim/test_time.py measures every wait again. */
#define KW_CHIP_RESET_HZ      8000000
#define KW_CHIP_POLL_CYCLES   9               /* one turn of the fastest poll loop of this ROM */
#define KW_CHIP_LOOP_CYCLES   14              /* one turn of the loop in rom_delay_ms() */

/* eMMC. The dividers are in the encoding of the host IP: both hosts divide by 2 x n, 0 = not at all. */
#define KW_CHIP_EMMC_BASE     0x40010000
#define KW_CHIP_EMMC_FIFO     0x200           /* DW MSHC: offset of the data FIFO, 0x100 before version 2.40a */
#define KW_CHIP_EMMC_DIV_ID   10              /* 400 kHz, the most a device takes until CMD7 */
#define KW_CHIP_EMMC_DIV_XFER 0               /* 8 MHz; at most 20 MHz */
#define KW_CHIP_EMMC_PWR      0x0F            /* DWC_mshc: power byte, 3.3 V on */
#define KW_CHIP_EMMC_POWER_MS 36              /* "supply on" to the first command: ramp of up to 35 ms + 1. 1 where the
                                                 supply is up before the SoC leaves reset */

#define KW_CHIP_SPI_BASE      0x40020000
#define KW_CHIP_UART_BASE     0x40030000
#define KW_CHIP_UART_DIV      69              /* 115200 baud, 8N1 */

/* Errata: 1 on the silicon that has the fault. Code tests them as if (KW_CHIP_ERRATUM_...), which costs nothing at 0. */
#define KW_CHIP_ERRATUM_EMMC_RESET_TWICE 0    /* the eMMC host must be reset twice (invented) */
#endif

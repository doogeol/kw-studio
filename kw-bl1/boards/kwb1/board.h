/* PLACEHOLDER reference board "kwb1" as BL1 sees it: its identity, the options of BL1, the hooks of the board.
 * A board derived from this one includes it and redefines what differs. */
#ifndef KW_BOARD_KWB1_H
#define KW_BOARD_KWB1_H

#define KW_BL1_VERSION     1            /* the version field of this BL1's image header */
#define KW_BOARD_ID        0x0001       /* 0 = built for every board of the chip */

#define KW_BL1_EMMC        1            /* 0 none, 1 slots in the boot areas, 2 slots in the user area */
#define KW_BL1_NOR         1            /* SPI NOR */
#define KW_BL1_STREAM      0            /* own recovery over the UART */
#define KW_BL1_TRIALS      1            /* starts of a firmware on trial, 1..4 */
#define KW_BL1_TRIAL_WDT_S 0            /* watchdog seconds of a trial start when the request names none, 0 = none */
#define KW_BL1_ROUNDS      3            /* fruitless rounds before a BL1 without stream asks the ROM for its recovery */
#define KW_BL1_EMMC_RELIABLE 1          /* state block by reliable write when the device takes CMD23 */
#define KW_BL1_SIG_REQUIRED 0           /* 1 = refuse a firmware without signature block; needs bl1_sig_check() */

#define board_medium()     1u           /* searched first when the ROM names no storage: 1 or 2 eMMC, 3 NOR */
#endif

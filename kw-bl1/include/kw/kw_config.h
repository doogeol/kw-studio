/* kw-bl1: the software options of BL1 with their defaults. A board sets the ones it wants otherwise in KW_BOARD_CONFIG of its
 * board.cmake (NAME=VALUE); a derived board inherits them. Numbers only: tests/emu/config.in and scripts/imgargs.in include
 * this file too, and cmake/kw_chain.cmake refuses an option that has no line "#define KW_CFG_..." here. Facts about the
 * hardware are no options: they are in the devicetree. */
#ifndef KW_CONFIG_H
#define KW_CONFIG_H

#ifndef KW_CFG_BL1_VERSION              /* the version field of this BL1's image header */
#define KW_CFG_BL1_VERSION       1
#endif
#ifndef KW_CFG_BL1_TRIALS               /* starts of a firmware on trial, 1..4 */
#define KW_CFG_BL1_TRIALS        1
#endif
#ifndef KW_CFG_BL1_TRIAL_WDT_S          /* watchdog seconds of a trial start when the request names none, 0 = none */
#define KW_CFG_BL1_TRIAL_WDT_S   0
#endif
#ifndef KW_CFG_BL1_ROUNDS               /* fruitless rounds before a BL1 without stream asks the ROM for its recovery */
#define KW_CFG_BL1_ROUNDS        3
#endif
#ifndef KW_CFG_BL1_EMMC_RELIABLE        /* 1 = state block by reliable write when the device takes CMD23 */
#define KW_CFG_BL1_EMMC_RELIABLE 1
#endif
#ifndef KW_CFG_BL1_SIG_REQUIRED         /* 1 = refuse a firmware without signature block; needs bl1_sig_check() */
#define KW_CFG_BL1_SIG_REQUIRED  0
#endif
#endif

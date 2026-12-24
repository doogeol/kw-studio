/* PLACEHOLDER derived board "kwb1n": kwb1 without eMMC, the slots are in SPI NOR; a firmware gets two trial starts. */
#ifndef KW_BOARD_KWB1N_H
#define KW_BOARD_KWB1N_H
#include "../kwb1/board.h"
#undef  KW_BOARD_ID
#define KW_BOARD_ID        0x0002
#undef  KW_BL1_EMMC
#define KW_BL1_EMMC        0
#undef  KW_BL1_TRIALS
#define KW_BL1_TRIALS      2
#undef  board_medium
#define board_medium()     3u
#endif

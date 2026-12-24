/* Board "kwb1n", PLACEHOLDER derived board: kwb1 without eMMC, SPI NOR only. */
#ifndef KW_BOARD_KWB1N_H
#define KW_BOARD_KWB1N_H
#include "../kwb1/board.h"
#undef  KW_ROM_EMMC
#define KW_ROM_EMMC 0
#undef  board_media
#define board_media() 3u
#endif

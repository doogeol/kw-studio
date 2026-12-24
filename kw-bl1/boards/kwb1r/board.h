/* PLACEHOLDER derived board "kwb1r": the recovery BL1 of kwb1. It asks for a firmware on its own UART when storage has
 * none. Sent through the stream of the ROM, it brings in a firmware that the ROM itself refuses (min_bl1 of 1 or more). */
#ifndef KW_BOARD_KWB1R_H
#define KW_BOARD_KWB1R_H
#include "../kwb1/board.h"
#undef  KW_BL1_STREAM
#define KW_BL1_STREAM      1
#endif

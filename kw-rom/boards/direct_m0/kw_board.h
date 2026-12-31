#ifndef KW_BOARD_DIRECT_M0_H
#define KW_BOARD_DIRECT_M0_H
#include <custom_m0/kw_board.h>

/* Never select BL1, including after a warm request or on UART recovery. */
#define PRODUCT_FW_ONLY 1
#endif

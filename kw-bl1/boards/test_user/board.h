/* Test board "test_user": kwb1 with the options no other board here has: the slots in the user area of the eMMC, the state
 * block by a plain write. It exists to run this code as machine code and is never a real board. */
#ifndef KW_BOARD_TEST_USER_H
#define KW_BOARD_TEST_USER_H
#include "../kwb1/board.h"
#undef  KW_BL1_EMMC
#define KW_BL1_EMMC        2
#undef  KW_BL1_EMMC_RELIABLE
#define KW_BL1_EMMC_RELIABLE 0
#undef  board_medium
#define board_medium()     2u
#endif

#ifndef KW_BOARD_CUSTOM_M0_H
#define KW_BOARD_CUSTOM_M0_H
#include <ref_m0/kw_board.h>
#include <stdint.h>

void product_boot(uint32_t medium);
#define board_boot_policy(medium) product_boot(medium)
#endif

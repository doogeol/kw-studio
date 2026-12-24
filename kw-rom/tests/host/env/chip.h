/* Host tests: a layer over the chip.h of the chip under test (see hooks.h beside this file). KW_TEST_CODE_SIZE gives it
 * more code RAM: the largest firmware a slot holds does not fit into the code RAM of the reference chip, so the limit of
 * the slot could not be told from the limit of the RAM. */
#ifndef KW_TEST_CHIP_H
#define KW_TEST_CHIP_H
#include_next <chip.h>
#ifdef KW_TEST_CODE_SIZE
#undef  KW_CHIP_CODE_SIZE
#define KW_CHIP_CODE_SIZE KW_TEST_CODE_SIZE
#endif
#endif

/* kw-bl1: where this image lives, from the numbers of chip.h. No C code: the linker script includes this file. */
#ifndef BL1_LAYOUT_H
#define BL1_LAYOUT_H
#define KW_BL1_BASE (KW_CHIP_CODE_BASE + KW_CHIP_CODE_SIZE - KW_CHIP_LOADER_SIZE)     /* first byte of this image */
#endif

/* kw-bl1: where this image lives, from the facts of the devicetree. No C code: the linker script includes this file. */
#ifndef KW_LAYOUT_H
#define KW_LAYOUT_H
#include <devicetree_facts.h>
#define KW_BL1_BASE (KW_DT_CODE_RAM_BASE + KW_DT_CODE_RAM_SIZE - KW_DT_LOADER_RAM_SIZE)     /* first byte of this image */
#endif

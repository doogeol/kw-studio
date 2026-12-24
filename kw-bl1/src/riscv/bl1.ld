/* kw-bl1, RV32: DRAFT, never linked. Same two areas as the Cortex-M script: LOAD = the loader area at the end of
 * code RAM, DATA = the last 4096 bytes of data RAM. The entry code comes first: the load address of the image is also
 * its entry. gp is never set up, so nothing may be placed for gp-relative access (the build turns relaxation off). */
#include <chip.h>
#include "layout.h"

MEMORY {
    LOAD (rwx) : ORIGIN = KW_BL1_BASE, LENGTH = KW_CHIP_LOADER_SIZE
    DATA (rw)  : ORIGIN = KW_CHIP_DATA_BASE + KW_CHIP_DATA_SIZE - 4096, LENGTH = 4096
}
ENTRY(bl1_reset)
SECTIONS {
    .text : {
        __bl1_start = .;
        KEEP(*(.text.bl1_reset))
        *(.text*)
        *(.rodata* .srodata*)
        *(.data* .sdata*)
        . = ALIGN(4);
        __bl1_end = .;
    } > LOAD
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss* .sbss*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > DATA
    __stack_top = ORIGIN(DATA) + LENGTH(DATA);
    /DISCARD/ : { *(.comment) }
}
ASSERT(__bl1_end - __bl1_start <= 61440, "BL1 is larger than its slot (contract 3)")
ASSERT(__stack_top - __bss_end >= 1024, "BL1 leaves less than 1 KiB of stack")

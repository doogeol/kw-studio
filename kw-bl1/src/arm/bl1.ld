/* kw-bl1, Cortex-M: where the image and its variables lie. Preprocessed with the chip's numbers.
 *
 * LOAD = the loader area, the end of code RAM: the ROM copies the image there, so code, constants and initialised
 *        data are in place at once and nothing is copied at the start. The vector table comes first: the load address
 *        of the image is also its entry.
 * DATA = the loader data area, the last 4096 bytes of data RAM: variables from its start, stack down from its end.
 */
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
        KEEP(*(.vectors))
        *(.text*)
        *(.rodata*)
        *(.data*)
        . = ALIGN(4);
        __bl1_end = .;
    } > LOAD
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > DATA
    __stack_top = ORIGIN(DATA) + LENGTH(DATA);
    /DISCARD/ : { *(.ARM.exidx*) *(.comment) }
}
ASSERT(__bl1_end - __bl1_start <= 61440, "BL1 is larger than its slot (contract 3)")
ASSERT(__stack_top - __bss_end >= 1024, "BL1 leaves less than 1 KiB of stack")

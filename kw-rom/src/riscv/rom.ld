/* kw-rom: linker script for RV32 (DRAFT, never linked). It is preprocessed with chip.h of the chosen chip.
 *
 * ROM: the reset code at the very start, code, read-only data, unused bytes (0xFF in rom.bin), end record in the last 16
 * bytes; so rom.bin always has exactly the size of the ROM.
 * RAM: only the loader data area, the last 4096 bytes of data RAM (contract 6): .bss at its start, the stack from its
 * end down. The rest of data RAM belongs to the firmware and may hold data that survives a warm reset. */
#include <chip.h>
#define LOADER_DATA 4096

MEMORY
{
    ROM (rx) : ORIGIN = KW_CHIP_ROM_BASE, LENGTH = KW_CHIP_ROM_SIZE
    RAM (rw) : ORIGIN = KW_CHIP_DATA_BASE + KW_CHIP_DATA_SIZE - LOADER_DATA, LENGTH = LOADER_DATA
}
ENTRY(rom_reset)
SECTIONS
{
    .vectors KW_CHIP_ROM_BASE : { KEEP(*(.vectors)) } > ROM
    .text : { *(.text*) } > ROM
    .rodata : { *(.srodata*) *(.rodata*) } > ROM
    .romend KW_CHIP_ROM_BASE + KW_CHIP_ROM_SIZE - 16 : { KEEP(*(.romend)) } > ROM
    .data : { *(.data*) *(.sdata*) } > RAM AT > ROM
    .bss (NOLOAD) : { . = ALIGN(4); __bss_start = .; *(.sbss*) *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > RAM
    /DISCARD/ : { *(.comment) }
}
ASSERT(SIZEOF(.data) == 0, "the ROM must not have initialised data: nothing copies it")
ASSERT(SIZEOF(.vectors) != 0, "the reset code is missing")
ASSERT(SIZEOF(.romend) == 16, "the end record must be the last 16 bytes")
ASSERT(SIZEOF(.bss) <= LOADER_DATA - 1024, "less than 1 KiB is left for the stack")

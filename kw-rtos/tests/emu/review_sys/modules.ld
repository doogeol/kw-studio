MEMORY { ROM (rx) : ORIGIN = 0x00000000, LENGTH = 0x4000 }
SECTIONS
{
    .vectors : { LONG(0x20002000) . = 0x100; } > ROM
    .text : { *(.text*) *(.rodata*) } > ROM
    .mod_a : { . = ALIGN(4); mod_a = .; *(.mod_a.1) *(.mod_a.2) . = ALIGN(4); mod_a_end = .; } > ROM
    .mod_b : { . = ALIGN(4); mod_b = .; *(.mod_b.1) *(.mod_b.2) . = ALIGN(4); mod_b_end = .; } > ROM
    .mod_c : { . = ALIGN(4); mod_c = .; *(.mod_c.1) *(.mod_c.2) . = ALIGN(4); mod_c_end = .; } > ROM
}

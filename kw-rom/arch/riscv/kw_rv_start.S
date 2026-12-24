/* kw-rom: start code for RV32, machine mode: reset, parking of the secondary harts, traps, jump into an image.
 *
 * DRAFT: written without an assembler, never assembled and never run. Assemble, run and review it before any use;
 * no RISC-V ROM may be frozen before that.
 *
 * Every hart enters rom_reset, the first bytes of the ROM. Only the boot hart writes RAM; the others wait in rom_park
 * with registers only until the firmware releases them through their gate (contract 5.4). */
#include <devicetree_facts.h>
#include <kw_levels.h>                  /* comments: a new file of the SoC builds this again: cmake/kw_dts.cmake */
#include <kw_soc_asm.inc>

#if !defined(KW_DT_VECTOR_RELAY) || !defined(KW_DT_NUM_CPUS)
#error "devicetree_facts.h must define KW_DT_VECTOR_RELAY and KW_DT_NUM_CPUS"
#endif
#if KW_DT_VECTOR_RELAY
#error "the relay of traps for a chip whose mtvec is fixed to the ROM is not written"
#endif

            .section .vectors, "ax", @progbits  # rom.ld puts it at the start of the ROM
            .global rom_reset
            .global rom_jump
rom_reset:  csrw  mie, zero
            la    t0, rom_trap
            csrw  mtvec, t0                 # direct mode (bits 1:0 = 0); rom_trap is aligned for every BASE rule
            soc_core_id_asm a0, t0         # a0 = number of this hart, 0 = boot hart (mhartid need not be contiguous)
            soc_ram_guard_asm
            bnez  a0, rom_park
            li    t0, KW_DT_DATA_RAM_BASE
            sw    zero, 0(t0)               # relay word: the ROM takes traps itself (contract 5)
            li    sp, KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE
            la    t0, __bss_start
            la    t1, __bss_end
1:          bgeu  t0, t1, 2f
            sw    zero, 0(t0)
            addi  t0, t0, 4
            j     1b
2:          call  rom_main
rom_park:   li    t0, KW_DT_NUM_CPUS
3:          bgeu  a0, t0, 3b
            addi  t1, a0, -1
            li    t0, 12
            mul   t1, t1, t0
            li    t0, KW_DT_DATA_RAM_BASE + 48
            add   t1, t1, t0
            li    t2, 0x53544F50
4:          lw    t0, 0(t1)
            bne   t0, t2, 4b
            li    t2, 0x474F4F4F
            li    t3, 0x5345454E
5:          sw    t3, 4(t1)
            lw    t0, 0(t1)
            bne   t0, t2, 5b
            fence rw, rw
            fence.i                         # this hart must see the code another hart loaded
            lw    t0, 8(t1)
            jr    t0                        # a0 = hart number
rom_jump:   mv    t0, a0                    # a0 = entry
            fence rw, rw
            fence.i
            li    a0, KW_DT_DATA_RAM_BASE
            li    a1, 0x4342574B
            jr    t0
rom_trapped: li   sp, KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE   # before the reset code sets it, and on a parked hart, sp is
            j     rom_fault                 # undefined. rom_fault(), which is C, asks for a reset: kw_arch_reset()
            .balign 256                     # mtvec keeps MODE in bits 1:0; some cores keep BASE to 64 or 256 bytes
            .option push
            .option norvc                   # every entry 4 bytes
rom_trap:   .rept 32                        # entry 0 serves direct mode, all of them a core that is always vectored
            j     rom_trapped
            .endr
            .option pop

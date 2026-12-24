/* DRAFT: written without an assembler, never run; compile and review it before use.
 * kw-bl1, RV32, machine mode: entry, jump, trap table. From the ROM: a0 = shared block, a1 = magic, mie = 0, sp undefined.
 * A chip whose mtvec is fixed to the ROM would write the relay word instead, as the Cortex-M code without VTOR does. */
#include <devicetree_facts.h>
#if KW_DT_VECTOR_RELAY
#error "kw,vector-relay: this start code sets mtvec and has no part for the relay word"
#endif
            .section .text.bl1_reset, "ax"
            .balign 4                       # contract 2.2: the entry is a multiple of 4
            .global bl1_reset
bl1_reset:  csrci mstatus, 8                # MIE off and nothing enabled, also when no ROM ran before: BL1 and
            csrw  mie, zero                 # the firmware count on it (contract 7)
            la    sp, __stack_top
            csrr  s0, mtvec                 # the trap vector of the ROM
            la    t0, bl1_trap
            csrw  mtvec, t0                 # traps inside BL1 end in bl1_fault
            la    t0, __bss_start
            la    t1, __bss_end
1:          bgeu  t0, t1, 2f
            sw    zero, 0(t0)
            addi  t0, t0, 4
            j     1b
2:          la    t0, bl1_rom_mtvec
            sw    s0, 0(t0)
            call  bl1_main                  # a0, a1 still as the ROM passed them
            .global bl1_jump
bl1_jump:   la    t0, bl1_rom_mtvec         # a0 = entry of the firmware
            lw    t0, 0(t0)
            csrw  mtvec, t0                 # the vector base is the ROM's again (contract 7)
            mv    t1, a0
            fence rw, rw
            fence.i
            li    a0, KW_DT_DATA_RAM_BASE
            li    a1, 0x4342574B
            jr    t1
            .balign 256                     # mtvec: MODE in bits 1:0; some cores keep BASE to 64 or 256 bytes [V]
            .option push
            .option norvc
bl1_trap:   .rept 32                        # entry 0 for direct mode, all of them for a core that is always vectored
            j     bl1_fault
            .endr
            .option pop
            .bss
bl1_rom_mtvec: .word 0

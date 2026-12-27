/* DRAFT: written without an assembler, never run; compile and review it before use.
 * kw-bl1, RV32, machine mode: entry, jump, trap table. From the ROM: a0 = shared block, a1 = magic, mie = 0, sp undefined.
 * A chip whose mtvec is fixed to the ROM would write the relay word instead, as the Cortex-M code without VTOR does.
 * 어셈블러 없이 작성하고 실행한 적 없는 초안이므로 사용 전에 컴파일하고 검토한다. kw-bl1의 RV32 머신 모드 진입점, 점프, 트랩
 * 테이블이다. ROM에서 받는 값은 a0 = 공유 블록, a1 = 매직 값, mie = 0이며 sp는 미정이다. mtvec가 ROM으로 고정된 칩은 VTOR가
 * 없는 Cortex-M 코드처럼 중계 워드를 써야 한다. */
#include <devicetree_facts.h>
#if KW_DT_VECTOR_RELAY
#error "kw,vector-relay: this start code sets mtvec and has no part for the relay word"
#endif
            .section .text.bl1_reset, "ax"
            .balign 4                       # contract 2.2: the entry is a multiple of 4 / 규약 2.2에 따라 진입점은 4의 배수다.
            .global bl1_reset
bl1_reset:  csrci mstatus, 8                # MIE off and nothing enabled, also when no ROM ran before: BL1 and / ROM을 먼저 실행하지 않았어도 MIE를 끄고 모든 인터럽트를 비활성화한다.
            csrw  mie, zero                 # the firmware count on it (contract 7) / BL1과 펌웨어는 이를 전제로 한다(규약 7).
            la    sp, __stack_top
            csrr  s0, mtvec                 # the trap vector of the ROM / ROM의 트랩 벡터
            la    t0, bl1_trap
            csrw  mtvec, t0                 # traps inside BL1 end in bl1_fault / BL1 안의 트랩은 bl1_fault에서 끝난다.
            la    t0, __bss_start
            la    t1, __bss_end
1:          bgeu  t0, t1, 2f
            sw    zero, 0(t0)
            addi  t0, t0, 4
            j     1b
2:          la    t0, bl1_rom_mtvec
            sw    s0, 0(t0)
            call  bl1_main                  # a0, a1 still as the ROM passed them / a0, a1은 ROM이 넘긴 값 그대로다.
            .global bl1_jump
bl1_jump:   la    t0, bl1_rom_mtvec         # a0 = entry of the firmware / a0 = 펌웨어 진입점
            lw    t0, 0(t0)
            csrw  mtvec, t0                 # the vector base is the ROM's again (contract 7) / 벡터 기준 주소를 다시 ROM의 값으로 돌린다(규약 7).
            mv    t1, a0
            fence rw, rw
            fence.i
            li    a0, KW_DT_DATA_RAM_BASE
            li    a1, 0x4342574B
            jr    t1
            .balign 256                     # mtvec: MODE in bits 1:0; some cores keep BASE to 64 or 256 bytes [V] / mtvec의 비트 1:0은 MODE다. 일부 코어는 BASE를 64 또는 256바이트에 정렬한다 [V].
            .option push
            .option norvc
bl1_trap:   .rept 32                        # entry 0 for direct mode, all of them for a core that is always vectored / 직접 모드는 항목 0을 쓰고 항상 벡터 모드인 코어는 모든 항목을 쓴다.
            j     bl1_fault
            .endr
            .option pop
            .bss
bl1_rom_mtvec: .word 0

/* kw-bl1, Cortex-M: vector table, entry, jump. ARMv6-M instructions only, used on every Cortex-M.
 * A CPU without a vector base register has its vectors in the ROM, which hands every exception to the table that the
 * relay word at the start of data RAM names (contract 5.5); the others have VTOR.
 * kw-bl1의 Cortex-M 벡터 테이블, 진입점, 점프 코드다. 모든 Cortex-M에서 쓸 수 있도록 ARMv6-M 명령어만 사용한다. 벡터 기준 주소
 * 레지스터가 없는 CPU는 벡터가 ROM에 있다. ROM이 데이터 RAM 맨 앞의 중계 워드가 가리키는 표로 모든 예외를 넘긴다(규약 5.5).
 * 나머지 CPU에는 VTOR가 있다. */
#include <devicetree_facts.h>
    .syntax unified
    .thumb

    .section .vectors, "a", %progbits
    .global bl1_vectors
bl1_vectors:
    .word __stack_top
    .word bl1_reset
    .rept 14                            @ BL1 enables no interrupt: only NMI and faults can arrive
                                        @ BL1은 인터럽트를 켜지 않아 NMI와 폴트만 올 수 있다.
    .word bl1_fault
    .endr

    .section .text.bl1_reset, "ax", %progbits
    .global bl1_reset
    .thumb_func
bl1_reset:                              @ from the ROM: r0 = shared block, r1 = magic, MSP = word 0, interrupts masked
                                        @ ROM에서 받는 값은 r0 = 공유 블록, r1 = 매직 값, MSP = 워드 0이며 인터럽트는 마스킹되어
                                        @ 있다.
    cpsid i
    ldr   r2, =bl1_vectors
#if KW_DT_VECTOR_RELAY
    ldr   r3, =KW_DT_DATA_RAM_BASE
    str   r2, [r3, #0]                  @ relay word: exceptions come to this table
                                        @ 중계 워드로 예외를 이 표에 보낸다.
#else
    ldr   r3, =0xE000ED08
    ldr   r4, [r3, #0]                  @ VTOR of the ROM, put back before the jump
                                        @ 점프 전에 복원할 ROM의 VTOR
    str   r2, [r3, #0]
#endif
    ldr   r2, =__bss_start
    ldr   r3, =__bss_end
    movs  r5, #0
1:  cmp   r2, r3
    bhs   2f
    stmia r2!, {r5}
    b     1b
2:
#if !KW_DT_VECTOR_RELAY
    ldr   r2, =bl1_rom_vtor
    str   r4, [r2, #0]
#endif
    bl    bl1_main
    b     .

    .global bl1_jump
    .thumb_func
bl1_jump:                               @ r0 = address of the firmware's vector table
                                        @ r0 = 펌웨어 벡터 테이블 주소
#if KW_DT_VECTOR_RELAY
    movs  r2, #0
    ldr   r3, =KW_DT_DATA_RAM_BASE
    str   r2, [r3, #0]                  @ exceptions go to the ROM again until the firmware takes them
                                        @ 펌웨어가 예외 처리를 맡을 때까지 예외는 다시 ROM으로 간다.
#else
    ldr   r2, =bl1_rom_vtor
    ldr   r2, [r2, #0]
    ldr   r3, =0xE000ED08
    str   r2, [r3, #0]
#endif
    dsb
    isb
    ldr   r2, [r0, #0]
    ldr   r3, [r0, #4]
    msr   msp, r2
    ldr   r0, =KW_DT_DATA_RAM_BASE
    ldr   r1, =0x4342574B
    bx    r3
    .ltorg
#if !KW_DT_VECTOR_RELAY
    .bss
    .global bl1_rom_vtor
bl1_rom_vtor: .word 0
#endif

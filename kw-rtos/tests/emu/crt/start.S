@ Start code of the C test programs: vector table, .data copy, .bss clear, test_main(), exit.
@ C 테스트 프로그램의 시작 코드다. 벡터 테이블, .data 복사, .bss 초기화, test_main(), 종료 순이다.
    .syntax unified
    .cpu cortex-m0
    .thumb

    .section .vectors, "a"
    .word __stack_top
    .word reset_handler
    .rept 46
    .word fault_handler             @ no test expects an exception
                                    @ 예외를 예상하는 테스트는 없다.
    .endr

    .text
    .thumb_func
    .global reset_handler
reset_handler:
    ldr r0, =__data_load
    ldr r1, =__data_start
    ldr r2, =__data_end
1:  cmp r1, r2
    bhs 2f
    ldmia r0!, {r3}
    stmia r1!, {r3}
    b 1b
2:  ldr r1, =__bss_start
    ldr r2, =__bss_end
    movs r3, #0
3:  cmp r1, r2
    bhs 4f
    stmia r1!, {r3}
    b 3b
4:  bl test_main
    ldr r1, =0x40000004             @ console EXIT register
                                    @ 콘솔 EXIT 레지스터
    str r0, [r1]
    b .

    .thumb_func
fault_handler:
    ldr r1, =0x40000004
    ldr r0, =0xDEAD
    str r0, [r1]
    b .

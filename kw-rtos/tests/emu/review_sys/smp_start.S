@ Start code of the multi-core test programs: every core gets 1 KiB of stack and calls smp_main(core number).
@ 멀티코어 테스트 프로그램의 시작 코드다. 코어마다 스택 1 KiB를 받고 smp_main(코어 번호)을 호출한다.
    .syntax unified
    .cpu cortex-m0
    .thumb

    .macro VECTOR name              @ handlers the C file does not define end in 'unexpected'
                                    @ C 파일이 정의하지 않은 핸들러는 'unexpected'로 간다.
    .weak \name
    .thumb_set \name, unexpected
    .word \name
    .endm

    .section .vectors, "a"
    .global vectors
vectors:
    .word __stack_top
    .word reset_handler
    VECTOR nmi_handler
    VECTOR hardfault_handler
    .rept 7
    .word unexpected
    .endr
    VECTOR svcall_handler
    .word unexpected
    .word unexpected
    VECTOR pendsv_handler
    VECTOR systick_handler
    .irp n, 0, 1, 2, 3, 4, 5, 6, 7
    VECTOR irq\n\()_handler
    .endr
    .rept 24
    .word unexpected
    .endr

    .text
    .thumb_func
    .global reset_handler
reset_handler:
    ldr r0, =0x40001000             @ COREID
                                    @ COREID 레지스터
    ldr r0, [r0]
    lsls r1, r0, #10
    mov r2, sp
    subs r2, r2, r1
    mov sp, r2
    bl smp_main
1:  wfi
    b 1b

    .thumb_func
unexpected:                         @ exit code 0xBAD00 + exception number
                                    @ 종료 코드는 0xBAD00 + 예외 번호다.
    mrs r0, ipsr
    ldr r1, =0xBAD00
    adds r0, r0, r1
    ldr r1, =0x40000004
    str r0, [r1]
    b .

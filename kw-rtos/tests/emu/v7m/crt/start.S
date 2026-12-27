@ Start code of the C programs for a Cortex-M3: vector table, .data, .bss, test_main(), exit.
@ The linker script and the output functions are those of ../crt.  A fault prints its status registers and ends the run.
@ Cortex-M3용 C 프로그램의 시작 코드다. 벡터 테이블, .data, .bss, test_main(), 종료 순이다. 링커 스크립트와 출력 함수는 ../crt의
@ 것을 쓴다. 결함이 발생하면 상태 레지스터를 출력하고 끝낸다.
    .syntax unified
    .cpu cortex-m3
    .thumb

    .section .vectors, "a"
    .word __stack_top
    .word reset_handler
    .rept 14
    .word fault_handler
    .endr
    .rept 32
    .word interrupt_handler
    .endr

    .text
    .thumb_func
    .global reset_handler
reset_handler:
    ldr r0, =__data_load
    ldr r1, =__data_start
    ldr r2, =__data_end
1:  cmp r1, r2
    ittt lo
    ldrlo r3, [r0], #4
    strlo r3, [r1], #4
    blo 1b
    ldr r1, =__bss_start
    ldr r2, =__bss_end
    movs r3, #0
2:  cmp r1, r2
    itt lo
    strlo r3, [r1], #4
    blo 2b
    ldr r0, =0xE000E100             @ all interrupts of the first 32 enabled; a test pends them from outside
                                    @ 앞쪽 인터럽트 32개를 모두 활성화한다. 테스트가 외부에서 대기 상태로 만든다.
    mov r1, #-1
    str r1, [r0]
    bl test_main
    ldr r1, =0x40000004             @ console EXIT register
                                    @ 콘솔 EXIT 레지스터
    str r0, [r1]
    b .

    .thumb_func
interrupt_handler:                  @ destroys what a handler may destroy
                                    @ 핸들러가 바꿔도 되는 값들을 덮어쓴다.
    mvn r0, r0
    mov r1, r0, ror #3
    subs r2, r0, r1
    adc r3, r2, r1, asr #1
    movs r12, #0
    bx lr

    .thumb_func
fault_handler:
    ldr r1, =0xE000ED28
    ldr r0, [r1]
    bl out_hex
    ldr r1, =0x40000004
    movw r0, #0xDEAD
    str r0, [r1]
    b .

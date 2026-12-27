@ Start code of the driver-core program: that of ../crt/start.S, but the 32 external interrupts go to one entry,
@ as in an image of the architecture layer.
@ 드라이버 코어 프로그램의 시작 코드다. ../crt/start.S를 기반으로 아키텍처 계층의 이미지처럼 외부 인터럽트 32개가 한 진입점으로
@ 가게 한다.
    .syntax unified
    .cpu cortex-m0
    .thumb

    .section .vectors, "a"
    .word __stack_top
    .word reset_handler
    .rept 14
    .word fault_handler             @ no test expects a system exception
                                    @ 시스템 예외를 예상하는 테스트는 없다.
    .endr
    .rept 32
    .word irq_entry                 @ external interrupts 0..31
                                    @ 외부 인터럽트 0~31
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

@ Code outside of the image, in the data RAM, as that of a loaded module: it calls through literals and names itself with its
@ start. Both functions end in the call, as GCC writes them on ARMv7-M: the return address is that of the caller, which is
@ firmware.
@ 로드한 모듈처럼 데이터 RAM에 있는 이미지 외부 코드다. 리터럴을 통해 호출하고 시작 주소로 자신을 식별한다. ARMv7-M에서 GCC가
@ 생성하듯 두 함수 모두 호출로 끝나므로 반환 주소는 호출자인 펌웨어의 주소다.
    .section .data.module, "awx"        @ x: else the assembler takes the two functions for data
                                        @ x가 없으면 어셈블러가 두 함수를 데이터로 본다.
    .balign 4
    .global module_start, module_end
module_start:
    .thumb_func
    .global module_get
module_get:                         @ int module_get(const struct kw_device *dev)
                                    @ int module_get(const struct kw_device *dev) 함수
    ldr r1, =module_start
    ldr r3, =kw_dev_get_from
    bx r3
    .thumb_func
    .global module_put
module_put:                         @ void module_put(const struct kw_device *dev)
                                    @ void module_put(const struct kw_device *dev) 함수
    ldr r1, =module_start
    ldr r3, =kw_dev_put_from
    bx r3
    .ltorg
module_end:

    .text
    .thumb_func
fault_handler:
    ldr r1, =0x40000004
    ldr r0, =0xDEAD
    str r0, [r1]
    b .

/* kw-rtos, Cortex-M: entry of the image and parking of the other cores. ARMv6-M instructions only: used on every
 * Cortex-M.
 * kw-rtos Cortex-M 이미지 진입과 다른 코어 대기를 처리한다. 모든 Cortex-M에서 쓰기 위해 ARMv6-M 명령만 사용한다. */
#include <kw/kw_arch.h>
#include <kw/boot_share.h>
#include <kw_soc_asm.inc>
    .syntax unified
    .thumb

/* Entered by core 0 from whatever ran before (interrupts masked, privileged, on MSP), and by every core of a chip that
 * starts at the image itself. No stack yet, and the registers hold nothing that is used.
 * 앞 단계를 실행한 코어 0이 인터럽트를 마스킹한 특권 모드에서 MSP를 사용해 진입한다. 이미지 자체에서 시작하는 칩은 모든 코어가
 * 진입한다. 아직 스택이 없고 레지스터의 기존 값은 쓰지 않는다. */
    .section .text.kw_reset, "ax", %progbits
    .global kw_reset
    .type kw_reset, %function
    .thumb_func
kw_reset:
    cpsid i
#if KW_DT_NUM_CPUS > 1
    kw_soc_core_id_asm r0, r1           @ r0 = number of this core
                                        @ r0은 이 코어의 번호다.
    cmp   r0, #0
    bne   kw_arch_park
#endif
    ldr   r0, =kw_arch_hstack + KW_CFG_HANDLER_STACK_SIZE
    mov   sp, r0                        @ core 0: top of its handler stack
                                        @ 코어 0의 핸들러 스택 맨 위
    ldr   r0, =__kw_data_start
    ldr   r1, =__kw_data_end
    ldr   r2, =__kw_data_load
1:  cmp   r0, r1
    bhs   2f
    ldmia r2!, {r3}
    stmia r0!, {r3}
    b     1b
2:  ldr   r0, =__kw_bss_start
    ldr   r1, =__kw_bss_end
    bl    fill_zero
    ldr   r0, =__kw_shared_start
    ldr   r1, =__kw_shared_end
    bl    fill_zero                     @ lock words: no other core runs this image yet
                                        @ 잠금 워드다. 아직 다른 코어는 이 이미지를 실행하지 않는다.
#if KW_CFG_VECTOR_MODE == KW_VECTOR_VTOR
    ldr   r1, =0xE000ED08               @ VTOR belongs to the core that writes it
                                        @ VTOR는 쓰는 코어에 속한다.
    ldr   r2, =kw_vectors
    str   r2, [r1, #0]
    dsb
#elif KW_CFG_VECTOR_MODE == KW_VECTOR_REMAP
    ldr   r0, =kw_vectors
    bl    kw_soc_vector_remap
#else
    ldr   r1, =KW_BOOT_SHARE_BASE       @ relay word: the ROM forwards the exceptions of every core to this table
                                        @ 중계 워드다. ROM은 모든 코어의 예외를 이 테이블로 전달한다.
    ldr   r2, =kw_vectors
    str   r2, [r1, #0]
#endif
#if defined(__ARM_ARCH_7EM__)
    bl    kw_arm_cpu_init               @ FPU on or off before the first C code that may use it
                                        @ FPU를 사용할 수 있는 첫 C 코드 전에 FPU를 켜거나 끈다.
#endif
#if KW_CFG_KERNEL_IRQ_PRIO
    movs  r0, #KW_CFG_KERNEL_IRQ_PRIO   @ boot context counts as masked in every build: KW_ARCH_KEY_UNMASKED() looks at
                                        @ 모든 빌드에서 부팅 문맥은 마스킹 상태로 본다. KW_ARCH_KEY_UNMASKED()의 검사 대상은
    msr   basepri, r0                   @ BASEPRI only here (ARMv7-M; kw_arch_start() clears it)
                                        @ 여기서는 BASEPRI뿐이다(ARMv7-M에서 kw_arch_start()가 지운다).
#endif
#if KW_CFG_BOOT
    bl    kw_boot_init                  @ information block and request, before anything depends on them
                                        @ 다른 코드가 의존하기 전에 정보 블록과 요청을 처리한다.
#if KW_CFG_BOOT_REQUIRE_INFO
    cmp   r0, #0
    bne   unfit
#endif
#endif
    bl    kw_soc_early_init
#if KW_CFG_BOARD_CLOCK_INIT
    bl    kw_board_clock_init           @ at every start: an earlier stage may have left any clock tree
                                        @ 이전 단계가 어떤 클록 트리든 남길 수 있으므로 매번 부팅할 때 수행한다.
    cmp   r0, #0
    bne   unfit
#endif
    bl    main                          @ does not return
                                        @ 반환하지 않는다.
    b     .
#if (KW_CFG_BOOT && KW_CFG_BOOT_REQUIRE_INFO) || KW_CFG_BOARD_CLOCK_INIT
unfit:
    movs  r0, #6
    movs  r1, #0
    bl    kw_fatal_hook
    b     .
#endif
    .size kw_reset, . - kw_reset

    .type fill_zero, %function
    .thumb_func
fill_zero:                              @ [r0, r1) := 0, word aligned
                                        @ 워드 정렬된 [r0, r1) 구간을 0으로 채운다.
    movs  r2, #0
1:  cmp   r0, r1
    bhs   2f
    stmia r0!, {r2}
    b     1b
2:  bx    lr
    .size fill_zero, . - fill_zero

#if KW_DT_NUM_CPUS > 1
/* r0 = number of the core, 1 or above. Waits at the gate of this core in the shared block (kw/boot_share.h) until core 0
 * releases it. Registers only: this image may have no stack for the core. A core with a number that the image is not
 * built for (KW_CFG_NUM_CORES or above) waits here for ever, because nobody opens its gate; the gates belong to all cores
 * of the chip, so its words are nobody else's.
 * r0은 1 이상인 코어 번호다. 코어 0이 풀어 줄 때까지 공유 블록(kw/boot_share.h)에서 이 코어의 게이트에 대기한다. 이 이미지에
 * 해당 코어용 스택이 없을 수 있으므로 레지스터만 쓴다. 빌드 대상이 아닌 번호(KW_CFG_NUM_CORES 이상)의 코어는 아무도 게이트를
 * 열지 않아 여기서 계속 기다린다. 칩의 모든 코어에 게이트가 하나씩 있으므로 해당 워드를 다른 용도로 쓰는 곳은 없다. */
    .global kw_arch_park
    .type kw_arch_park, %function
    .thumb_func
kw_arch_park:
    cmp   r0, #KW_DT_NUM_CPUS           @ a core the devicetree does not know has no gate
                                        @ devicetree에 없는 코어에는 게이트가 없다.
    bhs   .
    subs  r1, r0, #1
    movs  r2, #KW_BOOT_GATE_SIZE
    muls  r1, r2, r1
    ldr   r2, =KW_BOOT_SHARE_BASE + KW_BOOT_GATE_OFFSET
    adds  r1, r1, r2                    @ &KW_BOOT_SHARE->gate[core - 1]
                                        @ 게이트 주소는 &KW_BOOT_SHARE->gate[core - 1]이다.
    ldr   r3, =KW_BOOT_STOP
1:  ldr   r2, [r1, #0]                  @ phase 1: see core 0 act in THIS boot
                                        @ 1단계에서 이번 부팅의 코어 0 동작을 확인한다.
    cmp   r2, r3
    bne   1b
    ldr   r3, =KW_BOOT_GO
    ldr   r4, =KW_BOOT_SEEN
2:  str   r4, [r1, #4]                  @ phase 2: answer until released
                                        @ 2단계에서 풀려날 때까지 응답한다.
    ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   2b
    dmb                                 @ entry was written before GO
                                        @ GO 전에 entry를 썼다.
    ldr   r2, [r1, #8]
    bx    r2                            @ entry(core): r0 still holds the core
                                        @ entry(core)를 호출한다. r0에 코어 번호가 그대로 있다.
    .size kw_arch_park, . - kw_arch_park
#endif
    .ltorg

    .weak kw_soc_early_init
    .type kw_soc_early_init, %function
    .thumb_func
kw_soc_early_init:
    bx    lr
    .size kw_soc_early_init, . - kw_soc_early_init

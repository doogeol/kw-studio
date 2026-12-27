/* kw-rom: start code for Cortex-M: vector table, reset, parking of the secondary cores, relay of exceptions, jump into
 * an image. ARMv6-M instructions only, so one file serves every Cortex-M.
 *
 * Every core enters rom_reset. Only core 0 writes RAM; the others wait in rom_park with registers only until the
 * firmware releases them through their gate (contract 5.4). A core that leaves reset later goes the same way.
 * On a CPU without VTOR the table has all 48 entries and hands each exception to the table of the running image, whose
 * address is the first word of data RAM (contract 5.5); 0 there = the ROM itself handles it, by a reset.
 * kw-rom의 Cortex-M 시작 코드다. 벡터 테이블, 리셋, 보조 코어 대기, 예외 전달과 이미지로의 분기를 처리한다. ARMv6-M 명령만
 * 사용해 모든 Cortex-M에 파일 하나를 쓴다. 모든 코어가 rom_reset에 들어간다. 코어 0만 RAM에 쓰며 나머지는 펌웨어가 각 진입
 * 게이트로 실행을 허용할 때까지 rom_park에서 레지스터만 사용해 기다린다(규약 5.4). 나중에 리셋에서 풀리는 코어도 같은 경로를
 * 따른다. VTOR가 없는 CPU의 테이블은 48개 항목을 모두 갖추고 각 예외를 실행 중인 이미지의 테이블로 넘긴다. 이 테이블의 주소는
 * 데이터 RAM의 첫 워드에 있다(규약 5.5). 값이 0이면 ROM이 직접 리셋으로 처리한다. */
#include <devicetree_facts.h>
    .syntax unified
    .thumb
#include <kw_levels.h>                  /* comments: a new file of the SoC builds this again: cmake/kw_dts.cmake
                                         * 주석용이다. SoC에 새 파일이 생기면 다시 빌드한다(cmake/kw_dts.cmake). */
#include <kw_soc_asm.inc>               /* soc_core_id_asm, soc_ram_guard_asm: macros of the SoC
                                         * soc_core_id_asm과 soc_ram_guard_asm은 SoC 매크로다 */

#if !defined(KW_DT_VECTOR_RELAY) || !defined(KW_DT_NUM_CPUS)
#error "devicetree_facts.h must define KW_DT_VECTOR_RELAY and KW_DT_NUM_CPUS"
#endif

    .section .vectors, "a", %progbits
    .global rom_vectors
rom_vectors:
    .word KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE
    .word rom_reset
#if KW_DT_VECTOR_RELAY
    .rept 46                            @ 14 system exceptions + all 32 lines of ARMv6-M
                                        @ 시스템 예외 14개와 ARMv6-M의 전체 32개 라인
    .word rom_relay
    .endr
#else
    .rept 14                            @ the ROM enables no interrupt; an image brings its own table (VTOR)
                                        @ ROM에서는 인터럽트를 켜지 않는다. 이미지는 자체 테이블(VTOR)을 제공한다.
    .word rom_fault
    .endr
#endif

    .section .text.rom_reset, "ax", %progbits
    .global rom_reset
    .thumb_func
rom_reset:
    cpsid i
#if KW_DT_NUM_CPUS > 1
    soc_core_id_asm r0, r1             @ PLACEHOLDER: how a core reads its number
                                       @ PLACEHOLDER로 둔 코어 번호 읽기 방식
#else
    movs  r0, #0
#endif
    soc_ram_guard_asm                  @ empty unless RAM must be written before it is read
                                       @ 읽기 전에 RAM에 써야 하는 경우 외에는 비어 있다
#if KW_DT_NUM_CPUS > 1
    cmp   r0, #0
    bne   rom_park
#endif
    movs  r0, #0                        @ core 0 only: a core released later must not wipe the word
                                        @ 코어 0만 쓴다. 나중에 풀려난 코어가 이 워드를 지우면 안 된다.
    ldr   r1, =KW_DT_DATA_RAM_BASE
    str   r0, [r1, #0]                  @ relay word: the ROM takes exceptions itself (contract 5)
                                        @ 예외 전달 워드다. ROM이 직접 예외를 처리한다(규약 5).
    ldr   r0, =__bss_start
    ldr   r1, =__bss_end
    movs  r2, #0
1:  cmp   r0, r1
    bhs   2f
    stmia r0!, {r2}
    b     1b
2:  bl    rom_main
    b     .

#if KW_DT_NUM_CPUS > 1
    .thumb_func
rom_park:                               @ r0 = core (1..); registers only
                                        @ r0은 코어 번호(1부터)이며 레지스터만 사용한다
    cmp   r0, #KW_DT_NUM_CPUS
    bhs   .
    subs  r1, r0, #1
    movs  r2, #12
    muls  r1, r2, r1
    ldr   r2, =KW_DT_DATA_RAM_BASE + 48
    adds  r1, r1, r2
    ldr   r3, =0x53544F50
1:  ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   1b
    ldr   r3, =0x474F4F4F
    ldr   r4, =0x5345454E
2:  str   r4, [r1, #4]
    ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   2b
    dsb                                 @ core 0 has written the code this core jumps to: complete, and nothing fetched before
                                        @ 코어 0이 이 코어가 분기할 코드를 썼다. 쓰기를 완료하고 미리 가져온 명령은 없게 한다.
    isb
    ldr   r2, [r1, #8]
    bx    r2
#endif

#if KW_DT_VECTOR_RELAY
    .thumb_func
rom_relay:                              @ r0-r3, r12 are stacked: free. LR = EXC_RETURN stays
                                        @ r0-r3와 r12는 스택에 저장돼 자유롭게 쓸 수 있다. LR = EXC_RETURN은 유지한다.
    ldr   r1, =KW_DT_DATA_RAM_BASE
    ldr   r1, [r1, #0]
    cmp   r1, #0
    beq   1f
    mrs   r0, ipsr
    lsls  r0, r0, #2
    ldr   r1, [r1, r0]
    bx    r1
1:  bl    rom_fault
#endif

    .global rom_jump
    .thumb_func
rom_jump:                               @ r0 = address of the image's vector table
                                        @ r0은 이미지의 벡터 테이블 주소다
    dsb
    isb
    ldr   r2, [r0, #0]
    ldr   r3, [r0, #4]
    msr   msp, r2
    ldr   r0, =KW_DT_DATA_RAM_BASE
    ldr   r1, =0x4342574B
    bx    r3
    .ltorg

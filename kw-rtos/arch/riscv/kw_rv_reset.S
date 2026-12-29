/* kw-rtos, RV32: entry of the image, trap table, parking of the other cores.
 * tests/emu/test_riscv.py interprets the text.
 * kw-rtos RV32 이미지 진입, 트랩 테이블, 다른 코어 대기를 처리한다.
 * tests/emu/test_riscv.py가 텍스트를 해석한다. */
#include <kw/kw_arch.h>
#include <kw/boot_share.h>
#include <kw_soc_asm.inc>

    .section .kw_vectors, "ax", @progbits
    .global kw_vectors
    .type kw_vectors, @function
kw_vectors:
    j     kw_reset                      # the first instruction of the image is its entry / 이미지의 첫 명령이 진입점이다.
    .balign KW_SOC_MTVEC_ALIGN
    .option push
    .option norvc
kw_rv_trap_table:                       # 32 jumps of 4 bytes: serves cores that go to the base and cores that index / 4바이트 점프 32개다. 기준 주소로 바로 가는 코어와 인덱스를 쓰는 코어를 모두 지원한다.
    .rept 32
    j     kw_rv_trap
    .endr
    .option pop
    .size kw_vectors, . - kw_vectors

/* Entered by core 0 from whatever ran before (interrupts masked, machine mode), and by every core of a chip that starts at
 * the image itself. No stack yet, and the registers hold nothing that is used.
 * 앞 단계를 실행한 코어 0이 인터럽트를 마스킹한 머신 모드로 진입한다. 이미지 자체에서 시작하는 칩은 모든 코어가 진입한다. 아직
 * 스택은 없고 레지스터의 기존 값은 쓰지 않는다. */
    .section .text.kw_reset, "ax", @progbits
    .balign 4                          # boot contract, even with compressed instructions / 압축 명령 사용 시에도 진입 주소는 4바이트 정렬
    .global kw_reset
    .type kw_reset, @function
kw_reset:
    csrci mstatus, 8
    csrw  mie, zero
#if KW_DT_NUM_CPUS > 1
    kw_soc_core_id_asm a0, t0           # a0 = number of this core / a0은 이 코어의 번호다.
    bnez  a0, kw_arch_park
#endif
    la    sp, kw_arch_hstack + KW_CFG_HANDLER_STACK_SIZE    # core 0: top of its handler stack / 코어 0의 핸들러 스택 맨 위
    la    tp, kw_rv_harts               # record 0; cleared with .bss / 레코드 0은 .bss와 함께 지운다.
    la    t0, __kw_data_start
    la    t1, __kw_data_end
    la    t2, __kw_data_load
1:  bgeu  t0, t1, 2f
    lw    t3, 0(t2)
    sw    t3, 0(t0)
    addi  t0, t0, 4
    addi  t2, t2, 4
    j     1b
2:  la    t0, __kw_bss_start
    la    t1, __kw_bss_end
    call  fill_zero
    la    t0, __kw_shared_start
    la    t1, __kw_shared_end
    call  fill_zero                     # lock words: no other core runs this image yet / 잠금 워드다. 아직 다른 코어는 이 이미지를 실행하지 않는다.
    call  kw_rv_hart_init               # not earlier: the trap entry needs the record / 트랩 진입 코드가 레코드를 쓰므로 더 일찍 하면 안 된다.
#if KW_CFG_BOOT
    call  kw_boot_init                  # information block and request, before anything depends on them / 다른 코드가 의존하기 전에 정보 블록과 요청을 처리한다.
#if KW_CFG_BOOT_REQUIRE_INFO
    bnez  a0, unfit
#endif
#endif
    call  kw_soc_early_init
#if KW_CFG_BOARD_CLOCK_INIT
    call  kw_board_clock_init           # at every start: an earlier stage may have left any clock tree / 이전 단계가 어떤 클록 트리든 남길 수 있으므로 매번 부팅할 때 수행한다.
    bnez  a0, unfit
#endif
    call  main                          # does not return / 반환하지 않는다.
    j     .
#if (KW_CFG_BOOT && KW_CFG_BOOT_REQUIRE_INFO) || KW_CFG_BOARD_CLOCK_INIT
unfit:
    li    a0, 6
    li    a1, 0
    call  kw_fatal_hook
    j     .
#endif
    .size kw_reset, . - kw_reset

    .type fill_zero, @function
fill_zero:                              # [t0, t1) := 0, word aligned / 워드 정렬된 [t0, t1) 구간을 0으로 채운다.
    bgeu  t0, t1, 1f
    sw    zero, 0(t0)
    addi  t0, t0, 4
    j     fill_zero
1:  ret
    .size fill_zero, . - fill_zero

/* Traps of the calling hart go to this image from here on. Changes t0 only. Boot, every core: sp and tp are valid.
 * 이제 호출한 하트의 트랩은 이 이미지로 들어간다. t0만 바꾼다. 모든 코어에서 부팅 중 sp와 tp가 유효할 때 호출한다. */
    .global kw_rv_hart_init
    .type kw_rv_hart_init, @function
kw_rv_hart_init:
    la    t0, kw_rv_trap_table
    csrw  mtvec, t0                     # mode 0: every trap to the base. A core that can only index ignores the mode / 모드 0이면 모든 트랩이 기준 주소로 간다. 인덱스만 쓸 수 있는 코어는 모드를 무시한다.
#if KW_CFG_RISCV_SMRNMI
    csrsi 0x744, 8                      # mnstatus.NMIE: 0 after a reset, and until then no interrupt is taken / mnstatus.NMIE는 리셋 뒤 0이다. 이 비트를 켜기 전에는 인터럽트를 받지 않는다.
#endif
#if KW_CFG_RISCV_SMDBLTRP
    li    t0, 0x400
    csrc  0x310, t0                     # mstatush.MDT: 1 after a reset, and until then mstatus.MIE cannot be set / mstatush.MDT는 리셋 뒤 1이다. 이 비트를 지우기 전에는 mstatus.MIE를 켤 수 없다.
#endif
    ret
    .size kw_rv_hart_init, . - kw_rv_hart_init

#if KW_DT_NUM_CPUS > 1
/* a0 = number of the core, 1 or above. Waits at the gate of this core in the shared block (kw/boot_share.h) until core 0
 * releases it. Registers only: this image may have no stack for the core. A core with a number that the image is not
 * built for (KW_CFG_NUM_CORES or above) waits here for ever, because nobody opens its gate; the gates belong to all cores
 * of the chip, so its words are nobody else's.
 * a0은 1 이상인 코어 번호다. 코어 0이 풀어 줄 때까지 공유 블록(kw/boot_share.h)에서 이 코어의 게이트에 대기한다. 이 이미지에
 * 해당 코어용 스택이 없을 수 있으므로 레지스터만 쓴다. 빌드 대상이 아닌 번호(KW_CFG_NUM_CORES 이상)의 코어는 아무도 게이트를
 * 열지 않아 여기서 계속 기다린다. 칩의 모든 코어에 게이트가 하나씩 있으므로 해당 워드를 다른 용도로 쓰는 곳은 없다. */
    .global kw_arch_park
    .type kw_arch_park, @function
kw_arch_park:
    li    t0, KW_DT_NUM_CPUS
    bgeu  a0, t0, .                     # a core the devicetree does not know has no gate / devicetree에 없는 코어에는 게이트가 없다.
    addi  t0, a0, -1
    li    t1, KW_BOOT_GATE_SIZE
    mul   t0, t0, t1
    li    t1, KW_BOOT_SHARE_BASE + KW_BOOT_GATE_OFFSET
    add   t0, t0, t1                    # &KW_BOOT_SHARE->gate[core - 1] / 게이트 주소는 &KW_BOOT_SHARE->gate[core - 1]이다.
    li    t1, KW_BOOT_STOP
1:  lw    t2, 0(t0)                     # phase 1: see core 0 act in THIS boot / 1단계에서 이번 부팅의 코어 0 동작을 확인한다.
    bne   t2, t1, 1b
    li    t1, KW_BOOT_GO
    li    t3, KW_BOOT_SEEN
2:  sw    t3, 4(t0)                     # phase 2: answer until released / 2단계에서 풀려날 때까지 응답한다.
    lw    t2, 0(t0)
    bne   t2, t1, 2b
    fence r, rw                         # entry was written before GO / GO 전에 entry를 썼다.
    fence.i                             # and so was the code behind it / 그 뒤의 코드도 마찬가지다.
    lw    t2, 8(t0)
    jr    t2                            # entry(core): a0 still holds the core / entry(core)를 호출한다. a0에 코어 번호가 그대로 있다.
    .size kw_arch_park, . - kw_arch_park
#endif

    .weak kw_soc_early_init
    .type kw_soc_early_init, @function
kw_soc_early_init:
    ret
    .size kw_soc_early_init, . - kw_soc_early_init

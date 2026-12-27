/* kw-rom: start code for RV32, machine mode: reset, parking of the secondary harts, traps, jump into an image.
 *
 * DRAFT: written without an assembler, never assembled and never run. Assemble, run and review it before any use;
 * no RISC-V ROM may be frozen before that.
 *
 * Every hart enters rom_reset, the first bytes of the ROM. Only the boot hart writes RAM; the others wait in rom_park
 * with registers only until the firmware releases them through their gate (contract 5.4).
 * kw-rom의 RV32 머신 모드 시작 코드다. 리셋, 보조 hart 대기, 트랩과 이미지로의 분기를 처리한다. 초안(DRAFT)으로 어셈블러 없이
 * 작성해 어셈블하거나 실행한 적이 없다. 사용 전에 어셈블, 실행과 검토를 마쳐야 하며 그전에는 어떤 RISC-V ROM도 확정하면 안
 * 된다. 모든 hart는 ROM 첫 바이트의 rom_reset에 진입한다. 부트 hart만 RAM에 쓰며 나머지는 펌웨어가 각 진입 게이트로 실행을
 * 허용할 때까지 rom_park에서 레지스터만 사용해 기다린다(규약 5.4). */
#include <devicetree_facts.h>
#include <kw_levels.h>                  /* comments: a new file of the SoC builds this again: cmake/kw_dts.cmake
                                         * 주석용이다. SoC에 새 파일이 생기면 다시 빌드한다(cmake/kw_dts.cmake). */
#include <kw_soc_asm.inc>

#if !defined(KW_DT_VECTOR_RELAY) || !defined(KW_DT_NUM_CPUS)
#error "devicetree_facts.h must define KW_DT_VECTOR_RELAY and KW_DT_NUM_CPUS"
#endif
#if KW_DT_VECTOR_RELAY
#error "the relay of traps for a chip whose mtvec is fixed to the ROM is not written"
#endif

            .section .vectors, "ax", @progbits  # rom.ld puts it at the start of the ROM / rom.ld가 ROM 시작 부분에 배치한다
            .global rom_reset
            .global rom_jump
rom_reset:  csrw  mie, zero
            la    t0, rom_trap
            csrw  mtvec, t0                 # direct mode (bits 1:0 = 0); rom_trap is aligned for every BASE rule / 직접 모드(비트 1:0 = 0)다. rom_trap은 모든 BASE 규칙에 맞춰 정렬한다.
            soc_core_id_asm a0, t0         # a0 = number of this hart, 0 = boot hart (mhartid need not be contiguous) / a0은 현재 hart 번호로 0이 부트 hart다. mhartid는 연속된 값이 아니어도 된다.
            soc_ram_guard_asm
            bnez  a0, rom_park
            li    t0, KW_DT_DATA_RAM_BASE
            sw    zero, 0(t0)               # relay word: the ROM takes traps itself (contract 5) / 전달 워드다. ROM이 직접 트랩을 처리한다(규약 5).
            li    sp, KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE
            la    t0, __bss_start
            la    t1, __bss_end
1:          bgeu  t0, t1, 2f
            sw    zero, 0(t0)
            addi  t0, t0, 4
            j     1b
2:          call  rom_main
rom_park:   li    t0, KW_DT_NUM_CPUS
3:          bgeu  a0, t0, 3b
            addi  t1, a0, -1
            li    t0, 12
            mul   t1, t1, t0
            li    t0, KW_DT_DATA_RAM_BASE + 48
            add   t1, t1, t0
            li    t2, 0x53544F50
4:          lw    t0, 0(t1)
            bne   t0, t2, 4b
            li    t2, 0x474F4F4F
            li    t3, 0x5345454E
5:          sw    t3, 4(t1)
            lw    t0, 0(t1)
            bne   t0, t2, 5b
            fence rw, rw
            fence.i                         # this hart must see the code another hart loaded / 이 hart에 다른 hart가 로드한 코드가 보여야 한다
            lw    t0, 8(t1)
            jr    t0                        # a0 = hart number / a0은 hart 번호다
rom_jump:   mv    t0, a0                    # a0 = entry / a0은 진입점이다
            fence rw, rw
            fence.i
            li    a0, KW_DT_DATA_RAM_BASE
            li    a1, 0x4342574B
            jr    t0
rom_trapped: li   sp, KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE   # before the reset code sets it, and on a parked hart, sp is / 리셋 코드가 설정하기 전과 대기 중인 hart에서는 sp가
            j     rom_fault                 # undefined. rom_fault(), which is C, asks for a reset: kw_arch_reset() / 정의되지 않는다. C 함수 rom_fault()가 kw_arch_reset()으로 리셋을 요청한다.
            .balign 256                     # mtvec keeps MODE in bits 1:0; some cores keep BASE to 64 or 256 bytes / mtvec의 비트 1:0은 MODE다. 일부 코어는 BASE를 64 또는 256바이트 경계에 맞춘다.
            .option push
            .option norvc                   # every entry 4 bytes / 항목마다 4바이트다
rom_trap:   .rept 32                        # entry 0 serves direct mode, all of them a core that is always vectored / 직접 모드는 항목 0을 쓰며 항상 벡터 모드인 코어는 모든 항목을 쓴다
            j     rom_trapped
            .endr
            .option pop

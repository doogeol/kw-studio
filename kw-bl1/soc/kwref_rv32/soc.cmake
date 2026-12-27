# Test chip: RV32IMC with the DW MSHC eMMC host. DRAFT: its entry code was never assembled.
# RV32IMC와 DW MSHC eMMC 호스트를 갖춘 테스트 칩이다. 진입 코드를 아직 어셈블한 적 없는 초안이다.
set(KW_SOC_BASE kwref_arm)
set(KW_ARCH riscv)
set(KW_CPU rv32imc_zicsr_zifencei)      # -march of the compiler
                                        # 컴파일러의 -march 옵션

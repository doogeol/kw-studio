# What the chips in the FPGA of Arm's board V2M-MPS2 have in common (soc.dtsi names the documents). A board names one of
# the derived chips, which have a core: mps2_an385, mps2_an386, mps2_an500.
# Arm V2M-MPS2 보드의 FPGA에 구현한 칩들의 공통 사항이다(문서 목록은 soc.dtsi). 보드는 코어가 정해진 파생 칩 mps2_an385,
# mps2_an386, mps2_an500 중 하나를 지정한다.
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP KW_CFG_CPU_HZ=25000000)

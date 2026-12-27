# PLACEHOLDER reference chip with a Cortex-M3: the chip whose ROM code and BL1 start this firmware. There is no part behind it; its
# numbers are those of the data sheet chip-kwref_arm_m3.md, which lies beside the boot contract. Derived from the template: two
# cores and one eMMC host (soc.dtsi).
# Cortex-M3를 쓰는 임시 참조 칩으로 이 칩의 ROM 코드와 BL1이 펌웨어를 시작한다. 실제 부품은 없다. 수치는 부트 규약 옆의 데이터시트
# chip-kwref_arm_m3.md를 따른다. 템플릿에서 파생해 코어 두 개와 eMMC 호스트 하나를 쓴다(soc.dtsi).
set(KW_SOC_BASE kwref_arm)
# The CPU clock after a reset. No loader of this chip changes it, and kw_boot_init() stops when the information block says another.
# 리셋 후의 CPU 클록이다. 이 칩의 로더는 이 값을 바꾸지 않으며 정보 블록에 다른 값이 있으면 kw_boot_init()이 멈춘다.
set(KW_SOC_CONFIG KW_CFG_CPU_HZ=8000000)
# Identity in the header of an image file, boot contract 9.2: the number that ROM code and BL1 of this chip have, too.
# 부트 규약 9.2에 따른 이미지 파일 헤더의 식별자다. 이 칩의 ROM 코드와 BL1도 같은 번호를 쓴다.
set(KW_BOARD_BOOT_CHIP_ID 0x4B03)

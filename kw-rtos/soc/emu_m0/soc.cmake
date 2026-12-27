# The chip that scripts/kwemu simulates (registers: scripts/kwemu/devices.py).
# scripts/kwemu가 시뮬레이션하는 칩이다. 레지스터는 scripts/kwemu/devices.py에 있다.
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK)
# Identity in the header of an image file. PLACEHOLDER, as is the chip: the boot contract gives this number to another chip, kwref_arm of
# the ROM code and the BL1 (here kwref_arm_m0), and an image of this one cannot run on that.
# 이미지 파일 헤더의 식별자다. 칩처럼 이 값도 임시 값이다. 부트 규약상 이 번호는 ROM 코드와 BL1에서 kwref_arm이라 부르는 다른
# 칩(여기서는 kwref_arm_m0)의 번호다. 이 칩용 이미지는 그 칩에서 실행할 수 없다.
set(KW_BOARD_BOOT_CHIP_ID 0x4B01)

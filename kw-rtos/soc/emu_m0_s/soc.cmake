# A derived chip, as an example: emu_m0 with one core and less RAM. Runs on scripts/kwemu.
# 파생 칩 예제다. emu_m0에 코어 하나만 두고 RAM을 줄였다. scripts/kwemu에서 실행한다.
set(KW_SOC_BASE   emu_m0)
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP)
# Identity in the header of an image file. PLACEHOLDER, as for emu_m0.
# 이미지 파일 헤더의 식별자다. emu_m0처럼 임시 값이다.
set(KW_BOARD_BOOT_CHIP_ID 0x4B02)

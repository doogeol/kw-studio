# emu_m3 with 16 cores. Runs on scripts/kwemu.
# 코어가 16개인 emu_m3이다. scripts/kwemu에서 실행한다.
set(KW_SOC_BASE   emu_m3)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
# 이미지 파일 헤더의 임시 식별자다. 0x4B70..0x4B7F는 테스트 전용 번호로 실제 부품에 쓰지 않는다.
set(KW_BOARD_BOOT_CHIP_ID 0x4B7B)

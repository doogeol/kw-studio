# A derived chip, as an example: emu_m0 with Cortex-M0+ cores, which have VTOR and an MPU. Runs on scripts/kwemu.
# 파생 칩 예제다. emu_m0에 VTOR와 MPU가 있는 Cortex-M0+ 코어를 쓴다. scripts/kwemu에서 실행한다.
set(KW_SOC_BASE   emu_m0)
set(KW_SOC_CONFIG KW_CFG_VECTOR_MODE=KW_VECTOR_VTOR)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
# 이미지 파일 헤더의 임시 식별자다. 0x4B70..0x4B7F는 테스트 전용 번호로 실제 부품에 쓰지 않는다.
set(KW_BOARD_BOOT_CHIP_ID 0x4B73)

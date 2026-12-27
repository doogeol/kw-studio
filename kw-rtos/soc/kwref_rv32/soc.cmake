# TEMPORARY template SoC of ref_rv32. There is no chip behind it: every address in this directory is a
# placeholder. RV32IMC has no atomic instructions: software lock.
# ref_rv32의 임시 SoC 템플릿이다. 실제 칩이 없어 이 디렉터리의 모든 주소는 임시 값이다. RV32IMC에는 원자적 명령이 없어 소프트웨어
# 잠금을 쓴다.
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
# 이미지 파일 헤더의 임시 식별자다. 0x4B70..0x4B7F는 테스트 전용 번호로 실제 부품에 쓰지 않는다.
set(KW_BOARD_BOOT_CHIP_ID 0x4B72)

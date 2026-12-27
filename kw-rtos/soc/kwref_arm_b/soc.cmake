# TEMPORARY, an example: a chip derived from the placeholder SoC, with another DMA controller (soc.dtsi).
# 임시 예제다. 가상 SoC에서 파생한 칩으로 다른 DMA 컨트롤러를 쓴다(soc.dtsi).
set(KW_SOC_BASE kwref_arm)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
# 이미지 파일 헤더의 임시 식별자다. 0x4B70..0x4B7F는 테스트 전용 번호로 실제 부품에 쓰지 않는다.
set(KW_BOARD_BOOT_CHIP_ID 0x4B76)

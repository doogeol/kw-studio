# ST STM32F205 (soc.dtsi names the documents). The CPU clock is the one that the board makes: a board with another crystal or
# another PLL setting says so in its board.cmake and in the clock nodes.
# ST STM32F205의 참고 문서는 soc.dtsi에 나와 있다. CPU 클록은 보드에서 생성한다. 크리스털이나 PLL 설정이 다른 보드는 board.cmake와
# 클록 노드에 그 값을 명시한다.
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP KW_CFG_CPU_HZ=120000000)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
# 이미지 파일 헤더의 임시 식별자다. 0x4B70..0x4B7F는 테스트 전용 번호로 실제 부품에 쓰지 않는다.
set(KW_BOARD_BOOT_CHIP_ID 0x4B77)

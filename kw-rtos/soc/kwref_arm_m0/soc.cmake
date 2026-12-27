# TEMPORARY: the placeholder SoC as the chip with two Cortex-M0 that the ROM code and the BL1 call kwref_arm. Only the identity
# is the same. The chip of those projects has 8 MHz after a reset (here KW_CFG_CPU_HZ is 100 MHz), and its eMMC host, SPI controller,
# UART and core number are at other addresses. So the ROM code accepts an image of this chip, and the image cannot run there.
# 임시 SoC를 ROM 코드와 BL1이 kwref_arm이라 부르는 듀얼 Cortex-M0 칩으로 설정했다. 식별자만 같다. 두 프로젝트의 칩은 리셋 후 8
# MHz로 동작하지만 여기서는 KW_CFG_CPU_HZ가 100 MHz다. eMMC 호스트, SPI 컨트롤러, UART와 코어 번호의 주소도 다르다. 따라서 ROM
# 코드는 이 칩용 이미지를 받아들이지만 그곳에서 실행할 수는 없다.
set(KW_SOC_BASE kwref_arm)
# Identity in the header of an image file, boot contract 9.2. emu_m0, the chip of the simulator, has the same number: the board
# ids tell their images apart.
# 부트 규약 9.2에 따른 이미지 파일 헤더의 식별자다. 시뮬레이터 칩 emu_m0과 번호가 같아 보드 ID로 이미지를 구별한다.
set(KW_BOARD_BOOT_CHIP_ID 0x4B01)

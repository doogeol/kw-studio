# The driver of the DMA-250 and its class in a firmware of every board: compiled for its CPU, linked, linted and measured.
# Nobody runs it: no simulator has the controller, and its place on the bus is made up.
# 모든 보드의 펌웨어에 DMA-250 드라이버와 클래스를 넣고 보드 CPU용으로 컴파일, 링크, 정적 검사와 측정을 한다. 이 컨트롤러를 갖춘
# 시뮬레이터가 없고 버스 위치도 임의로 정했으므로 실행하지 않는다.
kw_add_image(dma250 COMPONENTS kernel work arch arch_kernel arch_common soc boot libc crc SOURCES main.c
  DT_OVERLAYS ${CMAKE_CURRENT_LIST_DIR}/dma250.overlay.dts)
kw_add_image(dma250_all COMPONENTS kernel work arch arch_kernel arch_common soc boot libc crc SOURCES main.c
  DT_OVERLAYS ${CMAKE_CURRENT_LIST_DIR}/dma250.overlay.dts CONFIG KW_CFG_DMA_CYCLIC=1 KW_CFG_DRIVER_DEBUG=1 KW_CFG_DMA_CHANNELS=32)

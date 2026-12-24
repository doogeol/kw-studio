# The driver of the DMA-250 and its class in a firmware of every board: compiled for its CPU, linked, linted and measured.
# Nobody runs it: no simulator has the controller, and its place on the bus is made up.
kw_add_image(dma250 COMPONENTS kernel work arch arch_kernel arch_common soc boot libc crc SOURCES main.c
  DT_OVERLAYS ${CMAKE_CURRENT_LIST_DIR}/dma250.overlay.dts)
kw_add_image(dma250_all COMPONENTS kernel work arch arch_kernel arch_common soc boot libc crc SOURCES main.c
  DT_OVERLAYS ${CMAKE_CURRENT_LIST_DIR}/dma250.overlay.dts CONFIG KW_CFG_DMA_CYCLIC=1 KW_CFG_DRIVER_DEBUG=1 KW_CFG_DMA_CHANNELS=32)

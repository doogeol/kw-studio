# The drivers of all three DMA controllers side by side in a firmware, for each CPU: compiled, linked, linted and measured. Nobody
# runs it here: ../drv runs the PL080, tests/emu/drv the DMA-330, each with its C model.
# CPU마다 펌웨어 하나에 DMA 컨트롤러 3종의 드라이버를 함께 넣고 컴파일, 링크, 정적 검사와 측정을 한다. 여기서는 실행하지 않는다.
# ../drv에서 PL080을, tests/emu/drv에서 DMA-330을 각각 C 모델과 함께 실행한다.
if(NOT KW_BOARD MATCHES "^(emu_m0|emu_m0p|emu_m3|qemu_.*)$")       # one board for each CPU
    # CPU마다 보드 하나
  return()
endif()
set(components kernel work arch arch_kernel arch_common soc boot libc crc)
kw_add_image(dma COMPONENTS ${components} SOURCES main.c DT_OVERLAYS ${CMAKE_CURRENT_LIST_DIR}/dma.overlay.dts)
kw_add_image(dma_options COMPONENTS ${components} SOURCES main.c DT_OVERLAYS ${CMAKE_CURRENT_LIST_DIR}/dma.overlay.dts
             CONFIG KW_CFG_DMA_CYCLIC=1 KW_CFG_PL080_LLI=4 KW_CFG_DRIVER_DEBUG=1 KW_CFG_DMA_CHANNELS=32)

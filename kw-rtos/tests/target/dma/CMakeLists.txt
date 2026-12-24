# The drivers of all three DMA controllers side by side in a firmware, for each CPU: compiled, linked, linted and measured. Nobody
# runs it here: ../drv runs the PL080, tests/emu/drv the DMA-330, each with its C model.
if(NOT KW_BOARD MATCHES "^(emu_m0|emu_m0p|emu_m3|qemu_.*)$")       # one board for each CPU
  return()
endif()
set(components kernel work arch arch_kernel arch_common soc boot libc crc)
kw_add_image(dma COMPONENTS ${components} SOURCES main.c DT_OVERLAYS ${CMAKE_CURRENT_LIST_DIR}/dma.overlay.dts)
kw_add_image(dma_options COMPONENTS ${components} SOURCES main.c DT_OVERLAYS ${CMAKE_CURRENT_LIST_DIR}/dma.overlay.dts
             CONFIG KW_CFG_DMA_CYCLIC=1 KW_CFG_PL080_LLI=4 KW_CFG_DRIVER_DEBUG=1 KW_CFG_DMA_CHANNELS=32)

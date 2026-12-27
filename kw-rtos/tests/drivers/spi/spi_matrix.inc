# For spi.cmake here and flash.cmake: include(<directory of tests/drivers/spi>/spi_matrix.inc).
# 여기 있는 spi.cmake와 flash.cmake에서 include(<tests/drivers/spi 디렉터리>/spi_matrix.inc)로 포함한다.
#
# kw_spi_world(<prefix> <dma> [<n>...]): what a test needs so that the controllers spi<n> are an xqspi, all others an xspi, and dma
# (NONE, 80: PL080, 250: DMA-250, 330: DMA-330) moves their data. Sets <prefix>_dts (overlays, the first ones of the list),
# <prefix>_src (sources) and <prefix>_def (for DEFINES).
# kw_spi_world(<prefix> <dma> [<n>...])는 spi<n>에는 xqspi를, 나머지에는 xspi를 쓰고 dma(NONE, 80은 PL080, 250은 DMA-250, 330은
# DMA-330)로 데이터를 옮기는 테스트를 준비한다. <prefix>_dts(목록 앞에 올 오버레이), <prefix>_src(소스), <prefix>_def(DEFINES용)를
# 설정한다.
set(KW_SPI_DIR ${CMAKE_CURRENT_LIST_DIR})
function(kw_spi_world prefix dma)
  set(models ${KW_ROOT}/tests/models)
  set(dts ${KW_SPI_DIR}/spi.overlay.dts)
  set(src ${KW_SPI_DIR}/spi_world.c ${models}/xspi_model.c ${models}/xqspi_model.c ${models}/kw_regfile.c)
  set(mask 0)
  foreach(n ${ARGN})
    math(EXPR mask "${mask} | (1 << ${n})")
    list(APPEND dts ${KW_SPI_DIR}/spi_q${n}.overlay.dts)
  endforeach()
  set(def SPI_WORLD_Q=${mask}u)
  if(dma STREQUAL "80")
    list(APPEND dts ${KW_SPI_DIR}/spi_dma.overlay.dts)
    list(APPEND src ${models}/pl080_model.c)
  elseif(dma STREQUAL "250")
    list(APPEND dts ${KW_SPI_DIR}/spi_dma250.overlay.dts)
    list(APPEND src ${models}/dma250_model.c)
  elseif(dma STREQUAL "330")
    list(APPEND dts ${KW_SPI_DIR}/spi_pl330.overlay.dts)
    list(APPEND src ${models}/pl330_model.c)
  elseif(NOT dma STREQUAL "NONE")
    message(FATAL_ERROR "kw_spi_world: dma '${dma}' is not NONE, 80, 250 or 330")
  endif()
  if(NOT dma STREQUAL "NONE")
    list(APPEND def SPI_WORLD_DMA=${dma})
  endif()
  foreach(part dts src def)
    set(${prefix}_${part} ${${part}} PARENT_SCOPE)
  endforeach()
endfunction()

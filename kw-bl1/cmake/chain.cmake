# Chips and boards form chains: a derived one is a directory that includes its base and holds only what differs.
#
#   kw_config(<out> <chip> <board>)
#
# resolves both chains and sets in the caller's scope
#   <out>_INCLUDES    include path, derived directory before its base: <chip.h>, <board.h>, <hooks.h> find the
#                     most derived file, also from the sources of the base
#   <out>_SOURCES     the C sources of every level (the linker drops a function whose hook was re-pointed)
#   <out>_ARCH, <out>_CPU, <out>_EMMC_HOST    from the chip.cmake files; a derived value replaces that of the base
#   <out>_DRIVERS     the sources under src/ that drive the controllers of the chip: eMMC host, SPI, UART
#   <out>_CHIPS       names of the chip levels, derived first
#
# chips/<name>/chip.cmake sets KW_CHIP_BASE (derived chips only), KW_ARCH, KW_CPU, KW_EMMC_HOST, KW_SPI, KW_UART,
# KW_CHIP_SOURCES. KW_SPI and KW_UART name a driver of the project, src/<name>_spi.c and src/<name>_uart.c, or are "chip":
# then a source of the chip defines the functions of src/bl1.h, and no driver of the project is compiled beside it.
# boards/<name>/board.cmake is needed only to set KW_BOARD_BASE or KW_BOARD_SOURCES.
# A chip or board has one base, a chain at most three levels. An unknown name or a cycle stops the configuration.

if(NOT DEFINED KW_CHAIN_ROOT)
  get_filename_component(KW_CHAIN_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)     # where chips/ and boards/ are
endif()

# _kw_chain(<out> chip|board <name>): the levels, derived first.
function(_kw_chain out kind name)
  string(TOUPPER ${kind} KIND)
  set(levels "")
  while(NOT name STREQUAL "")
    if(NOT name MATCHES "^[a-z0-9_]+$" OR NOT EXISTS "${KW_CHAIN_ROOT}/${kind}s/${name}/${kind}.h")
      message(FATAL_ERROR "unknown ${kind} \"${name}\": there is no ${kind}s/${name}/${kind}.h")
    endif()
    if(name IN_LIST levels)
      message(FATAL_ERROR "${kind} \"${name}\" is derived from itself: ${levels} ${name}")
    endif()
    list(APPEND levels ${name})
    list(LENGTH levels n)
    if(n GREATER 3)
      message(FATAL_ERROR "the chain of a ${kind} has at most three levels: ${levels}")
    endif()
    set(KW_${KIND}_BASE "")
    include("${KW_CHAIN_ROOT}/${kind}s/${name}/${kind}.cmake" OPTIONAL)
    set(name "${KW_${KIND}_BASE}")
  endwhile()
  set(${out} "${levels}" PARENT_SCOPE)
endfunction()

function(kw_config out chip board)
  set(KW_ARCH "")
  set(KW_CPU "")
  set(KW_EMMC_HOST "")
  set(KW_SPI "")
  set(KW_UART "")
  set(includes "")
  set(sources "")
  foreach(kind board chip)
    string(TOUPPER ${kind} KIND)
    _kw_chain(levels ${kind} "${${kind}}")
    foreach(name IN LISTS levels)
      list(APPEND includes "${KW_CHAIN_ROOT}/${kind}s/${name}")
    endforeach()
    set(base_first ${levels})
    list(REVERSE base_first)
    foreach(name IN LISTS base_first)
      set(KW_${KIND}_SOURCES "")
      include("${KW_CHAIN_ROOT}/${kind}s/${name}/${kind}.cmake" OPTIONAL)
      foreach(s IN LISTS KW_${KIND}_SOURCES)
        list(APPEND sources "${KW_CHAIN_ROOT}/${kind}s/${name}/${s}")
      endforeach()
    endforeach()
  endforeach()
  foreach(v KW_ARCH KW_CPU KW_EMMC_HOST KW_SPI KW_UART)
    if("${${v}}" STREQUAL "")
      message(FATAL_ERROR "chip \"${chip}\": no chip.cmake of its chain sets ${v}")
    endif()
  endforeach()
  if(NOT KW_EMMC_HOST MATCHES "^(dw|sdhci)$")
    message(FATAL_ERROR "chip \"${chip}\": KW_EMMC_HOST is dw or sdhci, not \"${KW_EMMC_HOST}\"")
  endif()
  set(drivers "${KW_CHAIN_ROOT}/src/emmc_${KW_EMMC_HOST}.c")
  foreach(kind spi uart)
    string(TOUPPER ${kind} KIND)
    set(driver "${KW_CHAIN_ROOT}/src/${KW_${KIND}}_${kind}.c")
    if(EXISTS "${driver}")
      list(APPEND drivers "${driver}")
    elseif(NOT KW_${KIND} STREQUAL "chip")
      message(FATAL_ERROR "chip \"${chip}\": KW_${KIND} \"${KW_${KIND}}\" is neither \"chip\" nor the name of src/<name>_${kind}.c")
    endif()
  endforeach()
  set(${out}_INCLUDES "${includes}" PARENT_SCOPE)
  set(${out}_SOURCES "${sources}" PARENT_SCOPE)
  set(${out}_DRIVERS "${drivers}" PARENT_SCOPE)
  set(${out}_ARCH "${KW_ARCH}" PARENT_SCOPE)
  set(${out}_CPU "${KW_CPU}" PARENT_SCOPE)
  set(${out}_EMMC_HOST "${KW_EMMC_HOST}" PARENT_SCOPE)
  set(${out}_CHIPS "${levels}" PARENT_SCOPE)      # the chip chain is the last one of the loop
endfunction()

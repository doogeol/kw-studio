# The devicetree of every board, checked without building the board. Label tool, as the other tests of scripts/.
#
#   dt.check.<board>             the generator accepts the board
#   dt.compile.<board>.<image>   what it writes compiles without a warning, for the CPU kinds of the board and for the host
#   dt.derived                   derived chips and boards, and a root outside the tree
#
# <image>: "firmware" (every driver built in) or "modules" (the drivers of KW_DT_LOADABLE are loadable; no built-in driver
# of a board needs one of them).
set(KW_DT_LOADABLE xpmic,xspmi,xtimer,xwdt)
set(kw_dt_run ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/dt_run.py)
find_program(KW_DT_CC_arm-none-eabi arm-none-eabi-gcc)
find_program(KW_DT_CC_riscv NAMES riscv64-unknown-elf-gcc riscv32-unknown-elf-gcc riscv-none-elf-gcc)
mark_as_advanced(KW_DT_CC_arm-none-eabi KW_DT_CC_riscv)

# In a function: the chain and the CPU of the board stay here.
function(kw_dt_tests board)
  unset(KW_SOC)
  kw_read_chain(board BOARD "${board}")
  kw_read_chain(soc SOC "${KW_SOC}")
  kw_chain_file(BOARD board.dts dts)
  _kw_dts_search_path(search)
  set(compilers --cc "host|${CMAKE_C_COMPILER}|")
  foreach(cpu ${KW_CPU_DEFAULT} ${KW_CPU_CHOICES})
    kw_cpu_select(${cpu})
    if(KW_ARCH STREQUAL "sim")
      continue()
    elseif(KW_DT_CC_${KW_TOOLCHAIN})
      list(JOIN KW_CPU_FLAGS " " flags)
      list(APPEND compilers --cc "${cpu}|${KW_DT_CC_${KW_TOOLCHAIN}}|${flags}")
    else()
      message(STATUS "kw-rtos: dt.compile.${board}: no compiler for ${cpu}, only the one of the host")
    endif()
  endforeach()
  set(tests dt.check.${board} dt.compile.${board}.firmware dt.compile.${board}.modules)
  add_test(NAME dt.check.${board} COMMAND ${kw_dt_run} check --dts ${dts} ${search})
  add_test(NAME dt.compile.${board}.firmware COMMAND ${kw_dt_run} compile --dts ${dts} ${search} ${compilers})
  add_test(NAME dt.compile.${board}.modules
           COMMAND ${kw_dt_run} compile --dts ${dts} ${search} --image modules --modules ${KW_DT_LOADABLE} ${compilers})
  set_tests_properties(${tests} PROPERTIES LABELS tool TIMEOUT 300 SKIP_RETURN_CODE 77)
endfunction()

file(GLOB kw_files RELATIVE ${KW_ROOT}/boards CONFIGURE_DEPENDS ${KW_ROOT}/boards/*/board.cmake)
foreach(file ${kw_files})
  get_filename_component(board ${file} DIRECTORY)
  kw_dt_tests(${board})
endforeach()

add_test(NAME dt.derived COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_derived.py)
set_tests_properties(dt.derived PROPERTIES LABELS tool TIMEOUT 300 SKIP_RETURN_CODE 77)
add_test(NAME dt.doc COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_doc.py)
set_tests_properties(dt.doc PROPERTIES LABELS tool TIMEOUT 600 SKIP_RETURN_CODE 77)

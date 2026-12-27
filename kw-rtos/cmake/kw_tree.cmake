# Second half of a build tree, behind kw_pre.cmake and project(): flags, options, the components of this tree and the
# functions that make something of them. Samples and tests are no part of it: an application outside the tree includes this
# file, too (KwRtosConfig.cmake), and gets KW_FIRMWARE_COMPONENTS, kw_component(), kw_add_image() and kw_add_module().
#
# The caller says kw_finish() when every image and module is declared.
foreach(lang C ASM)
  foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_${lang}_FLAGS_${config} "")
  endforeach()
endforeach()
get_property(kw_multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(kw_multi)
  message(FATAL_ERROR "kw-rtos needs a single-configuration generator: Ninja or Unix Makefiles")
endif()

# Flags given by hand. A KW_CFG_ option among them would reach the compiler but not the probe,
# the linker script, cflags.txt, the export step and the module SDK: refused. The other words become
# part of the flags of every set (kw_add_objects), and CMake must not add them a second time.
foreach(lang C ASM)
  if("${CMAKE_${lang}_FLAGS}" MATCHES "KW_CFG_")
    message(FATAL_ERROR "CMAKE_${lang}_FLAGS sets a KW_CFG_ option. Write -DKW_CFG_X=v or "
                        "-D<image>_KW_CFG_X=v instead (cmake -LH lists the options).")
  endif()
endforeach()
if(NOT "${CMAKE_ASM_FLAGS}" STREQUAL "" AND NOT "${CMAKE_ASM_FLAGS}" STREQUAL "${CMAKE_C_FLAGS}")
  message(FATAL_ERROR "CMAKE_ASM_FLAGS is not used: CMAKE_C_FLAGS holds the extra flags for C and assembly")
endif()
separate_arguments(KW_USER_FLAGS NATIVE_COMMAND "${CMAKE_C_FLAGS}")
set(CMAKE_C_FLAGS "")
set(CMAKE_ASM_FLAGS "")

kw_fixed_setting(KW_BOARD)
kw_fixed_setting(KW_CPU)
kw_cpu_check()
list(JOIN KW_BOARD_CHAIN " <- " kw_boards)
list(JOIN KW_SOC_CHAIN " <- " kw_socs)
message(STATUS "kw-rtos: board ${kw_boards}, SoC ${kw_socs}, CPU ${KW_CPU}")

enable_testing()
include(${KW_ROOT}/cmake/subdirs.cmake)
include(${KW_ROOT}/cmake/component.cmake)
include(${KW_ROOT}/cmake/kw_config.cmake)
# Bindings beside dts/bindings: those of the trees outside and, for the host tests, those of the tests.
set(KW_EXTRA_BINDINGS)
if(EXISTS ${KW_ROOT}/tests/port/irqdev/bindings)       # the test device of the conformance images, which every board has
  list(APPEND KW_EXTRA_BINDINGS ${KW_ROOT}/tests/port/irqdev/bindings)
endif()
foreach(kw_dir ${KW_EXTRA_ROOTS})
  file(GLOB kw_files CONFIGURE_DEPENDS ${kw_dir}/dts/bindings)
  list(APPEND KW_EXTRA_BINDINGS ${kw_files})
endforeach()
if(KW_ARCH STREQUAL "sim")
  file(GLOB kw_files CONFIGURE_DEPENDS ${KW_ROOT}/tests/drivers/*/bindings ${KW_ROOT}/tests/subsys/*/bindings)
  list(APPEND KW_EXTRA_BINDINGS ${kw_files})
elseif(KW_RUNNER_RUN MATCHES "^qemu-system-arm ")
  list(APPEND KW_EXTRA_BINDINGS ${KW_ROOT}/tests/target/qemu/bindings)
elseif("emu_m0" IN_LIST KW_SOC_CHAIN)
  file(GLOB kw_files CONFIGURE_DEPENDS ${KW_ROOT}/tests/target/paths/bindings)
  list(APPEND KW_EXTRA_BINDINGS ${kw_files})
endif()
include(${KW_ROOT}/cmake/kw_dts.cmake)
include(${KW_ROOT}/cmake/kw_image.cmake)
kw_chain_watch()                     # a file of a chain that appears, leaves or changes
kw_declare_options()

# Components first, then what is built from them. The binary directories have names of their own: an application may have a
# directory lib/ as well.
add_subdirectory(${KW_ROOT}/arch/${KW_ARCH} kw/arch/${KW_ARCH})
add_subdirectory(${KW_ROOT}/arch/common kw/arch/common)
kw_chain_sources(SOC kw_files)
kw_component(soc SOURCES ${kw_files})
kw_chain_sources(BOARD kw_files)
kw_component(board SOURCES ${kw_files})
foreach(kw_dir lib kernel subsys)
  add_subdirectory(${KW_ROOT}/${kw_dir} kw/${kw_dir})
endforeach()
include(${KW_ROOT}/cmake/littlefs.cmake)

# Every component of this tree: what an application names that does not want to know them one by one. A component whose option
# is off adds nothing, and the linker drops the functions that nobody calls.
get_property(KW_FIRMWARE_COMPONENTS GLOBAL PROPERTY KW_COMPONENTS)

if(KW_ARCH STREQUAL "sim")
  include(${KW_ROOT}/cmake/kw_test.cmake)
else()
  include(${KW_ROOT}/cmake/cross.cmake)
  include(${KW_ROOT}/cmake/module.cmake)
endif()

# Tests on the build machine: the unchanged sources of src/ with -DKW_HOST_TEST against models of the storage devices.
# The top-level file includes this one in a build without cross toolchain.
#
# Four programs from the same files:
#   host_dw, host_sdhci        the options of BL1 are variables (opt/), so one program sweeps them; one per eMMC host
#   host_kwb1, host_kwb1n      the configurations as they are shipped, constants and all
# Each takes the names of tests (T1 .. T14) as arguments; without one it runs all it has.
option(KW_SANITIZE "host tests with address and undefined-behaviour sanitizer" ON)

set(harness main.c bus.c mkimg.c model_emmc.c model_nor.c model_uart.c model_wdt.c test_image.c test_trial.c
    test_powercut.c test_nor.c test_info.c test_return.c)

function(kw_host_test name chip board)
  kw_config(H ${chip} ${board})
  string(TOUPPER ${H_EMMC_HOST} host)
  add_executable(${name} ${harness} model_${H_EMMC_HOST}.c ${KW_BL1_COMMON} ${H_DRIVERS} ${H_SOURCES})
  # opt/ comes first: its chip.h, board.h and hooks.h include the real ones by #include_next.
  target_include_directories(${name} PRIVATE opt ${H_INCLUDES} ${KW_BL1_DIR}/src .)
  target_compile_definitions(${name} PRIVATE KW_HOST_TEST _DEFAULT_SOURCE _DARWIN_C_SOURCE
    KW_EMMC_HOST_${host}=1)
  target_compile_options(${name} PRIVATE -std=c11 -O1 -g ${KW_WARNINGS})
  if(KW_SANITIZE)
    target_compile_options(${name} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    target_link_options(${name} PRIVATE -fsanitize=address,undefined)
  endif()
  add_dependencies(${name} check_names)
  add_test(NAME host.${name} COMMAND ${name})
  set_tests_properties(host.${name} PROPERTIES TIMEOUT 300)
endfunction()

kw_host_test(host_dw kwc1 kwb1)
kw_host_test(host_sdhci kwc1s kwb1)
foreach(t host_dw host_sdhci)
  target_sources(${t} PRIVATE test_emmc.c test_stream.c)
endforeach()
kw_host_test(host_kwb1 kwc1 kwb1)
kw_host_test(host_kwb1n kwc1s kwb1n)
foreach(t host_kwb1 host_kwb1n)
  target_compile_definitions(${t} PRIVATE T_SHIPPED)
endforeach()

# Tests on the build machine: the unchanged sources of BL1 with -DKW_HOST_TEST against models of the storage devices.
# The top-level file includes this one in a build without cross toolchain.
#
# Four programs from the same files:
#   host_dw, host_sdhci            the options of BL1 and the media of the board are variables (harness/env/), so one program
#                                  sweeps them; one per eMMC host
#   host_ref_m0, host_ref_m0_s_n   the configurations as they are shipped, constants and all
# Each takes the names of tests (T1 .. T16) as arguments; without one it runs all it has.
option(KW_SANITIZE "host tests with address and undefined-behaviour sanitizer" ON)

set(harness harness/main.c harness/bus.c harness/mkimg.c models/model_emmc.c models/model_dw.c models/model_sdhci.c
    models/model_nor.c models/model_uart.c models/model_wdt.c subsys/test_image.c subsys/test_trial.c subsys/test_powercut.c
    subsys/test_info.c subsys/test_return.c drivers/test_nor.c)

# kw_host_test(<name> <board> [<overlay>...])
function(kw_host_test name board)
  kw_chain(H ${board})
  set(gen ${CMAKE_CURRENT_BINARY_DIR}/gen_${name})
  kw_dts(H ${gen} OVERLAYS ${ARGN})
  kw_sources(H ${gen})
  add_executable(${name} ${harness} ${H_ALL_SOURCES})
  # harness/env comes first: its headers include the real ones by #include_next.
  target_include_directories(${name} PRIVATE harness/env ${gen} ${H_INCLUDES} harness)
  target_compile_definitions(${name} PRIVATE KW_HOST_TEST _DEFAULT_SOURCE _DARWIN_C_SOURCE ${H_CONFIG})
  target_compile_options(${name} PRIVATE -std=c11 -O1 -g ${KW_WARNINGS})
  if(KW_SANITIZE)
    target_compile_options(${name} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    target_link_options(${name} PRIVATE -fsanitize=address,undefined)
  endif()
  add_dependencies(${name} check_names)
  add_test(NAME host.${name} COMMAND ${name} --cases ${cases}/${name}.tsv)
  set_tests_properties(host.${name} PROPERTIES TIMEOUT 900 FIXTURES_SETUP host_cases)
endfunction()

set(cases ${CMAKE_CURRENT_BINARY_DIR}/cases)    # the names of the cases that ran, a file per program
file(MAKE_DIRECTORY ${cases})

set(dts ${CMAKE_CURRENT_SOURCE_DIR}/harness/dts)
kw_host_test(host_dw ref_m0 ${dts}/all.overlay ${dts}/emmc_dw.overlay)
kw_host_test(host_sdhci ref_m0_s ${dts}/all.overlay ${dts}/emmc_sdhci.overlay)
foreach(t host_dw host_sdhci)
  target_sources(${t} PRIVATE drivers/test_emmc.c subsys/test_stream.c subsys/test_guard.c)
endforeach()
kw_host_test(host_ref_m0 ref_m0)
kw_host_test(host_ref_m0_s_n ref_m0_s_n)
foreach(t host_ref_m0 host_ref_m0_s_n)
  target_compile_definitions(${t} PRIVATE T_SHIPPED)
endforeach()

# No test case gets lost: the programs above run first and say what they ran.
add_test(NAME tools.inventory COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_inventory.py ${CMAKE_CTEST_COMMAND}
  ${CMAKE_BINARY_DIR} host ${cases}/host_dw.tsv ${cases}/host_sdhci.tsv ${cases}/host_ref_m0.tsv ${cases}/host_ref_m0_s_n.tsv)
set_tests_properties(tools.inventory PROPERTIES TIMEOUT 900 FIXTURES_REQUIRED host_cases)

# The guards of the storage code, each one taken out in turn: tools/test_guard_mutants.py. The file tells it how host_dw is built.
set(sysroot "")
if(CMAKE_OSX_SYSROOT)
  set(sysroot "compile=-isysroot\ncompile=${CMAKE_OSX_SYSROOT}\nlink=-isysroot\nlink=${CMAKE_OSX_SYSROOT}\n")
endif()
file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/guard_mutants.txt CONTENT "cc=${CMAKE_C_COMPILER}
${sysroot}compile=$<JOIN:$<TARGET_PROPERTY:host_dw,COMPILE_OPTIONS>,
compile=>
compile=-D$<JOIN:$<TARGET_PROPERTY:host_dw,COMPILE_DEFINITIONS>,
compile=-D>
compile=-I$<JOIN:$<TARGET_PROPERTY:host_dw,INCLUDE_DIRECTORIES>,
compile=-I>
link=$<JOIN:$<TARGET_PROPERTY:host_dw,LINK_OPTIONS>,
link=>
object=$<JOIN:$<TARGET_OBJECTS:host_dw>,
object=>
")
add_test(NAME tools.guard_mutants COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_guard_mutants.py
  ${CMAKE_CURRENT_BINARY_DIR}/guard_mutants.txt)
set_tests_properties(tools.guard_mutants PROPERTIES TIMEOUT 3000)

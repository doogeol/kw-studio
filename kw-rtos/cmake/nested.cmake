# Targets of the host tree that build the trees of the boards, all of them through scripts/kwbuild.py. Those trees
# are <root>/build/<board>, <root>/build/<board>-make with Unix Makefiles: the same that the presets use, and one
# host tree shares them with every other.
#
# How many jobs a board gets: environment variable CMAKE_BUILD_PARALLEL_LEVEL, else one per CPU. A -j of this
# tree does not reach them.
set(KW_CROSS_BOARD ref_m3 CACHE STRING "Board that the targets arm, modules, test-modules-unicorn and export-report build")
# The name is also that of a directory that kwbuild.py may clear: a path here could point anywhere.
kw_find_dir(board "${KW_CROSS_BOARD}" kw_dir KW_CROSS_BOARD)
set(KW_CROSS_COMPILE "" CACHE STRING
    "Prefix of the cross tools for KW_CROSS_BOARD (empty: the board's default)")

set(kwbuild ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwbuild.py --generator ${CMAKE_GENERATOR}
            -D KW_PYTHON=${KW_PYTHON} -D CMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM})
foreach(kw_dir ${KW_EXTRA_ROOTS})
  list(APPEND kwbuild --root ${kw_dir})
endforeach()
set(cross ${kwbuild} --boards ${KW_CROSS_BOARD})
if(KW_CROSS_COMPILE)
  list(APPEND cross -D KW_CROSS_COMPILE=${KW_CROSS_COMPILE})
endif()
kw_boards_of_soc(emu_m0 kw_boards)                     # every board that runs on scripts/kwemu
list(JOIN kw_boards "," kw_boards)
set(emu ${kwbuild} --boards ${kw_boards} --keep-going)
# The boards that run on QEMU. QEMU is optional: without it check-all leaves them out.
kw_boards_of_soc(mps2 kw_boards)
kw_boards_of_soc(stm32f205 kw_i)
list(APPEND kw_boards ${kw_i})
list(JOIN kw_boards "," kw_boards)
set(qemu ${kwbuild} --boards ${kw_boards} --keep-going --target check-qemu)
set(qemu_of_all)
find_program(KW_QEMU_ARM qemu-system-arm)
mark_as_advanced(KW_QEMU_ARM)
if(KW_QEMU_ARM)
  set(qemu_of_all COMMAND ${qemu})
else()
  message(STATUS "kw-rtos: no qemu-system-arm: check-all leaves out the tests of the boards ${kw_boards}")
endif()
set(all ${kwbuild} --boards all --keep-going)
set(sizes ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py report)
set(ctest ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} --no-tests=error --output-on-failure)

# One board.
add_custom_target(arm     COMMAND ${cross} --target all --target size-report USES_TERMINAL VERBATIM)
add_custom_target(modules COMMAND ${cross} --target modules USES_TERMINAL VERBATIM)
add_custom_target(test-modules-unicorn COMMAND ${cross} --target test-modules-unicorn USES_TERMINAL VERBATIM)
add_custom_target(export-report COMMAND ${cross} --target export-report USES_TERMINAL VERBATIM)

# The cost of the most frequent calls on the boards that have budgets for it (tests/emu/paths/budgets.tsv).
set(kw_lines)
set(kw_budgets ${KW_ROOT}/tests/emu/paths/budgets.tsv)
if(EXISTS ${kw_budgets})                               # a copy of the tree may lack the tests on the simulator
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${kw_budgets})
  file(STRINGS ${kw_budgets} kw_lines REGEX "^[^#\t]+\t")
  list(TRANSFORM kw_lines REPLACE "\t.*$" "")
  list(REMOVE_DUPLICATES kw_lines)
  list(JOIN kw_lines "," kw_boards)
  set(paths ${kwbuild} --boards ${kw_boards} --target path-report)
  add_custom_target(path-report COMMAND ${paths} USES_TERMINAL VERBATIM)
endif()

# Every board.
add_custom_target(boards  COMMAND ${all} USES_TERMINAL VERBATIM)
add_custom_target(size-report
  COMMAND ${all}
  COMMAND ${sizes} ${KW_ROOT}/build/summary.json
  USES_TERMINAL VERBATIM)
add_custom_target(check-emu                            # the simulator itself first, then the test firmware on it
  COMMAND ${ctest} -L "^emu(-self)?$"
  COMMAND ${emu} --target check-emu
  USES_TERMINAL VERBATIM)
add_custom_target(test-modules COMMAND ${emu} --target test-modules USES_TERMINAL VERBATIM)     # samples/modules in their firmware
set(qemu_here)                                         # the cases of tests/emu/v7m on it
if(KW_QEMU_ARM)
  set(qemu_here COMMAND ${ctest} -L "^qemu$")
endif()
add_custom_target(check-qemu ${qemu_here} COMMAND ${qemu} USES_TERMINAL VERBATIM)      # Cortex-M3, M4F and M7F code

# The generated documents, which are committed. exports.md: what a module may call in a firmware with everything (modhost).
# drivers.md: what each driver takes, from the images in which nothing of it is left out by the linker.
set(kw_suffix)
if(CMAKE_GENERATOR STREQUAL "Unix Makefiles")
  set(kw_suffix -make)
endif()
set(kw_dir ${KW_ROOT}/build/${KW_CROSS_BOARD}${kw_suffix}/images/modhost)
set(kw_columns)
foreach(kw_board emu_m0 emu_m3)
  string(REGEX REPLACE "^emu_m([03])$" "Cortex-M\\1" kw_cpu ${kw_board})
  set(kw_i ${KW_ROOT}/build/${kw_board}${kw_suffix}/images)
  list(APPEND kw_columns --column ${kw_cpu} ${kw_i}/classes/size.json ${kw_i}/dma/size.json ${kw_i}/emmc_sdhci_1/size.json
       --column "${kw_cpu}, options on" ${kw_i}/classes_options/size.json ${kw_i}/dma_options/size.json)
endforeach()
add_custom_target(doc-sizes
  COMMAND ${all}
  COMMAND ${sizes} --md --skip kern_ --skip doc_ -o ${KW_ROOT}/doc/SIZES.md ${KW_ROOT}/build/summary.json
  COMMAND ${cross} --target modhost --target modhost.bare.elf
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py exports ${kw_dir}/modhost.elf --exports ${kw_dir}/exports.json
          --without ${kw_dir}/modhost.bare.elf --md -o ${KW_ROOT}/doc/generated/exports.md
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py drivers --root ${KW_ROOT} --md
          -o ${KW_ROOT}/doc/generated/drivers.md ${kw_columns}
  USES_TERMINAL VERBATIM)
if(kw_lines)
  list(TRANSFORM kw_lines REPLACE "^(.+)$" "${KW_ROOT}/build/\\1${kw_suffix}/paths.json" OUTPUT_VARIABLE kw_files)
  add_custom_target(doc-paths
    COMMAND ${paths}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/paths/test_paths.py --doc ${KW_ROOT}/doc/generated/paths.md ${kw_files}
    USES_TERMINAL VERBATIM)
endif()
add_custom_target(doc-options
  COMMAND ${KW_CONF} doc --header ${KW_OPTION_TABLE} -o ${KW_ROOT}/doc/OPTIONS.md
  VERBATIM)

# check-all: one step after another, stops at the first that fails. The tests are built before the first step:
# nothing here builds in this tree while its own build tool runs. Behind the run over all boards come the checks of the
# committed tables: doc/SIZES.md against the summary.json that it leaves, doc/generated/exports.md against the image modhost.
add_custom_target(check-all
  COMMAND ${ctest}
  COMMAND ${emu} --target check-emu --target test-modules
  ${qemu_of_all}
  COMMAND ${all}
  COMMAND ${sizes} ${KW_ROOT}/build/summary.json
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py compare ${KW_ROOT}/doc/SIZES.md ${KW_ROOT}/build/summary.json
  COMMAND ${cross} --target modhost --target modhost.bare.elf
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py exports ${kw_dir}/modhost.elf --exports ${kw_dir}/exports.json
          --without ${kw_dir}/modhost.bare.elf --md --compare ${KW_ROOT}/doc/generated/exports.md
  USES_TERMINAL VERBATIM)
get_property(kw_tests GLOBAL PROPERTY KW_HOST_TESTS)
get_property(kw_more GLOBAL PROPERTY KW_BACKEND_TESTS)
get_property(kw_docs GLOBAL PROPERTY KW_DOC_TARGETS)   # the examples of the documentation: tests with the label doc
add_dependencies(check-all ${kw_tests} ${kw_more} ${kw_docs})

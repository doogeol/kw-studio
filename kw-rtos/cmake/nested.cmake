# Targets of the host tree that build the trees of the boards, all of them through scripts/kwbuild.py. Those trees
# are <root>/build/<board>, <root>/build/<board>-make with Unix Makefiles: the same that the presets use, and one
# host tree shares them with every other.
# scripts/kwbuild.py로 보드 트리를 빌드하는 호스트 트리의 타깃이다. 경로는 <root>/build/<board>, Unix Makefiles에서는
# <root>/build/<board>-make다. 프리셋과 같은 경로이며 모든 호스트 트리가 공유한다.
#
# How many jobs a board gets: environment variable CMAKE_BUILD_PARALLEL_LEVEL, else one per CPU. A -j of this
# tree does not reach them.
# 보드당 작업 수는 환경 변수 CMAKE_BUILD_PARALLEL_LEVEL로 정하고 없으면 CPU당 하나다. 이 트리의 -j는 전달되지 않는다.
set(KW_CROSS_BOARD ref_m3 CACHE STRING "Board that the targets arm, modules, test-modules-unicorn and export-report build")
# The name is also that of a directory that kwbuild.py may clear: a path here could point anywhere.
# kwbuild.py가 비울 수 있는 디렉터리 이름이기도 하다. 여기에 경로를 쓰면 어디든 가리킬 수 있다.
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
kw_boards_of_soc(emu_m0 kw_boards "^kwemu$")           # every board that runs on scripts/kwemu
                                                       # scripts/kwemu에서 실행하는 모든 보드
list(JOIN kw_boards "," kw_boards)
set(emu ${kwbuild} --boards ${kw_boards} --keep-going)
# The boards that run on QEMU. QEMU is optional: without it check-all leaves them out.
# QEMU에서 실행하는 보드다. QEMU는 선택 사항이라 없으면 check-all에서 제외한다.
kw_boards_of_soc(mps2 kw_boards)
kw_boards_of_soc(stm32f205 kw_i)
list(APPEND kw_boards ${kw_i})
kw_boards_of_soc(emu_m0 kw_i "run_qemu_smp[.]py")      # needs the machine of third_party/qemu-kw-emu-m3, else its tests are skipped
                                                       # third_party/qemu-kw-emu-m3의 머신이 필요하며 없으면 테스트를 건너뛴다.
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
# 보드 하나
add_custom_target(arm     COMMAND ${cross} --target all --target size-report USES_TERMINAL VERBATIM)
add_custom_target(modules COMMAND ${cross} --target modules USES_TERMINAL VERBATIM)
add_custom_target(test-modules-unicorn COMMAND ${cross} --target test-modules-unicorn USES_TERMINAL VERBATIM)
add_custom_target(export-report COMMAND ${cross} --target export-report USES_TERMINAL VERBATIM)

# The cost of the most frequent calls on the boards that have budgets for it (tests/emu/paths/budgets.tsv).
# 비용 한도가 있는 보드에서 가장 자주 쓰는 호출의 비용(tests/emu/paths/budgets.tsv)
set(kw_lines)
set(kw_budgets ${KW_ROOT}/tests/emu/paths/budgets.tsv)
if(EXISTS ${kw_budgets})                               # a copy of the tree may lack the tests on the simulator
                                                       # 트리 사본에는 시뮬레이터용 테스트가 없을 수 있다.
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${kw_budgets})
  file(STRINGS ${kw_budgets} kw_lines REGEX "^[^#\t]+\t")
  list(TRANSFORM kw_lines REPLACE "\t.*$" "")
  list(REMOVE_DUPLICATES kw_lines)
  list(JOIN kw_lines "," kw_boards)
  set(paths ${kwbuild} --boards ${kw_boards} --target path-report)
  add_custom_target(path-report COMMAND ${paths} USES_TERMINAL VERBATIM)
endif()

# Every board.
# 모든 보드
add_custom_target(boards  COMMAND ${all} USES_TERMINAL VERBATIM)
add_custom_target(size-report
  COMMAND ${all}
  COMMAND ${sizes} ${KW_ROOT}/build/summary.json
  USES_TERMINAL VERBATIM)
add_custom_target(check-emu                            # the simulator itself first, then the test firmware on it
                                                       # 시뮬레이터 자체를 먼저 검사한 뒤 그 위에서 테스트 펌웨어를 실행한다.
  COMMAND ${ctest} -L "^emu(-self)?$"
  COMMAND ${emu} --target check-emu
  USES_TERMINAL VERBATIM)
add_custom_target(test-modules COMMAND ${emu} --target test-modules USES_TERMINAL VERBATIM)     # samples/modules in their firmware
    # 해당 펌웨어 안의 samples/modules
set(qemu_here)                                         # the cases of tests/emu/v7m on it
                                                       # 해당 환경에서 실행하는 tests/emu/v7m의 사례
if(KW_QEMU_ARM)
  set(qemu_here COMMAND ${ctest} -L "^qemu$")
endif()
add_custom_target(check-qemu ${qemu_here} COMMAND ${qemu} USES_TERMINAL VERBATIM)      # Cortex-M3, M4F and M7F code
    # Cortex-M3, M4F, M7F 코드

# The generated documents, which are committed. exports.md: what a module may call in a firmware with everything (modhost).
# drivers.md: what each driver takes, from the images in which nothing of it is left out by the linker.
# 생성해 커밋하는 문서다. exports.md에는 모든 기능을 넣은 펌웨어(modhost)에서 모듈이 호출할 수 있는 항목을 담는다. drivers.md에는
# 링커가 드라이버의 어떤 부분도 제거하지 않은 이미지에서 측정한 드라이버별 비용을 담는다.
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
# check-all은 한 단계씩 진행하고 처음 실패하면 멈춘다. 자체 빌드 도구가 실행 중일 때 이 트리에서 다시 빌드하지 않도록 첫 단계 전에
# 테스트를 빌드한다. 모든 보드를 실행한 뒤 커밋된 표를 검사한다. doc/SIZES.md는 실행 결과인 summary.json과,
# doc/generated/exports.md는 modhost 이미지와 비교한다.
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
                                                       # 문서 예제는 doc 레이블이 붙은 테스트다.
add_dependencies(check-all ${kw_tests} ${kw_more} ${kw_docs})

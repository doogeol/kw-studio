# Tests of the programs in scripts/. The checks are tested with planted violations: a check that never fails is no check.
# scripts/의 프로그램을 테스트한다. 위반 사례를 일부러 넣어 검사 기능을 확인한다. 항상 통과하는 검사로는 오류를 잡을 수 없다.

# The programs that people start, and the text of the RISC-V draft, without a compiler: in every build.
# 모든 빌드에서 사용자가 직접 실행하는 프로그램과 RISC-V 초안의 내용을 컴파일러 없이 검사한다.
add_test(NAME tools.programs COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_programs.py")
set_tests_properties(tools.programs PROPERTIES TIMEOUT 3000 ENVIRONMENT "KW_CMAKE=${CMAKE_COMMAND}")

# The devicetree generator, with the preprocessor of this build; the places of the files and the names of the test cases.
# 이 빌드의 전처기로 devicetree 생성기를 테스트하고 파일 위치와 테스트 케이스 이름도 검사한다.
add_test(NAME tools.kwdtgen COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_kwdtgen.py" --cc "${CMAKE_C_COMPILER}")
set(name host)
set(handle_gen "${PROJECT_BINARY_DIR}/tests/gen_rom_dw")
if(CMAKE_TOOLCHAIN_FILE)
    set(handle_gen "${KW_GEN}")
    set(name "${KW_BOARD}")
endif()
add_test(NAME tools.handles COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_handles.py"
    --cc "${CMAKE_C_COMPILER}" --gen "${handle_gen}")
add_test(NAME tools.tree COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_tree.py" --build "${PROJECT_BINARY_DIR}"
    --name "${name}" --ctest "${CMAKE_CTEST_COMMAND}")

# The checks of machine code need the cross compiler and a finished ROM: in the builds of a ROM.
# 기계어 검사에는 크로스 컴파일러와 완성된 ROM이 필요하므로 ROM 빌드에서 실행한다.
if(CMAKE_TOOLCHAIN_FILE AND KW_ARCH STREQUAL "arm")
    add_test(NAME tools.build_checks
        COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_build_checks.py" --build "${PROJECT_BINARY_DIR}"
                --cc "${CMAKE_C_COMPILER}" --objdump "${CMAKE_OBJDUMP}")
    add_test(NAME tools.compiler_version
        COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_compiler_version.py" --cc "${CMAKE_C_COMPILER}"
                --cmake "${CMAKE_COMMAND}" --generator "${CMAKE_GENERATOR}" --board "${KW_BOARD}")
    set_tests_properties(tools.compiler_version PROPERTIES TIMEOUT 3000)
endif()

# These three build ROMs of their own, so once is enough: in the build of the host tests. Without the cross compiler ctest
# reports them as skipped. The label "alone" lets the copy leave out the test that made it.
# 이 세 테스트는 ROM을 직접 빌드하므로 호스트 테스트 빌드에서 한 번만 실행하면 된다. 크로스 컴파일러가 없으면 ctest가 건너뛴
# 것으로 보고한다. "alone" 레이블 덕분에 복사본에서는 자신을 만든 테스트를 제외할 수 있다.
if(NOT CMAKE_TOOLCHAIN_FILE)
    add_test(NAME tools.board_main COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_board_main.py")
    add_test(NAME tools.custom_pack COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_custom_pack.py")
    add_test(NAME tools.freeze COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_freeze.py" ref_m0)
    add_test(NAME tools.later_files COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_later_files.py")
    add_test(NAME tools.alone COMMAND ${KW_PYTHON} "${PROJECT_SOURCE_DIR}/scripts/check_alone.py")
    set_tests_properties(tools.board_main tools.freeze tools.later_files tools.alone PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 14400)  # wall clock
        # 실제 경과 시간
    set_tests_properties(tools.alone PROPERTIES LABELS alone)
endif()

# Devicetree tests, in the build for this computer: the trees of all boards, also of those whose compiler is missing here. The
# directories of the generated files are named after the boards.
# 호스트 빌드에서 실행하는 devicetree 테스트다. 여기서 컴파일러를 쓸 수 없는 보드를 포함해 모든 보드의 트리를 검사한다. 생성 파일
# 디렉터리 이름은 보드 이름과 같다.
file(GLOB files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/boards/*/board.cmake")
foreach(file IN LISTS files)
    get_filename_component(board "${file}" DIRECTORY)
    get_filename_component(board "${board}" NAME)
    kw_chain(TREE "${board}")
    kw_dts(TREE "${CMAKE_CURRENT_BINARY_DIR}/${board}")
endforeach()
add_test(NAME devicetree.derived
    COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_derived.py" "${CMAKE_CURRENT_BINARY_DIR}")

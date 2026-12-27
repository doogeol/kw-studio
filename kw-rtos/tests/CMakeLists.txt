# Host tree: the host tests of every area, the tests of the Python tools, the simulator's own suite.
# 호스트 빌드 트리에는 각 영역의 호스트 테스트, Python 도구 테스트, 시뮬레이터 자체 테스트가 있다.
include(${KW_ROOT}/cmake/subdirs.cmake)
kw_add_subdirectories(SKIP build target)      # these two are added by the top-level file
                                              # 이 두 개는 최상위 파일이 추가한다.
kw_test_targets()

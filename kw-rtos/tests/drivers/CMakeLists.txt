# Every directory with a CMakeLists.txt. The one of a class, tests/drivers/<class>/, runs the *.cmake files beside it: a
# driver, a suite or a derived description brings a file of its own with its kw_add_host_test() lines.
# CMakeLists.txt가 있는 모든 디렉터리를 처리한다. 클래스별 tests/drivers/<class>/에서는 같은 폴더의 *.cmake 파일을 실행한다. 각
# 드라이버, 테스트 모음, 파생 구성은 kw_add_host_test() 호출을 담은 자체 파일을 추가한다.
include(${KW_ROOT}/cmake/subdirs.cmake)
kw_add_subdirectories()

# Drivers of the directories in KW_EXTRA_ROOTS: <root>/tests/drivers/<class>/<driver>.cmake, as "kw --root DIR new driver" writes
# them.
# KW_EXTRA_ROOTS의 드라이버는 "kw --root DIR new driver"가 만드는 <root>/tests/drivers/<class>/<driver>.cmake를 쓴다.
foreach(kw_dir ${KW_EXTRA_ROOTS})
  file(GLOB kw_files CONFIGURE_DEPENDS ${kw_dir}/tests/drivers/*/*.cmake)
  foreach(kw_file ${kw_files})
    _kw_include_alone(${kw_file})
  endforeach()
endforeach()

# kw_add_subdirectories(): every direct subdirectory of the calling directory that has a CMakeLists.txt, in
# sorted order. A new subsystem, sample or test directory needs no edit of a shared file.
# kw_add_subdirectories()는 호출 디렉터리 바로 아래에서 CMakeLists.txt가 있는 모든 디렉터리를 정렬해 추가한다. 하위 시스템, 샘플,
# 테스트 디렉터리를 추가할 때 공용 파일을 수정할 필요가 없다.
function(kw_add_subdirectories)
  cmake_parse_arguments(A "" "" "SKIP" ${ARGN})
  file(GLOB files RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*/CMakeLists.txt)
  list(SORT files)
  foreach(file ${files})
    get_filename_component(dir ${file} DIRECTORY)
    if(NOT dir IN_LIST A_SKIP)
      add_subdirectory(${dir})
    endif()
  endforeach()
endfunction()

# kw_include_lists(): runs every *.cmake file of the calling directory, in sorted order, each in a scope of its own: a
# variable of one file is not seen by the next. Several people add tests to one directory (tests/models,
# tests/drivers/<class>): each brings a file and edits none of another. A file that others include is called *.inc.
# kw_include_lists()는 호출 디렉터리의 모든 *.cmake 파일을 정렬해 각자 별도 범위에서 실행한다. 한 파일의 변수가 다음 파일에 보이지
# 않는다. 여러 사람이 한 디렉터리(tests/models, tests/drivers/<class>)에 테스트를 추가해도 각자 자기 파일만 추가하면 된다. 다른
# 파일이 포함할 파일은 *.inc로 이름을 짓는다.
function(kw_include_lists)
  file(GLOB files RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cmake)
  list(SORT files)
  foreach(file ${files})
    _kw_include_alone(${CMAKE_CURRENT_SOURCE_DIR}/${file})
  endforeach()
endfunction()

function(_kw_include_alone _kw_file)
  include(${_kw_file})
endfunction()

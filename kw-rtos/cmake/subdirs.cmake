# kw_add_subdirectories(): every direct subdirectory of the calling directory that has a CMakeLists.txt, in
# sorted order. A new subsystem, sample or test directory needs no edit of a shared file.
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

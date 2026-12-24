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

# kw_include_lists(): runs every *.cmake file of the calling directory, in sorted order, each in a scope of its own: a
# variable of one file is not seen by the next. Several people add tests to one directory (tests/models,
# tests/drivers/<class>): each brings a file and edits none of another. A file that others include is called *.inc.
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

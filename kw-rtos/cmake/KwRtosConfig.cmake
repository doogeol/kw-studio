# find_package(KwRtos): an application outside this tree. Its whole CMakeLists.txt:
#
#   cmake_minimum_required(VERSION 3.21)
#   find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
#   project(hello LANGUAGES C ASM)
#   kw_add_image(hello COMPONENTS ${KW_FIRMWARE_COMPONENTS} SOURCES main.c)
#
# It is configured with -DKW_BOARD=<board>, which chooses the compiler; therefore it stands in front of project().
# The directory of the application is an extra root of its own when it holds boards/, soc/, dts/bindings/ or drivers/;
# KW_EXTRA_ROOTS names further ones. A file budgets.conf beside the CMakeLists.txt wins over those of the board.
if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR OR DEFINED PROJECT_NAME)
  message(FATAL_ERROR "KwRtos: find_package(KwRtos) belongs into the top-level CMakeLists.txt, in front of project(): it "
                      "chooses the compiler")
endif()
if("${KW_BOARD}" STREQUAL "" OR "${KW_BOARD}" STREQUAL "sim")
  message(FATAL_ERROR "KwRtos: set KW_BOARD to a target board (-DKW_BOARD=<board>); the default board sim builds host "
                      "tests only")
endif()
get_filename_component(KW_ROOT ${CMAKE_CURRENT_LIST_DIR} DIRECTORY)

# The cache entry stays what the user gave. The application comes last, in the search order of scripts/kw.
set(KW_EXTRA_ROOTS $CACHE{KW_EXTRA_ROOTS})
foreach(kw_dir boards soc dts/bindings drivers)
  if(IS_DIRECTORY ${CMAKE_SOURCE_DIR}/${kw_dir} AND NOT CMAKE_SOURCE_DIR IN_LIST KW_EXTRA_ROOTS)
    list(APPEND KW_EXTRA_ROOTS ${CMAKE_SOURCE_DIR})
  endif()
endforeach()

include(${KW_ROOT}/cmake/kw_pre.cmake)
project(kw_rtos LANGUAGES C ASM)
include(${KW_ROOT}/cmake/kw_tree.cmake)
cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL kw_finish)

# "kw --app DIR port check" asks for the conformance image of a port. Once per question: a later configure run of this tree
# has the images of the application only.
if(KW_PORT_CHECK)
  add_subdirectory(${KW_ROOT}/tests/port kw/tests/port)
endif()
unset(KW_PORT_CHECK CACHE)

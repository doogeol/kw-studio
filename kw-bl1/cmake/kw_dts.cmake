# The devicetree of a board, turned into C while the project is configured (the list of driver sources depends on it).
# 드라이버 소스 목록이 보드의 devicetree에 따라 달라지므로 프로젝트 구성 중에 이를 C로 변환한다.
#
#   kw_dts(<out> <gen-dir> [OVERLAYS <file>...] [BINDINGS <folder>...])
# kw_dts(<out> <gen-dir> [OVERLAYS <file>...] [BINDINGS <folder>...]) 호출 형식
#
# takes the chain that kw_chain(<out> ...) left, runs the C preprocessor over board.dts (and the overlays behind it) and then
# scripts/kwdtgen.py, which writes devicetree_facts.h, devicetree_generated.h, .c and .cmake into <gen-dir>. It sets <out>_DT_<X>
# in the caller's scope for each KW_DT_<X> of devicetree_generated.cmake: CLASS_SOURCES, DRIVER_SOURCES (paths from the project
# folder), INPUTS, and facts. OVERLAYS are devicetree files that change the board for a test; BINDINGS are folders beside
# dts/bindings. <gen-dir>/commands.txt holds the two command lines.
# kw_chain(<out> ...)이 남긴 상속 정보를 받아 board.dts와 그 뒤의 오버레이에 C 전처리기를 적용한 다음 scripts/kwdtgen.py를
# 실행한다. 생성기는 devicetree_facts.h, devicetree_generated.h, .c, .cmake를 <gen-dir>에 쓴다. devicetree_generated.cmake의 각
# KW_DT_<X>에 대응하는 <out>_DT_<X>를 호출자 범위에 설정한다. CLASS_SOURCES, DRIVER_SOURCES(프로젝트 폴더 기준 경로), INPUTS와
# 추출한 값들이 해당한다. OVERLAYS는 테스트용으로 보드 구성을 바꾸는 devicetree 파일이고 BINDINGS는 dts/bindings 외에 쓸
# 폴더들이다. <gen-dir>/commands.txt에 두 명령줄을 기록한다.
#
# A change of a file that was read, of a binding or of the generator configures the build again. So does a new or removed header
# or devicetree file in a directory of the chain: it may take the place of the one a base has. <gen-dir>/levels.txt lists these
# files. The compiler's record of the headers it read cannot know a header that was not there, so everything that is compiled
# with the include path of the chain has to depend on <out>_DT_LEVELS, the path of this list.
# An error of the devicetree stops the configuration with the line of the generator.
# 읽은 파일이나 바인딩, 생성기가 바뀌면 빌드 구성을 다시 한다. 상속 경로의 디렉터리에 헤더나 devicetree 파일이 생기거나 사라져도
# 기반 파일을 대체할 수 있어 다시 구성한다. <gen-dir>/levels.txt에 이런 파일을 나열한다. 컴파일러의 헤더 기록에는 당시 없던 헤더가
# 들어갈 수 없으므로 이 상속 경로로 컴파일하는 모든 항목은 목록 경로인 <out>_DT_LEVELS에 의존해야 한다. devicetree 오류가 나면
# 생성기의 해당 줄을 표시하고 구성을 중단한다.
#
# Needs KW_PYTHON (command of the Python interpreter) and an enabled language C.
# KW_PYTHON(Python 인터프리터 명령)과 활성화된 C 언어가 필요하다.

function(_kw_dts_run file)                      # runs the command in ARGN, appends it to <file>, stops at an error
                                                # ARGN의 명령을 실행하고 <file>에 덧붙인다. 오류가 나면 멈춘다.
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_VARIABLE text)
  list(JOIN ARGN " " line)
  file(APPEND "${file}" "${line}\n")
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "the devicetree cannot be used\n${text}")
  endif()
endfunction()

function(kw_dts out gen)
  cmake_parse_arguments(PARSE_ARGV 2 A "" "" "OVERLAYS;BINDINGS")
  set(root "${KW_CHAIN_ROOT}")
  file(MAKE_DIRECTORY "${gen}")
  file(WRITE "${gen}/commands.txt" "")
  set(wrapper "#include <board.dts>\n")
  foreach(overlay IN LISTS A_OVERLAYS)
    string(APPEND wrapper "#include \"${overlay}\"\n")
  endforeach()
  file(WRITE "${gen}/tree.pp.in" "${wrapper}")
  set(includes ${${out}_INCLUDES} "${root}/dts/common")
  list(TRANSFORM includes PREPEND "-I")
  _kw_dts_run("${gen}/commands.txt" ${CMAKE_C_COMPILER} -E -x assembler-with-cpp -undef -nostdinc ${includes}
    "${gen}/tree.pp.in" -o "${gen}/tree.pp")
  set(bindings "${root}/dts/bindings" ${A_BINDINGS})
  set(flags "")
  foreach(folder IN LISTS bindings)
    list(APPEND flags -b "${folder}")
  endforeach()
  _kw_dts_run("${gen}/commands.txt" ${KW_PYTHON} "${root}/scripts/kwdtgen.py" --root "${root}" --in "${gen}/tree.pp" ${flags}
    --cpu "${${out}_CPU}" --out "${gen}")
  include("${gen}/devicetree_generated.cmake")
  set(inputs "${root}/scripts/kwdtgen.py" "${root}/include/kw/kw_config.h" ${${out}_FILES})
  foreach(file IN LISTS KW_DT_INPUTS)
    get_filename_component(file "${file}" ABSOLUTE BASE_DIR "${root}")
    list(APPEND inputs "${file}")
  endforeach()
  foreach(folder IN LISTS bindings)
    file(GLOB_RECURSE found CONFIGURE_DEPENDS "${folder}/*.json")
    list(APPEND inputs ${found})
  endforeach()
  set(levels "")
  foreach(file IN LISTS ${out}_FILES)
    get_filename_component(level "${file}" DIRECTORY)
    file(GLOB_RECURSE found CONFIGURE_DEPENDS "${level}/*.h" "${level}/*.dts" "${level}/*.dtsi")
    list(APPEND levels ${found})
  endforeach()
  list(JOIN levels "\n" levels)
  set(before "")
  if(EXISTS "${gen}/levels.txt")
    file(READ "${gen}/levels.txt" before)
  endif()
  if(NOT EXISTS "${gen}/levels.txt" OR NOT before STREQUAL "${levels}\n")        # its time says when the list changed
      # 수정 시각이 목록의 변경 시각을 나타낸다.
    file(WRITE "${gen}/levels.txt" "${levels}\n")
  endif()
  set(${out}_DT_LEVELS "${gen}/levels.txt" PARENT_SCOPE)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${inputs})
  foreach(x CLASS_SOURCES DRIVER_SOURCES INPUTS BOOT_STREAM VECTOR_RELAY)
    set(${out}_DT_${x} "${KW_DT_${x}}" PARENT_SCOPE)
  endforeach()
endfunction()

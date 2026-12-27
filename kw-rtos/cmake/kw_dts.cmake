# The devicetree step of one object set, at configure time. Called by kw_add_objects() only.
# 설정 시 오브젝트 집합 하나에 대해 실행하는 devicetree 단계다. kw_add_objects()만 호출한다.
#
# kw_dts_generate(<set>
#     [BOARD_DTS <file>]          board file; none: a set without devices (empty tables)
#     [OVERLAYS <file>...]        more devicetree text, preprocessed together with the board file and read after it
#                                 (an overlay sees the macros of the board and has no /dts-v1/ line)
#     [MODULES <driver>...]       drivers that are loadable modules
#     [DEVICES <all|early>])      early: without the devices that kw_dev_init(1) starts
# kw_dts_generate(<set> ...)의 BOARD_DTS <file>은 보드 파일이다. 없으면 장치 없는 집합으로 테이블이 빈다. OVERLAYS <file>...은
# 보드 파일과 함께 전처리하고 그 뒤에 읽는 추가 devicetree 텍스트다. 오버레이는 보드 매크로를 쓸 수 있고 /dts-v1/ 줄은 없다.
# MODULES <driver>...는 로드 가능한 모듈인 드라이버다. DEVICES <all|early>에서 early는 kw_dev_init(1)이 시작하는 장치를 제외한다.
#
# Writes <build>/images/<set>/gen/devicetree_{facts.h,generated.h,generated.c,generated.cmake,generated.json}
# and devicetree_report.txt; once per build tree <build>/gen/include/kw/class.h and kw/dtcfg/<driver>.h. A driver with a
# table of child nodes has a kw/dtcfg/<driver>.h in the first directory, too, with the largest table of the set: that
# directory stands first in KW_DT_INCLUDE_DIRS.
# Sets in the caller's scope: KW_DT_GEN_DIR, KW_DT_INCLUDE_DIRS and every variable of KW_DT_VARIABLES.
# Needs KW_ROOT, KW_ROOTS, KW_SOC_DIRS, KW_BOARD_DIRS, KW_PYTHON, KW_CPU_COMPATIBLE, CMAKE_C_COMPILER; optional KW_EXTRA_BINDINGS
# (binding directories beside dts/bindings). doc/devicetree.md describes the source files.
# <build>/images/<set>/gen/devicetree_{facts.h,generated.h,generated.c,generated.cmake,generated.json}와 devicetree_report.txt를
# 쓴다. 빌드 트리당 한 번 <build>/gen/include/kw/class.h와 kw/dtcfg/<driver>.h도 쓴다. 자식 노드 표를 쓰는 드라이버는 첫
# 디렉터리에도 집합에서 가장 큰 표가 든 kw/dtcfg/<driver>.h를 둔다. 이 디렉터리가 KW_DT_INCLUDE_DIRS의 첫 항목이다. 호출자 범위에
# KW_DT_GEN_DIR, KW_DT_INCLUDE_DIRS와 KW_DT_VARIABLES의 모든 변수를 설정한다. KW_ROOT, KW_ROOTS, KW_SOC_DIRS, KW_BOARD_DIRS,
# KW_PYTHON, KW_CPU_COMPATIBLE, CMAKE_C_COMPILER가 필요하다. KW_EXTRA_BINDINGS(dts/bindings 외의 바인딩 디렉터리)는 선택 사항이다.
# 소스 파일 설명은 doc/devicetree.md에 있다.

set(KW_DT_GENERATOR ${KW_ROOT}/scripts/kwdtgen.py)
# Every variable that devicetree_generated.cmake may set. A fact that the board does not state is not in the file.
# devicetree_generated.cmake가 설정할 수 있는 모든 변수다. 보드가 명시하지 않은 정보는 파일에 없다.
set(KW_DT_VARIABLES
  KW_DT_DRIVERS KW_DT_MODULE_DRIVERS KW_DT_CLASSES KW_DT_DRIVER_SOURCES KW_DT_CLASS_SOURCES KW_DT_DRIVER_DIRS
  KW_DT_NUM_CPUS KW_DT_NUM_IRQS KW_DT_SPI_FLASH_CS KW_DT_PLACEHOLDER KW_DT_CPU_COMPATIBLE KW_DT_LOADER_RAM_SIZE
  KW_DT_ROM_BASE KW_DT_ROM_SIZE KW_DT_CODE_RAM_BASE KW_DT_CODE_RAM_SIZE
  KW_DT_DATA_RAM_BASE KW_DT_DATA_RAM_SIZE KW_DT_SHARED_RAM_BASE KW_DT_SHARED_RAM_SIZE)

# Runs a command; a failure stops the configure step with the tool's own message (file:line: error: ...) last.
# 명령을 실행한다. 실패하면 도구 자체 메시지(file:line: error: ...)를 마지막으로 출력하고 설정 단계를 멈춘다.
function(_kw_dts_run set)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE result ERROR_VARIABLE errors)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "devicetree of ${set}:\n  ${errors}")   # two blanks: CMake does not wrap the line
                                                                # 공백을 두 칸 두면 CMake가 줄을 나누지 않는다.
  endif()
endfunction()

# Everything that decides the output makes CMake configure again when it changes. One spelling of each path: CMake gives Ninja
# an empty rule for every such file, and Ninja takes a/../b.dtsi beside b.dtsi for two rules of one file, which is an error.
# 출력에 영향을 주는 것이 바뀌면 CMake가 다시 configure한다. 경로는 한 가지 표기만 쓴다: CMake는 이런 파일마다 Ninja에 빈 규칙을
# 만들어 주는데, Ninja는 a/../b.dtsi와 b.dtsi를 한 파일에 대한 두 규칙으로 보고 오류를 낸다.
function(_kw_dts_depend)
  set(files)
  foreach(file IN LISTS ARGN)
    cmake_path(NORMAL_PATH file)
    list(APPEND files ${file})
  endforeach()
  set_property(DIRECTORY ${CMAKE_SOURCE_DIR} APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${files})
endfunction()

# What follows from the bindings alone, once per configure run.
# 바인딩만으로 결정되는 부분은 설정 실행마다 한 번 처리한다.
function(_kw_dts_bindings)
  get_property(done GLOBAL PROPERTY KW_DTS_BINDINGS_DONE)
  if(done)
    return()
  endif()
  set(args)
  foreach(dir IN ITEMS ${KW_ROOT}/dts/bindings ${KW_EXTRA_BINDINGS})
    list(APPEND args -b ${dir})
    file(GLOB_RECURSE files CONFIGURE_DEPENDS ${dir}/*.json)
    _kw_dts_depend(${files})
  endforeach()
  file(GLOB tool CONFIGURE_DEPENDS ${KW_ROOT}/scripts/kwdt/*.py)
  _kw_dts_depend(${KW_DT_GENERATOR} ${KW_ROOT}/scripts/kwid.py ${tool})
  _kw_dts_run("the bindings" ${KW_PYTHON} -B ${KW_DT_GENERATOR} bindings ${args}
              --source-dir ${KW_ROOT} -o ${CMAKE_BINARY_DIR}/gen/include)
  set_property(GLOBAL PROPERTY KW_DTS_BINDINGS_DONE 1)
endfunction()

# _kw_dts_search_path(<out>): -I options. "soc.dtsi" is the file of the SoC that is built or of its nearest base that has
# one, and the files of a board are found in the same way; <soc/soc.dtsi> and <board/board.dts> name a base. <kw/dt-bindings/*.h> has the numbers of a binding.
# _kw_dts_search_path(<out>)로 -I 옵션을 만든다. "soc.dtsi"는 빌드할 SoC의 파일이거나 파일이 있는 가장 가까운 기반의 것이다. 보드
# 파일도 같은 방법으로 찾는다. <soc/soc.dtsi>와 <board/board.dts>로 기반을 지정한다. <kw/dt-bindings/*.h>에는 바인딩의 번호가
# 있다.
function(_kw_dts_search_path out)
  set(path ${KW_ROOT}/dts/common ${KW_ROOT}/include ${KW_SOC_DIRS} ${KW_BOARD_DIRS})     # include: <kw/dt-bindings/...>
      # include 경로는 <kw/dt-bindings/...>다.
  foreach(root ${KW_ROOTS})
    list(APPEND path ${root}/soc ${root}/boards)
  endforeach()
  list(TRANSFORM path PREPEND -I)
  set(${out} ${path} PARENT_SCOPE)
endfunction()

function(kw_dts_generate set)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "BOARD_DTS;DEVICES" "OVERLAYS;MODULES")
  if(arg_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "kw_dts_generate(${set}): unknown argument: ${arg_UNPARSED_ARGUMENTS}")
  endif()
  _kw_dts_bindings()
  set(dir ${CMAKE_BINARY_DIR}/images/${set}/gen)
  file(MAKE_DIRECTORY ${dir})

  set(args board)
  if(arg_BOARD_DTS)
    # 1. C preprocessor, with its line markers. The board file and the overlays are one input.
    # 1. 줄 표시를 포함해 C 전처리기를 실행한다. 보드 파일과 오버레이를 입력 하나로 묶는다.
    set(text)
    foreach(file IN ITEMS ${arg_BOARD_DTS} ${arg_OVERLAYS})
      get_filename_component(file ${file} ABSOLUTE)
      string(APPEND text "#include \"${file}\"\n")
    endforeach()
    file(WRITE ${dir}/board.dts.in "${text}")
    _kw_dts_search_path(search)
    _kw_dts_run(${set} ${CMAKE_C_COMPILER} -E -x assembler-with-cpp -nostdinc -undef -D__DTS__ ${search}
                -MD -MF ${dir}/board.dts.d -MT board.dts.pre -o ${dir}/board.dts.pre ${dir}/board.dts.in)
    file(READ ${dir}/board.dts.d deps)
    string(REGEX REPLACE "^[^:]*:" "" deps "${deps}")
    string(REGEX REPLACE "\\\\\r?\n" " " deps "${deps}")
    string(REPLACE "\\ " "\t" deps "${deps}")                  # a blank in a file name
                                                               # 파일 이름의 공백
    string(REGEX REPLACE "[ \r\n]+" ";" deps "${deps}")
    string(REPLACE "\t" " " deps "${deps}")
    list(FILTER deps EXCLUDE REGEX "^$|board\\.dts\\.in$")
    _kw_dts_depend(${deps})
    get_filename_component(name ${arg_BOARD_DTS} ABSOLUTE)
    list(APPEND args ${dir}/board.dts.pre --name ${name} --files ${dir}/board.dts.files)
  endif()

  # 2. Generator.
  # 2. 생성기
  list(APPEND args --image ${set} --source-dir ${KW_ROOT} -o ${dir})
  foreach(bindings IN ITEMS ${KW_ROOT}/dts/bindings ${KW_EXTRA_BINDINGS})
    list(APPEND args -b ${bindings})
  endforeach()
  if(arg_MODULES)
    list(JOIN arg_MODULES "," modules)
    list(APPEND args --modules ${modules})
  endif()
  if(arg_DEVICES)
    list(APPEND args --devices ${arg_DEVICES})
  endif()
  _kw_dts_run(${set} ${KW_PYTHON} -B ${KW_DT_GENERATOR} ${args})
  if(arg_BOARD_DTS)             # the files of /include/, which the preprocessor does not know
                                # 전처리기가 모르는 /include/ 파일들
    file(STRINGS ${dir}/board.dts.files files ENCODING UTF-8)
    list(FILTER files EXCLUDE REGEX "/board\\.dts\\.pre$")
    _kw_dts_depend(${files})
  endif()

  # 3. What the image needs. Unset first: a caller that makes several sets has the values of the set before.
  # 3. 이미지에 필요한 항목이다. 여러 집합을 만드는 호출자에게 이전 집합 값이 남아 있으므로 먼저 설정을 해제한다.
  foreach(var ${KW_DT_VARIABLES})
    unset(${var})
  endforeach()
  include(${dir}/devicetree_generated.cmake)
  if(KW_CPU_COMPATIBLE AND KW_DT_CPU_COMPATIBLE AND NOT KW_DT_CPU_COMPATIBLE STREQUAL KW_CPU_COMPATIBLE)
    message(FATAL_ERROR "devicetree of ${set}: /cpus describes \"${KW_DT_CPU_COMPATIBLE}\", the board builds for "
                        "\"${KW_CPU_COMPATIBLE}\" (KW_CPU=${KW_CPU})")
  endif()
  set(KW_DT_GEN_DIR ${dir} PARENT_SCOPE)
  set(KW_DT_INCLUDE_DIRS ${dir} ${CMAKE_BINARY_DIR}/gen/include ${KW_ROOT}/drivers ${KW_DT_DRIVER_DIRS} PARENT_SCOPE)
  foreach(var ${KW_DT_VARIABLES})
    if(DEFINED ${var})
      set(${var} "${${var}}" PARENT_SCOPE)
    else()
      unset(${var} PARENT_SCOPE)
    endif()
  endforeach()
endfunction()

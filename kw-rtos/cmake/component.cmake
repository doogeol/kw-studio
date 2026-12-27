# kw_component(<name>
#     SOURCES <file>...                        # .c or .S, relative to the calling directory
#     [SOURCES_IF <KW_CFG_option>[=<value>] <file>...]   # may repeat; compiled only in sets where the option is
#                                              # not 0 or, with =<value>, has exactly that value. An enum option
#                                              # needs the second form
#     [INCLUDES <dir>...]                      # for every source of a set that contains the component
#     [ENABLE <KW_CFG_bool_option>]            # the whole component only where the option is 1
#     [THIRD_PARTY]                            # C99, no warnings
#     [TARGET_ONLY]                            # skipped in host sets
#     [OPTIONS <flag>...]                      # extra flags for exactly these sources, after the flags of the set
#     [FILE_OPTIONS <file> <flag>...])         # extra flags for this source alone, behind OPTIONS
# kw_component(<name> ...)에서 SOURCES <file>...은 호출 디렉터리 기준 .c 또는 .S 파일이다. SOURCES_IF <KW_CFG_option>[=<value>]
# <file>...은 여러 번 쓸 수 있다. 옵션이 0이 아니거나 =<value>를 썼을 때 그 값과 정확히 일치하는 설정에서만 컴파일한다. enum
# 옵션에는 두 번째 형식이 필요하다. INCLUDES <dir>...는 컴포넌트가 포함된 설정의 모든 소스에 적용한다. ENABLE
# <KW_CFG_bool_option>은 옵션이 1일 때만 컴포넌트 전체를 포함한다. THIRD_PARTY는 경고 없이 C99로 빌드한다. TARGET_ONLY는 호스트
# 설정에서 제외한다. OPTIONS <flag>...는 이 소스들에만 설정 플래그 뒤에 추가한다. FILE_OPTIONS <file> <flag>...는 해당 소스에만
# OPTIONS 뒤에 추가한다.
#
# Only records the data (global properties KW_COMP_<name>_*); it creates no target. kw_add_objects()
# compiles the sources again for every set, with the configuration of that set: KW_CFG_NUM_CORES and
# friends change struct layouts, so objects cannot be shared between images. There is no archive either:
# ld drops an archive member that nobody refers to without a word.
# 전역 속성 KW_COMP_<name>_*에 데이터만 기록하고 타깃은 만들지 않는다. KW_CFG_NUM_CORES 등의 값에 따라 구조체 배치가 달라져
# 이미지끼리 오브젝트를 공유할 수 없다. 그래서 kw_add_objects()가 설정마다 해당 설정으로 소스를 다시 컴파일한다. ld는 참조되지
# 않는 아카이브 멤버를 알리지 않고 버리므로 아카이브도 만들지 않는다.
function(kw_component name)
  cmake_parse_arguments(A "THIRD_PARTY;TARGET_ONLY" "ENABLE" "SOURCES;SOURCES_IF;INCLUDES;OPTIONS;FILE_OPTIONS" ${ARGN})
  if(A_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "kw_component(${name}): unknown argument: ${A_UNPARSED_ARGUMENTS}")
  endif()
  get_property(names GLOBAL PROPERTY KW_COMPONENTS)
  if(name IN_LIST names)
    message(FATAL_ERROR "kw_component(${name}): declared twice")
  endif()

  # SOURCES_IF groups: an element KW_CFG_* starts a new group. Stored as <option>[=<value>]|<file>.
  # SOURCES_IF에서 KW_CFG_* 요소가 새 그룹을 시작한다. <option>[=<value>]|<file> 형식으로 저장한다.
  set(sources)
  set(option "")
  foreach(item ${A_SOURCES} KW_CFG_ ${A_SOURCES_IF})
    if(item MATCHES "^KW_CFG_")
      set(option "${item}")
      continue()
    endif()
    get_filename_component(file "${item}" ABSOLUTE)
    if(option STREQUAL "KW_CFG_")
      message(FATAL_ERROR "kw_component(${name}): SOURCES_IF wants an option before '${item}'")
    endif()
    if(NOT EXISTS "${file}")
      message(FATAL_ERROR "kw_component(${name}): no file ${file}")
    endif()
    list(APPEND sources "${option}|${file}")
  endforeach()
  if(A_FILE_OPTIONS)
    list(POP_FRONT A_FILE_OPTIONS file)
    get_filename_component(file "${file}" ABSOLUTE)
    set_property(GLOBAL APPEND PROPERTY KW_FILE_OPTIONS_${file} ${A_FILE_OPTIONS})
  endif()
  set(includes)
  foreach(dir ${A_INCLUDES})
    get_filename_component(dir "${dir}" ABSOLUTE)
    list(APPEND includes "${dir}")
  endforeach()

  set_property(GLOBAL APPEND PROPERTY KW_COMPONENTS ${name})
  set_property(GLOBAL PROPERTY KW_COMP_${name}_SOURCES "${sources}")
  set_property(GLOBAL PROPERTY KW_COMP_${name}_INCLUDES "${includes}")
  foreach(key ENABLE THIRD_PARTY TARGET_ONLY OPTIONS)
    set_property(GLOBAL PROPERTY KW_COMP_${name}_${key} "${A_${key}}")
  endforeach()
endfunction()

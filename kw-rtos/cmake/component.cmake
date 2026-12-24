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
#
# Only records the data (global properties KW_COMP_<name>_*); it creates no target. kw_add_objects()
# compiles the sources again for every set, with the configuration of that set: KW_CFG_NUM_CORES and
# friends change struct layouts, so objects cannot be shared between images. There is no archive either:
# ld drops an archive member that nobody refers to without a word.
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

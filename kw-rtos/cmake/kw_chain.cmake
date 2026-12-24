# Derived chips and boards. soc/<soc>/soc.cmake may name one base in KW_SOC_BASE, boards/<board>/board.cmake
# one in KW_BOARD_BASE. A derivative holds only its differences: what it does not have comes from its base.
#
# Both kinds are looked for in this tree and in the directories of KW_EXTRA_ROOTS, which have the same
# layout: <root>/soc/<soc>/, <root>/boards/<board>/.
set(KW_EXTRA_ROOTS "" CACHE STRING "Absolute directories outside this tree with further soc/<soc>/ and boards/<board>/")
set(KW_ROOTS ${KW_ROOT} ${KW_EXTRA_ROOTS})
foreach(kw_dir ${KW_EXTRA_ROOTS})
  if(NOT IS_ABSOLUTE "${kw_dir}" OR NOT IS_DIRECTORY "${kw_dir}")
    message(FATAL_ERROR "KW_EXTRA_ROOTS: not the absolute path of a directory: ${kw_dir}")
  endif()
endforeach()

# KW_PATH_NAMES: "<directory>=<name>": what a build writes in the place of a directory of this computer, in debug information
# (kw_image.cmake), in the origin of a value (kw_short_path) and in size.json (scripts/kwsize.py). Two trees in different
# directories give the same files, and none of them tells where they were made. This tree is ".", an application outside of
# it "app", the n-th directory of KW_EXTRA_ROOTS "extra<n>". The last entry that matches a path wins, as with
# -ffile-prefix-map: extra roots first, then the application and this tree, the one that may lie inside the other last.
set(KW_PATH_NAMES)
set(kw_n 0)
foreach(kw_dir ${KW_EXTRA_ROOTS})
  math(EXPR kw_n "${kw_n} + 1")
  list(APPEND KW_PATH_NAMES ${kw_dir}=extra${kw_n})
endforeach()
if(CMAKE_SOURCE_DIR STREQUAL KW_ROOT)
  list(APPEND KW_PATH_NAMES ${KW_ROOT}=.)
else()
  string(FIND "${CMAKE_SOURCE_DIR}/" "${KW_ROOT}/" kw_n)
  if(kw_n EQUAL 0)
    list(APPEND KW_PATH_NAMES ${KW_ROOT}=. ${CMAKE_SOURCE_DIR}=app)
  else()
    list(APPEND KW_PATH_NAMES ${CMAKE_SOURCE_DIR}=app ${KW_ROOT}=.)
  endif()
endif()

# Every variable that the two files may set. A derivative with a misspelt one would silently get the value of its base,
# so another name that begins with KW_ is an error (kw_chain_check).
# KW_BOARD_BOOT_*: the identity in the header of an image file (kw_boot_image() in cmake/kw_image.cmake) and, as numbers,
# in the kw_autoconf.h of every set (kw_config_resolve()). KW_BOARD_BOOT_CPU_ACCEPT: the CPU kinds whose images this chip
# executes, names of kw/cpu_kind.h; without it the kind of the build.
set(KW_SOC_VARIABLES   KW_SOC_BASE KW_SOC_CONFIG KW_BOARD_BOOT_CHIP_ID KW_BOARD_BOOT_CPU_ACCEPT)
# KW_RUNNER_*: command lines for "kw run|flash|debug|console"; only scripts/kw reads them (doc/BUILD.md).
# KW_BOARD_SAME_IDENTITY <base>: a silicon revision that has the identity numbers of its base on purpose.
# KW_BOARD_NOT_IN_ALL, a reason: "all boards" of scripts/kwbuild.py leaves the board out; only that script reads it.
set(KW_BOARD_VARIABLES KW_BOARD_BASE KW_SOC KW_CPU_DEFAULT KW_CPU_CHOICES KW_BOARD_CONFIG KW_BOARD_SKIP_IMAGES
                       KW_BOARD_NOT_IN_ALL KW_BOARD_BOOT_BOARD_ID KW_BOARD_BOOT_ALSO KW_BOARD_SAME_IDENTITY
                       KW_RUNNER_RUN KW_RUNNER_FLASH KW_RUNNER_DEBUG KW_RUNNER_CONSOLE)

# kw_find_dir(<soc|board> <name> <out-dir> <who>): the directory with <name>/<kind>.cmake.
function(kw_find_dir kind name out who)
  set(folder ${kind})
  if(kind STREQUAL "board")
    set(folder boards)
  endif()
  set(found)
  set(known)
  foreach(root ${KW_ROOTS})
    if(name MATCHES "^[A-Za-z0-9_-]+$" AND EXISTS ${root}/${folder}/${name}/${kind}.cmake)
      list(APPEND found ${root}/${folder}/${name})
    endif()
    file(GLOB dirs RELATIVE ${root}/${folder} ${root}/${folder}/*)
    list(APPEND known ${dirs})
  endforeach()
  list(LENGTH found n)
  if(n EQUAL 0)
    message(FATAL_ERROR "${who}: no ${kind} '${name}' (${folder}/${name}/${kind}.cmake). There are: ${known}")
  elseif(n GREATER 1)
    message(FATAL_ERROR "${who}: the ${kind} '${name}' exists more than once: ${found}")
  endif()
  set(${out} ${found} PARENT_SCOPE)
endfunction()

# kw_read_chain(<soc|board> <SOC|BOARD> <name>)   a macro: the files set variables of the top-level file
# Sets KW_<KIND>_CHAIN (names, base first), KW_<KIND>_DIRS (absolute, derivative first) and, per name,
# KW_<KIND>_CONFIG_<name>. Every other variable has the value of the last file, base first, that sets it.
macro(kw_read_chain kind KIND name)
  set(KW_${KIND}_CHAIN)
  set(KW_${KIND}_DIRS)
  set(kw_next "${name}")
  set(kw_who "KW_${KIND}")
  while(NOT "${kw_next}" STREQUAL "")
    if("${kw_next}" IN_LIST KW_${KIND}_CHAIN)
      message(FATAL_ERROR "KW_${KIND}_BASE: '${kw_next}' is derived from itself: ${KW_${KIND}_CHAIN}")
    endif()
    list(LENGTH KW_${KIND}_CHAIN kw_len)
    if(kw_len GREATER 3)                          # a short chain: every level is one more file to read for a value
      message(FATAL_ERROR "KW_${KIND}_BASE: the chain ${kw_next} <- ${KW_${KIND}_CHAIN} is too long: at most four names")
    endif()
    kw_find_dir(${kind} "${kw_next}" kw_dir "${kw_who}")
    list(PREPEND KW_${KIND}_CHAIN ${kw_next})
    list(APPEND KW_${KIND}_DIRS ${kw_dir})
    unset(KW_${KIND}_BASE)
    include(${kw_dir}/${kind}.cmake)              # first pass: only the name of the base counts
    set(kw_who "KW_${KIND}_BASE in ${kw_dir}/${kind}.cmake")
    set(kw_next "${KW_${KIND}_BASE}")
  endwhile()
  set(kw_dirs ${KW_${KIND}_DIRS})
  list(REVERSE kw_dirs)
  foreach(kw_dir ${kw_dirs})                      # second pass, base first: the derivative wins
    unset(KW_${KIND}_CONFIG)
    include(${kw_dir}/${kind}.cmake)
    get_filename_component(kw_name ${kw_dir} NAME)
    set(KW_${KIND}_CONFIG_${kw_name} ${KW_${KIND}_CONFIG})
  endforeach()
endmacro()

# kw_chain_file(<SOC|BOARD> <file> <out>): the file of the derivative, else of its base ...; empty if none has it.
function(kw_chain_file KIND file out)
  set(${out} "" PARENT_SCOPE)
  foreach(dir ${KW_${KIND}_DIRS})
    if(EXISTS ${dir}/${file})
      set(${out} ${dir}/${file} PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

# kw_chain_sources(<SOC|BOARD> <out>): every *.c and *.S of the chain; of files with one name the derivative's.
function(kw_chain_sources KIND out)
  set(names)
  set(files)
  foreach(dir ${KW_${KIND}_DIRS})
    file(GLOB found CONFIGURE_DEPENDS ${dir}/*.c ${dir}/*.S)
    list(SORT found)
    foreach(file ${found})
      get_filename_component(name ${file} NAME)
      if(NOT name IN_LIST names)
        list(APPEND names ${name})
        list(APPEND files ${file})
      endif()
    endforeach()
  endforeach()
  set(${out} ${files} PARENT_SCOPE)
endfunction()

# kw_chain_check(): called once by the top-level file, when both chains are read.
# 1. Stops at the mistakes in the files of a derivative that would silently give the values of its base
#    (scripts/kwcheck.py chain lists them).
# 2. KW_CHAIN_USES: "<name>=<file>" for every file of the two chains that a source may include (the first directory
#    that has it, as the include path finds it). kwconf.py writes them into kw_autoconf.h: another choice changes
#    that text, and every object of every set is compiled again.
function(kw_chain_check)
  set(args)
  foreach(kind SOC BOARD)
    string(TOLOWER ${kind} word)
    list(JOIN KW_${kind}_VARIABLES "," names)
    list(APPEND args --${word}-variables ${names})
    foreach(dir ${KW_${kind}_DIRS})
      list(APPEND args --${word} ${dir})
    endforeach()
  endforeach()
  execute_process(COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwcheck.py chain ${KW_ROOT} ${args}
                  RESULT_VARIABLE rc OUTPUT_VARIABLE uses ERROR_VARIABLE err OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(rc)
    message(FATAL_ERROR "Board ${KW_BOARD}:\n${err}")
  endif()
  if(NOT KW_SOC_CHAIN)
    message(FATAL_ERROR "Board ${KW_BOARD}: no board.cmake of ${KW_BOARD_CHAIN} sets KW_SOC")
  endif()
  string(REPLACE "\n" ";" uses "${uses}")
  set(named)
  foreach(use ${uses})
    string(REGEX MATCH "^([^=]*)=(.*)$" use "${use}")
    set(name "${CMAKE_MATCH_1}")
    kw_short_path("${CMAKE_MATCH_2}" file)
    list(APPEND named "${name}=${file}")
  endforeach()
  set(KW_CHAIN_USES ${named} PARENT_SCOPE)
endfunction()

# kw_chain_watch(): called once by the top-level file. The next build configures again when a file appears in or leaves
# a directory of a chain, and when a file changes that kw_chain_check() has read.
function(kw_chain_watch)
  foreach(dir ${KW_SOC_DIRS} ${KW_BOARD_DIRS})
    file(GLOB_RECURSE found CONFIGURE_DEPENDS ${dir}/*)
    list(FILTER found INCLUDE REGEX "[.](c|S|h|inc|dts|dtsi)$")
    set_property(DIRECTORY ${CMAKE_SOURCE_DIR} APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${found})
  endforeach()
  set_property(DIRECTORY ${CMAKE_SOURCE_DIR} APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KW_ROOT}/scripts/kwcheck.py)
endfunction()

# kw_boards_of_soc(<soc> <out>): every board whose SoC is <soc> or derived from it. Reads every board there is.
function(kw_boards_of_soc soc out)
  set(boards)
  foreach(root ${KW_ROOTS})
    file(GLOB files CONFIGURE_DEPENDS ${root}/boards/*/board.cmake)
    foreach(file ${files})
      get_filename_component(dir ${file} DIRECTORY)
      get_filename_component(board ${dir} NAME)
      unset(KW_SOC)
      kw_read_chain(board BOARD "${board}")
      kw_read_chain(soc SOC "${KW_SOC}")
      if(soc IN_LIST KW_SOC_CHAIN)
        list(APPEND boards ${board})
      endif()
    endforeach()
  endforeach()
  set(${out} ${boards} PARENT_SCOPE)
endfunction()

# kw_chain_origin(<SOC|BOARD> <variable> <out>): the soc.cmake or board.cmake of the chain that decides the variable.
function(kw_chain_origin KIND variable out)
  string(TOLOWER ${KIND} kind)
  foreach(dir ${KW_${KIND}_DIRS})
    file(STRINGS ${dir}/${kind}.cmake lines REGEX "^[ \t]*set[(][ \t]*${variable}[ \t)]")
    if(lines)
      kw_short_path(${dir}/${kind}.cmake dir)
      set(${out} ${dir} PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "?" PARENT_SCOPE)
endfunction()

# kw_short_path(<path> <out>): relative to this tree when it is inside, below app/ or extra<n>/ in the directories outside
# (KW_PATH_NAMES).
function(kw_short_path path out)
  set(${out} "${path}" PARENT_SCOPE)
  foreach(entry ${KW_PATH_NAMES})
    string(REGEX MATCH "^(.*)=([^=]*)$" entry "${entry}")
    set(dir "${CMAKE_MATCH_1}/")
    set(name "${CMAKE_MATCH_2}/")
    string(FIND "${path}" "${dir}" at)
    if(at EQUAL 0)
      string(LENGTH "${dir}" n)
      string(SUBSTRING "${path}" ${n} -1 rest)
      if(name STREQUAL "./")
        set(name "")
      endif()
      set(${out} "${name}${rest}" PARENT_SCOPE)
    endif()
  endforeach()
endfunction()

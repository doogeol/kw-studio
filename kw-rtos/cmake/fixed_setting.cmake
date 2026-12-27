# kw_fixed_setting(<variable> [CHECK_ONLY])
# kw_fixed_setting(<variable> [CHECK_ONLY]) 사용법
#
# For a cache variable that decides about the compiler. project() looks for the
# compiler only in the first run of a build tree, so a later change would give
# a tree that is configured for one compiler and uses another. Refuse it.
# 컴파일러를 결정하는 캐시 변수에 쓴다. project()는 빌드 트리를 처음 실행할 때만 컴파일러를 찾는다. 나중에 바꾸면 설정한
# 컴파일러와 실제 쓰는 컴파일러가 달라지므로 변경을 거부한다.
#
# The value may come from the command line or, while the cache entry is empty, from
# a file (the default CPU of a board). A refusal puts the TEXT of the cache entry
# back, as the last good run left it: a value from the command line is forgotten and
# the tree stays usable, but an empty entry stays empty, so that a changed file is
# refused again and again and never becomes a choice of the user.
# 값은 명령줄에서 오거나 캐시 항목이 비었을 때 파일에서 온다(보드의 기본 CPU). 거부하면 마지막으로 성공했을 때의 캐시 항목
# 텍스트를 복원한다. 명령줄 값은 지워져 트리를 계속 쓸 수 있지만 빈 항목은 그대로 비워 둔다. 그래야 파일이 바뀌어도 계속 거부하며
# 사용자의 선택으로 간주하지 않는다.
#
# CHECK_ONLY compares but does not record: before project() a value of the first
# run is not yet known to be right.
# CHECK_ONLY는 비교만 하고 기록하지 않는다. 첫 실행 시 project() 전에는 값이 맞는지 아직 알 수 없다.
function(kw_fixed_setting var)
  if(DEFINED CACHE{${var}_FIXED} AND NOT "${${var}}" STREQUAL "$CACHE{${var}_FIXED}")
    set(refused "${${var}}")
    set_property(CACHE ${var} PROPERTY VALUE "$CACHE{${var}_TEXT}")
    message(STATUS "KW_OTHER_TREE: ${var}")            # one line, read by scripts/kwbuild.py
                                                       # scripts/kwbuild.py가 읽는 한 줄
    message(FATAL_ERROR
      "This build tree was configured with ${var}=$CACHE{${var}_FIXED}, which cannot "
      "change any more. Use another build directory for ${refused}, or delete this one.")
  elseif(NOT "${ARGV1}" STREQUAL "CHECK_ONLY")
    set(${var}_FIXED "${${var}}" CACHE INTERNAL "${var} of the first run")
    set(${var}_TEXT "$CACHE{${var}}" CACHE INTERNAL "Text of the cache entry ${var} in the last good run")
  endif()
endfunction()

# kw_fixed_setting(<variable> [CHECK_ONLY])
#
# For a cache variable that decides about the compiler. project() looks for the
# compiler only in the first run of a build tree, so a later change would give
# a tree that is configured for one compiler and uses another. Refuse it.
#
# The value may come from the command line or, while the cache entry is empty, from
# a file (the default CPU of a board). A refusal puts the TEXT of the cache entry
# back, as the last good run left it: a value from the command line is forgotten and
# the tree stays usable, but an empty entry stays empty, so that a changed file is
# refused again and again and never becomes a choice of the user.
#
# CHECK_ONLY compares but does not record: before project() a value of the first
# run is not yet known to be right.
function(kw_fixed_setting var)
  if(DEFINED CACHE{${var}_FIXED} AND NOT "${${var}}" STREQUAL "$CACHE{${var}_FIXED}")
    set(refused "${${var}}")
    set_property(CACHE ${var} PROPERTY VALUE "$CACHE{${var}_TEXT}")
    message(STATUS "KW_OTHER_TREE: ${var}")            # one line, read by scripts/kwbuild.py
    message(FATAL_ERROR
      "This build tree was configured with ${var}=$CACHE{${var}_FIXED}, which cannot "
      "change any more. Use another build directory for ${refused}, or delete this one.")
  elseif(NOT "${ARGV1}" STREQUAL "CHECK_ONLY")
    set(${var}_FIXED "${${var}}" CACHE INTERNAL "${var} of the first run")
    set(${var}_TEXT "$CACHE{${var}}" CACHE INTERNAL "Text of the cache entry ${var} in the last good run")
  endif()
endfunction()

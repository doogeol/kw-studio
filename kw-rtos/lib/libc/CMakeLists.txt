# The string routines that kw-rtos needs, written for size. No C library is linked into a target image.
#   -fno-tree-loop-distribute-patterns  the compiler must not turn the loops back into calls of the functions
#                                       they implement
#   -fno-lto                            the compiler adds calls of memcpy() and memset() after link-time
#                                       optimisation has already thrown away what nobody called before
kw_component(libc
  SOURCES  string.c
  INCLUDES include
  TARGET_ONLY
  OPTIONS  -fno-tree-loop-distribute-patterns -fno-lto)

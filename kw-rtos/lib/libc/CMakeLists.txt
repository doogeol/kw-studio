# The string routines and number conversions that kw-rtos needs, written for size. No C library is linked into a target image.
#   -fno-tree-loop-distribute-patterns  the compiler must not turn the loops back into calls of the functions
#                                       they implement
#   -fno-lto                            the compiler adds calls of memcpy() and memset() after link-time
#                                       optimisation has already thrown away what nobody called before
#   loops                               memcpy() and its like: GCC leaves the loops as they are written, in the
#                                       registers that a function need not save. 512 bytes take 1,176 cycles with these
#                                       options on a Cortex-M0 and 1,564 without (tests/emu/test_string.py). Clang,
#                                       which only parses the sources of a CPU without its GCC, refuses them
set(loops)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
  set(loops -fno-ivopts -fno-tree-scev-cprop -fno-reorder-blocks)
endif()
kw_component(libc
  SOURCES  string.c stdlib.c
  INCLUDES include
  TARGET_ONLY
  OPTIONS  -fno-tree-loop-distribute-patterns ${loops} -fno-lto)

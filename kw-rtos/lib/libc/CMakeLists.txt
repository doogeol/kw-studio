# The string routines and number conversions that kw-rtos needs, written for size. No C library is linked into a target image.
#   -fno-tree-loop-distribute-patterns  the compiler must not turn the loops back into calls of the functions
#                                       they implement
#   -fno-lto                            the compiler adds calls of memcpy() and memset() after link-time
#                                       optimisation has already thrown away what nobody called before
#   loops                               memcpy() and its like: GCC leaves the loops as they are written, in the
#                                       registers that a function need not save. 512 bytes take 1,176 cycles with these
#                                       options on a Cortex-M0 and 1,564 without (tests/emu/test_string.py). Clang,
#                                       which only parses the sources of a CPU without its GCC, refuses them
# kw-rtos에 필요한 문자열 처리와 숫자 변환을 작게 구현한다. 타깃 이미지에 C 라이브러리를 링크하지 않는다.
# -fno-tree-loop-distribute-patterns로 컴파일러가 루프를 구현 대상 함수의 호출로 되돌리지 못하게 한다. 링크 시간 최적화가 호출되지
# 않은 함수를 제거한 뒤에도 컴파일러가 memcpy()와 memset() 호출을 추가하므로 -fno-lto를 쓴다. memcpy() 등의 루프는 GCC가 함수에서
# 저장할 필요 없는 레지스터를 써서 작성한 그대로 둔다. Cortex-M0에서 512바이트에 이 옵션을 쓰면 1,176사이클, 없으면 1,564사이클이
# 걸린다(tests/emu/test_string.py). GCC가 없는 CPU의 소스만 파싱하는 Clang은 이 옵션을 거부한다.
set(loops)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
  set(loops -fno-ivopts -fno-tree-scev-cprop -fno-reorder-blocks)
endif()
kw_component(libc
  SOURCES  string.c stdlib.c
  INCLUDES include
  TARGET_ONLY
  OPTIONS  -fno-tree-loop-distribute-patterns ${loops} -fno-lto)

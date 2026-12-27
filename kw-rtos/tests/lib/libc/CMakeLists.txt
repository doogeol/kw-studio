# libc_under_test.c compiles lib/libc and kw/heap_impl.h with the prefix kwl_ in front of every name. It alone sees the
# headers of lib/libc before those of the host.
# libc_under_test.c가 lib/libc와 kw/heap_impl.h의 모든 이름 앞에 kwl_을 붙여 컴파일한다. 이 파일만 호스트 헤더보다 먼저 lib/libc
# 헤더를 본다.
set_property(SOURCE libc_under_test.c PROPERTY COMPILE_OPTIONS
             -I${KW_ROOT}/lib/libc/include -fno-builtin)
kw_add_host_test(libc SOURCES test_libc.c libc_under_test.c)

# Negative control: strtol() has a wrong largest value and the heap does not open its lock. It has to be noticed.
# 음성 대조군에서 strtol()의 최댓값이 잘못됐고 힙은 잠금을 풀지 않는다. 반드시 감지해야 한다.
kw_add_host_test(libc_control SOURCES test_libc.c libc_under_test.c VARIANTS c01 EXPECT FAIL
                 COMPONENTS kernel arch arch_kernel arch_common soc DEFINES KWL_DEFECT)

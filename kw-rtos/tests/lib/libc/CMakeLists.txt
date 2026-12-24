# libc_under_test.c compiles lib/libc and kw/heap_impl.h with the prefix kwl_ in front of every name. It alone sees the
# headers of lib/libc before those of the host.
set_property(SOURCE libc_under_test.c PROPERTY COMPILE_OPTIONS
             -I${KW_ROOT}/lib/libc/include -I${KW_ROOT}/lib/posix/include -fno-builtin)
kw_add_host_test(libc SOURCES test_libc.c libc_under_test.c)

# Negative control: strtol() has a wrong largest value and the heap does not open its lock. It has to be noticed.
kw_add_host_test(libc_control SOURCES test_libc.c libc_under_test.c VARIANTS c01 EXPECT FAIL
                 COMPONENTS kernel arch arch_kernel arch_common soc DEFINES KWL_DEFECT)

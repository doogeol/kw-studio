# KW_TEST_POOL: for the areas that include kw_test_pool.h.
kw_add_host_test(kernel SOURCES test_kernel.c ${KW_TEST_POOL})
kw_add_host_test(ipc SOURCES test_ipc.c ${KW_TEST_POOL})
kw_add_host_test(sched SOURCES test_sched.c)

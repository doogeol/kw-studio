/* Host tests: one function for each test of the test plan. */
#ifndef TESTS_H
#define TESTS_H
void test_vectors(void);                /* T1  test_vectors.c */
void test_select(void);                 /* T2  test_select.c */
void test_limits(void);                 /* T3  test_image.c */
void test_paths(void);                  /* T4  test_flow.c, with the cases of test_stream.c */
void test_request(void);                /* T5  test_flow.c */
void test_emmc(void);                   /* T6  test_emmc.c */
void test_nor(void);                    /* T7  test_nor.c */
void test_order(void);                  /* T8  test_flow.c */
void test_ram(void);                    /* T9  test_image.c */
void test_watchdog(void);               /* T10 test_wdt.c */
void test_hooks(void);                  /* T11 test_hook.c */
void test_guards(void);                 /* T12 test_guard.c */
void test_nothing_through(void);        /* T13 test_guard.c */
void stream_cases(void);                /* test_stream.c */
#endif

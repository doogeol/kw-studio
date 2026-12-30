/* Host tests: one function for each test of the test plan.
 * 호스트 테스트 계획의 테스트마다 함수 하나를 둔다. */
#ifndef TESTS_H
#define TESTS_H
void test_vectors(void);                /* T1  test_vectors.c / T1은 test_vectors.c */
void test_select(void);                 /* T2  test_select.c / T2는 test_select.c */
void test_limits(void);                 /* T3  test_image.c / T3는 test_image.c */
void test_paths(void);                  /* T4  test_flow.c, with the cases of test_stream.c
                                         * T4는 test_flow.c와 test_stream.c의 사례 */
void test_request(void);                /* T5  test_flow.c / T5는 test_flow.c */
void test_emmc(void);                   /* T6  test_emmc.c / T6는 test_emmc.c */
void test_nor(void);                    /* T7  test_nor.c / T7은 test_nor.c */
void test_order(void);                  /* T8  test_flow.c / T8은 test_flow.c */
void test_ram(void);                    /* T9  test_image.c / T9는 test_image.c */
void test_watchdog(void);               /* T10 test_wdt.c / T10은 test_wdt.c */
void test_hooks(void);                  /* T11 test_hook.c / T11은 test_hook.c */
void test_guards(void);                 /* T12 test_guard.c / T12는 test_guard.c */
void test_nothing_through(void);        /* T13 test_guard.c / T13은 test_guard.c */
void stream_cases(void);                /* test_stream.c / test_stream.c의 테스트 */
void test_devices(void);                 /* T14 test_device.c */
void test_lifecycle(void);               /* T15 test_guard.c */
#endif

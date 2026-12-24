/* The one test harness of the host suites. An area is one executable: its tests, this harness and the objects
 * of a test set (kw_add_host_test() in cmake/kw_test.cmake). The text of a CHECK() is its identity in
 * tests/check-inventory.tsv: a check whose condition is changed or removed needs a line in the lists beside it. */
#ifndef KW_TEST_H
#define KW_TEST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kw/kw.h>

#define NCORES KW_CFG_NUM_CORES

extern int kw_test_checks, kw_test_failures;     /* changed only with atomic adds */

/* Counts a failed check, prints "  FAIL <file>:<line>: <condition>" and flushes. Any kw thread or ISR. */
void kw_test_fail(const char *file, int line, const char *condition);

/* Counts one check and reports it when cond is false; the test goes on. Any kw thread or ISR. */
#define CHECK(cond) do { \
        (void)__atomic_add_fetch(&kw_test_checks, 1, __ATOMIC_RELAXED); \
        if (!(cond)) \
            kw_test_fail(__FILE__, __LINE__, #cond); \
    } while (0)

/* The tests of one executable, in run order. Each area defines the table once:
 *     KW_TESTS_BEGIN
 *         KW_TEST(test_sem_timeout)
 *         KW_TEST_NAMED("test_sched_guarantee", test_guarantee)
 *     KW_TESTS_END
 * Test functions are static void f(void): one that is missing from the table is an unused function,
 * which -Werror refuses. */
struct kw_test {
    const char *name;
    void (*fn)(void);
};
extern const struct kw_test kw_tests[];
extern const unsigned kw_ntests;
#define KW_TESTS_BEGIN           const struct kw_test kw_tests[] = {
#define KW_TEST(fn)              { #fn, fn },
#define KW_TEST_NAMED(name, fn)  { name, fn },
#define KW_TESTS_END             }; const unsigned kw_ntests = sizeof(kw_tests) / sizeof(kw_tests[0]);

/* Called once by main() in the boot context of core 0: after kw_kernel_init(), before any core schedules. For what a
 * firmware does there, such as kw_dev_init(0). Weak default: nothing. */
void kw_test_boot(void);

/* Called once in the runner thread before the first test; it may block. Weak default: nothing. An area
 * defines it itself or gets the one of kw_test_pool.c. */
void kw_test_area_init(void);

extern kw_thread_t runner_thread;                /* thread "runner": priority 10, any core */

/* Stand-ins for symbols of the linker script (kw_test_image.c). __kw_build_id: 20 fixed bytes, the first four read as the
 * number 0x1d010203. The counters: an array that a test of kw/counters.h fills, zero at the start. */
#define KW_TEST_COUNTERS 8
extern const uint8_t __kw_build_id[20];
extern uint32_t __kw_cnt_start[KW_TEST_COUNTERS], __kw_cnt_end[];

#endif /* KW_TEST_H */

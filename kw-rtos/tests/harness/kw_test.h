/* The one test harness of the host suites. An area is one executable: its tests, this harness and the objects
 * of a test set (kw_add_host_test() in cmake/kw_test.cmake). The text of a CHECK() is its identity in
 * tests/check-inventory.tsv: a check whose condition is changed or removed needs a line in the lists beside it.
 * 호스트 테스트 모음이 공통으로 쓰는 실행 환경이다. 영역마다 해당 테스트, 이 실행 환경, 테스트 구성의 오브젝트를 합쳐 실행
 * 파일 하나를 만든다(cmake/kw_test.cmake의 kw_add_host_test()). tests/check-inventory.tsv에서 CHECK()의 텍스트가 식별자다.
 * 조건을 바꾸거나 삭제하면 옆에 있는 목록에 한 줄을 추가해야 한다. */
#ifndef KW_TEST_H
#define KW_TEST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kw/kw.h>

#define NCORES KW_CFG_NUM_CORES

extern int kw_test_checks, kw_test_failures;     /* changed only with atomic adds / 원자적 덧셈으로만 변경한다. */

/* Counts a failed check, prints "  FAIL <file>:<line>: <condition>" and flushes. Any kw thread or ISR.
 * 검사 실패를 세고 " FAIL <file>:<line>: <condition>"을 출력한 뒤 버퍼를 비운다. 모든 kw 스레드와 ISR에서 호출할 수 있다. */
void kw_test_fail(const char *file, int line, const char *condition);

/* Counts one check and reports it when cond is false; the test goes on. Any kw thread or ISR.
 * 검사 한 건을 세고 cond가 거짓이면 보고한다. 테스트는 계속한다. 모든 kw 스레드와 ISR에서 호출할 수 있다. */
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
 * which -Werror refuses.
 * 실행 파일 하나의 테스트를 실행 순서대로 둔다. 각 영역에서 KW_TESTS_BEGIN KW_TEST(test_sem_timeout)
 * KW_TEST_NAMED("test_sched_guarantee", test_guarantee) KW_TESTS_END 형식으로 테이블을 한 번 정의한다. 테스트 함수는 static
 * void f(void) 형태다. 테이블에서 빠지면 쓰지 않는 함수가 돼 -Werror에서 거부한다. */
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
 * firmware does there, such as kw_dev_init(0). Weak default: nothing.
 * 코어 0의 부트 문맥에서 main()이 한 번 호출한다. kw_kernel_init() 이후이며 어떤 코어도 스케줄링을 시작하기 전이다.
 * kw_dev_init(0)처럼 펌웨어가 그때 하는 일을 넣는다. weak 기본 구현은 아무 일도 하지 않는다. */
void kw_test_boot(void);

/* Called once in the runner thread before the first test; it may block. Weak default: nothing. An area
 * defines it itself or gets the one of kw_test_pool.c.
 * 첫 테스트 전에 실행 스레드에서 한 번 호출한다. 대기할 수 있다. weak 기본 구현은 아무 일도 하지 않는다. 영역에서 직접
 * 정의하거나 kw_test_pool.c의 구현을 받는다. */
void kw_test_area_init(void);

extern kw_thread_t runner_thread;                /* thread "runner": priority 10, any core
                                                  * "runner" 스레드는 우선순위가 10이며 어느 코어에서나 실행할 수 있다. */

/* Stand-ins for symbols of the linker script (kw_test_image.c). __kw_build_id: 20 fixed bytes, the first four read as the
 * number 0x1d010203. The counters: an array that a test of kw/counters.h fills, zero at the start.
 * 링커 스크립트 심벌의 대역이다(kw_test_image.c). __kw_build_id는 고정된 20바이트이며 처음 네 바이트를 읽으면 0x1d010203이다.
 * 카운터는 kw/counters.h의 테스트가 채우는 배열로 처음에는 0이다. */
#define KW_TEST_COUNTERS 8
extern const uint8_t __kw_build_id[20];
extern uint32_t __kw_cnt_start[KW_TEST_COUNTERS], __kw_cnt_end[];

#endif /* KW_TEST_H / KW_TEST_H 헤더 가드 */

/* Thread pool and completion semaphore shared by the tests of one executable. A header of its own, because
 * tests/kernel/test_sched.c has a static object called done. Link kw_test_pool.c when you include it.
 * 실행 파일 하나의 테스트들이 스레드 풀과 완료 세마포어를 공유한다. tests/kernel/test_sched.c에 done이라는 정적 객체가 있어
 * 별도 헤더로 뒀다. 이 파일을 포함하면 kw_test_pool.c도 링크한다. */
#ifndef KW_TEST_POOL_H
#define KW_TEST_POOL_H

#include "kw_test.h"

#define STACK_WORDS 256
#define MAX_THREADS 200

/* Pool entries are never used again: nthreads only grows.
 * 풀 항목은 다시 쓰지 않는다. nthreads는 증가만 한다. */
extern kw_thread_t threads[MAX_THREADS];
extern uint32_t stacks[MAX_THREADS][STACK_WORDS];
extern uint32_t nthreads;
extern kw_sem_t done;                            /* starts at 0, given once by every thread that is waited for
                                                  * 0으로 시작하며 기다리는 대상인 각 스레드가 한 번씩 준다. */

/* Creates the next pool thread. Prints a message and ends the program with status 2 when the pool is used up
 * or the creation fails. name, fn, arg, prio, affinity: as for kw_thread_create(). Returns the thread.
 * Runner thread.
 * 풀에서 다음 스레드를 만든다. 풀이 소진되거나 생성에 실패하면 메시지를 출력하고 상태 2로 프로그램을 끝낸다. name, fn, arg,
 * prio, affinity는 kw_thread_create()와 같다. 생성한 스레드를 반환한다. 실행 스레드에서 호출한다. */
kw_thread_t *spawn(const char *name, void (*fn)(void *), void *arg, uint8_t prio, uint32_t affinity);

/* n times CHECK(kw_sem_take(&done, 20000) == KW_OK). Runner thread.
 * 실행 스레드에서 CHECK(kw_sem_take(&done, 20000) == KW_OK)를 n번 수행한다. */
void wait_done(int n);

#endif /* KW_TEST_POOL_H / KW_TEST_POOL_H 헤더 가드 */

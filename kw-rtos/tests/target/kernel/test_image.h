/* What the test firmware of this directory shares: the end of a run. The runners are in tests/emu/kernel/.
 * 이 디렉터리의 테스트 펌웨어가 공유하는 실행 종료 처리다. 실행기는 tests/emu/kernel/에 있다. */
#ifndef TEST_IMAGE_H
#define TEST_IMAGE_H

#include "kw_internal.h"
#include "../test_host.h"

typedef uint32_t __attribute__((may_alias)) word_t;      /* a word of an object of any type / 타입에 관계없이 객체의 워드 하나 */

/* Ends the simulation with this exit code; the runner expects 0 unless it says otherwise. Any context.
 * 지정한 종료 코드로 시뮬레이션을 끝낸다. 달리 명시하지 않으면 실행기는 0을 기대한다. 모든 문맥에서 호출할 수 있다. */
static inline void __attribute__((noreturn)) finish(uint32_t code) { test_exit(code); }

/* The exit code of a fatal error is 0xF000 + its number.
 * 치명적 오류의 종료 코드는 0xF000 + 오류 번호다. */
#define FATAL_ENDS_THE_RUN \
    void kw_fatal_hook(int code, kw_thread_t *thread) { (void)thread; finish(0xF000u + (uint32_t)code); }

/* Behind a stack: what an image with FPU and stack guard needs so that the guard takes no more than its 128 bytes
 * (KW_CFG_MPU_STACK_GUARD in kw/kw_config.h).
 * FPU와 스택 가드가 있는 이미지에서 가드가 128바이트보다 더 차지하지 않도록 스택 뒤에 필요한 공간이다(kw/kw_config.h의
 * KW_CFG_MPU_STACK_GUARD). */
#define TEST_STACK __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)))

/* Device line that the runners pend. Nothing on the board owns it. A build for another machine gives its own number.
 * 실행기가 요청을 거는 장치 라인이다. 보드에서는 아무도 쓰지 않는다. 다른 장비용 빌드에서는 자체 번호를 지정한다. */
#ifndef TEST_LINE
#define TEST_LINE 3u
#endif

/* A fault of the calling thread: a store where nothing is, or, on a machine that lets such an access pass, an undefined
 * instruction.
 * 호출 스레드에서 폴트를 일으킨다. 매핑되지 않은 주소에 쓰거나, 이런 접근을 허용하는 머신에서는 정의되지 않은 명령어를
 * 실행한다. */
#ifdef TEST_NO_BUS_ERRORS
#define TEST_CRASH() __asm volatile("udf #0")
#else
#define TEST_CRASH() (*(volatile uint32_t *)0x70000000u = 1u)
#endif

#endif /* TEST_IMAGE_H / TEST_IMAGE_H 끝 */

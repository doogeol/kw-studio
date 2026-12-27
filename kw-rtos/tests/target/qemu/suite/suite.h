/* Included before every source of a kernel suite that runs as firmware. The suites ask the simulated cores of the host for
 * interrupts; here a line of the chip that nobody uses is pended by software.
 * 펌웨어로 실행할 커널 테스트 모음의 모든 소스보다 먼저 포함한다. 호스트에서 모의 코어에 인터럽트를 요청하던 것을 여기서는
 * 칩의 미사용 라인에 소프트웨어로 요청한다. */
#ifndef SUITE_H
#define SUITE_H

#ifndef __ASSEMBLER__
#include <stdint.h>

/* Ends the run. status 0: good. Any context.
 * 실행을 끝낸다. status가 0이면 정상이다. 모든 문맥에서 호출할 수 있다. */
void exit(int status) __attribute__((noreturn));
/* Of <string.h>, which the library of the firmware does not have.
 * 펌웨어 라이브러리에 없는 <string.h>의 기능. */
char *strstr(const char *text, const char *part);
/* No environment: NULL.
 * 환경 변수가 없으므로 NULL을 반환한다. */
char *getenv(const char *name);
/* Runs fn(arg) in an interrupt handler of core `core`, which is 0, before it returns. Thread, interrupts enabled.
 * 복귀 전에 `core`(0)의 인터럽트 핸들러에서 fn(arg)를 실행한다. 인터럽트를 켠 스레드에서 호출한다. */
void kw_sim_isr(uint32_t core, void (*fn)(void *arg), void *arg);
/* A suite may define it: kw_fatal_hook(code) has been called. 0: the run ends; else the suite expected it, and the call
 * returns. Any context; it must not call the kernel.
 * 테스트 모음이 정의할 수 있다. kw_fatal_hook(code)가 호출됐음을 알린다. 0이면 실행을 끝내고 그 외에는 예상한 호출이므로
 * 복귀한다. 모든 문맥에서 호출할 수 있으나 커널을 호출하면 안 된다. */
int suite_fatal(int code);
#endif

#endif

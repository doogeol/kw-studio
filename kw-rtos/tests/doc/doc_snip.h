/* The frame around the example programs of the documentation (tests/doc/snip/). An example defines doc_main(); it prints with
 * doc_print() what the page shows, and the build compares it. One source runs on the host simulation, on scripts/kwemu and on
 * QEMU.
 * 문서 예제 프로그램(tests/doc/snip/)의 공통 코드다. 예제에서 doc_main()을 정의하고 doc_print()로 페이지에 나온 내용을
 * 출력하면 빌드에서 비교한다. 소스 하나로 호스트 시뮬레이션, scripts/kwemu, QEMU에서 실행한다. */
#ifndef DOC_SNIP_H
#define DOC_SNIP_H

#include <kw/kw.h>

/* Priority of the thread that runs doc_main(); an example gives its threads numbers from 1 to 6.
 * doc_main()을 실행할 스레드의 우선순위다. 예제의 스레드에는 1~6의 번호를 준다. */
#define DOC_PRIO 3

/* The example. Runs in the thread "main": priority DOC_PRIO, every core allowed. The program ends when it returns.
 * 예제 코드다. 우선순위가 DOC_PRIO이고 모든 코어에서 실행 가능한 "main" 스레드에서 실행한다. 반환하면 프로그램이 끝난다. */
void doc_main(void);
/* The conversions of kw/fmt.h, where %u is right for uint32_t on every CPU; so the compiler does not check them. Thread
 * context.
 * kw/fmt.h의 변환을 쓴다. 모든 CPU에서 uint32_t에 %u가 맞으므로 컴파일러가 검사하지 않는다. 스레드 문맥에서 쓴다. */
void doc_print(const char *fmt, ...);
/* Runs fn(arg) in an interrupt handler, the tick of the core that keeps the time, and returns when it has run: the place of
 * a device interrupt in an example. Thread context.
 * 시간을 관리하는 코어의 틱 인터럽트 핸들러에서 fn(arg)를 실행한 뒤 반환한다. 예제에서 장치 인터럽트를 대신한다. 스레드
 * 문맥에서 호출한다. */
void doc_interrupt(void (*fn)(void *), void *arg);

#endif /* DOC_SNIP_H / DOC_SNIP_H 헤더 가드 */

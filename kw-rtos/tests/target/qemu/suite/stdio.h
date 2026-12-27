/* The few things that the kernel suites of tests/kernel take from the C library of the host, for test firmware: suite.c.
 * 테스트 펌웨어 suite.c를 위해 tests/kernel의 커널 테스트 모음이 호스트 C 라이브러리에서 쓰는 몇 가지 기능을 제공한다. */
#ifndef SUITE_STDIO_H
#define SUITE_STDIO_H

#define stdout 0
#define fflush(stream) ((void)(stream))

/* To the console of the program that runs the test (test_host.h), by kw_vfmt(). No format attribute: a uint32_t is a long
 * here and an int on the host, and the suites print both with %u. Any context.
 * kw_vfmt()로 테스트 실행 프로그램의 콘솔(test_host.h)에 출력한다. uint32_t가 여기서는 long이고 호스트에서는 int인데 테스트
 * 모음이 둘 다 %u로 출력하므로 format 속성은 쓰지 않는다. 모든 문맥에서 호출할 수 있다. */
int printf(const char *format, ...);

#endif

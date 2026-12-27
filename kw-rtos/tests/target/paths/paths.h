/* What paths.c and module.c share: the list of the measured calls.
 * paths.c와 module.c가 공유하는 측정 대상 호출 목록. */
#ifndef PATHS_H
#define PATHS_H

#include <stdint.h>

/* One row of tests/emu/paths/budgets.tsv. The runner reads these from RAM.
 * tests/emu/paths/budgets.tsv의 한 행이다. 실행기가 RAM에서 읽는다. */
struct path {
    const char *name;
    void (*before)(void);               /* prepares it, or NULL / 준비 함수 또는 NULL */
    void (*run)(void);                  /* the call and nothing else: PATH() / PATH()로 지정한 호출만 실행한다 */
    int (*after)(void);                 /* 1: the call has done its work / 1이면 호출이 작업을 완료했다 */
};

/* A function around the measured code. It has nothing but the code, so its first instruction behind a PUSH and its last one
 * before the return are the window. The barrier keeps the compiler from leaving with a jump into what it calls last.
 * 측정 코드를 감싸는 함수다. 그 코드만 들어 있으므로 PUSH 뒤의 첫 명령부터 복귀 직전의 마지막 명령까지 측정한다. 배리어는
 * 컴파일러가 마지막 호출 대상으로 바로 분기해 함수를 끝내지 못하게 한다. */
#define PATH(name, code) \
    static __attribute__((noinline, noclone)) void name(void) { code; __asm volatile("" : : : "memory"); }

/* Adds the rows of a module to those of the firmware. They must stay where they are. Thread.
 * 모듈의 행을 펌웨어의 행에 추가한다. 행의 위치는 유지해야 한다. 스레드에서 호출한다. */
void path_add(const struct path *more, uint32_t count);

/* Has `end` called behind the last measurement, by the thread of the firmware; closed: the address of a register that is closed to
 * DMA. 0: good. Thread.
 * 마지막 측정 뒤에 펌웨어 스레드가 `end`를 호출하게 한다. closed는 DMA 접근이 금지된 레지스터 주소다. 0이면 정상이다.
 * 스레드에서 호출한다. */
void path_at_end(int (*end)(uint32_t closed));

/* Returns when the UART has sent 16 bytes: its FIFO is empty. Thread.
 * UART가 16바이트를 전송해 FIFO가 비면 복귀한다. 스레드에서 호출한다. */
void path_wait_serial(void);

#endif /* PATHS_H / PATHS_H 끝 */

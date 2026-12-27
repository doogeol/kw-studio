/* Code that no C compiler writes: patterns in registers over a call, and an instruction that does not exist (port_ctx.c).
 * C 컴파일러가 생성하지 않는 코드다. 함수 호출 전후의 레지스터 패턴과 존재하지 않는 명령을 다룬다(port_ctx.c). */
#ifndef PORT_CTX_H
#define PORT_CTX_H
#include <stdint.h>

#define PORT_CTX_WORDS 16u      /* of a pattern; what a CPU has no register for is not used
                                 * 패턴의 크기다. CPU에 해당 레지스터가 없으면 그 부분은 쓰지 않는다. */

/* Loads every callee-saved register of the integer unit with a word of `pattern`, calls step() and compares. 1: every register
 * came back. Thread.
 * 피호출자가 보존해야 하는 정수 레지스터마다 pattern의 워드 하나를 넣고 step()을 호출한 뒤 비교한다. 모두 복원됐으면 1이다.
 * 스레드에서 호출한다. */
int port_ctx_held(const uint32_t *pattern, void (*step)(void));
/* The same with the callee-saved registers of the FPU, s16 to s31. For KW_CFG_FPU=1. Thread.
 * KW_CFG_FPU=1일 때 FPU에서 피호출자가 보존할 s16~s31에 같은 검사를 한다. 스레드에서 호출한다. */
int port_ctx_fpu_held(const uint32_t *pattern, void (*step)(void));
/* Its first instruction is undefined on every CPU of the architecture. Does not return.
 * 첫 명령이 해당 아키텍처의 모든 CPU에서 정의되지 않는다. 반환하지 않는다. */
void port_ctx_undefined(void);

#endif /* PORT_CTX_H / PORT_CTX_H 헤더 가드 */

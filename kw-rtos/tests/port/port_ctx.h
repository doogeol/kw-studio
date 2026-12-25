/* Code that no C compiler writes: patterns in registers over a call, and an instruction that does not exist (port_ctx.c). */
#ifndef PORT_CTX_H
#define PORT_CTX_H
#include <stdint.h>

#define PORT_CTX_WORDS 16u      /* of a pattern; what a CPU has no register for is not used */

/* Loads every callee-saved register of the integer unit with a word of `pattern`, calls step() and compares. 1: every register
 * came back. Thread. */
int port_ctx_held(const uint32_t *pattern, void (*step)(void));
/* The same with the callee-saved registers of the FPU, s16 to s31. For KW_CFG_FPU=1. Thread. */
int port_ctx_fpu_held(const uint32_t *pattern, void (*step)(void));
/* Its first instruction is undefined on every CPU of the architecture. Does not return. */
void port_ctx_undefined(void);

#endif /* PORT_CTX_H */

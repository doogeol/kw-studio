/* What the test firmware of this directory shares: the end of a run. The runners are in tests/emu/kernel/. */
#ifndef TEST_IMAGE_H
#define TEST_IMAGE_H

#include "kw_internal.h"
#include "../test_host.h"

typedef uint32_t __attribute__((may_alias)) word_t;      /* a word of an object of any type */

/* Ends the simulation with this exit code; the runner expects 0 unless it says otherwise. Any context. */
static inline void __attribute__((noreturn)) finish(uint32_t code) { test_exit(code); }

/* The exit code of a fatal error is 0xF000 + its number. */
#define FATAL_ENDS_THE_RUN \
    void kw_fatal_hook(int code, kw_thread_t *thread) { (void)thread; finish(0xF000u + (uint32_t)code); }

/* Behind a stack: what an image with FPU and stack guard needs so that the guard takes no more than its 128 bytes
 * (KW_CFG_MPU_STACK_GUARD in kw/kw_config.h). */
#define TEST_STACK __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)))

/* Device line that the runners pend. Nothing on the board owns it. A build for another machine gives its own number. */
#ifndef TEST_LINE
#define TEST_LINE 3u
#endif

/* A fault of the calling thread: a store where nothing is, or, on a machine that lets such an access pass, an undefined
 * instruction. */
#ifdef TEST_NO_BUS_ERRORS
#define TEST_CRASH() __asm volatile("udf #0")
#else
#define TEST_CRASH() (*(volatile uint32_t *)0x70000000u = 1u)
#endif

#endif /* TEST_IMAGE_H */

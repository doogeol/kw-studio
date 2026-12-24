/* What the test firmware of this directory shares: the end of a run. The runners are in tests/emu/kernel/. */
#ifndef TEST_IMAGE_H
#define TEST_IMAGE_H

#include "kw_internal.h"

/* Ends the simulation with this exit code; the runner expects 0 unless it says otherwise. Any context. */
static inline void __attribute__((noreturn)) finish(uint32_t code)
{
    *(volatile uint32_t *)(KW_SOC_CONSOLE_ADDR + 4) = code;
    for (;;) { }
}

/* The exit code of a fatal error is 0xF000 + its number. */
#define FATAL_ENDS_THE_RUN \
    void kw_fatal_hook(int code, kw_thread_t *thread) { (void)thread; finish(0xF000u + (uint32_t)code); }

/* Device line that the runners pend. Nothing on the board owns it. */
#define TEST_LINE 3u

#endif /* TEST_IMAGE_H */

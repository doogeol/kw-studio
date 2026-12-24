/* Included before every source of a kernel suite that runs as firmware. The suites ask the simulated cores of the host for
 * interrupts; here a line of the chip that nobody uses is pended by software. */
#ifndef SUITE_H
#define SUITE_H

#ifndef __ASSEMBLER__
#include <stdint.h>

/* Ends the run. status 0: good. Any context. */
void exit(int status) __attribute__((noreturn));
/* Of <string.h>, which the library of the firmware does not have. */
char *strstr(const char *text, const char *part);
/* No environment: NULL. */
char *getenv(const char *name);
/* Runs fn(arg) in an interrupt handler of core `core`, which is 0, before it returns. Thread, interrupts enabled. */
void kw_sim_isr(uint32_t core, void (*fn)(void *arg), void *arg);
/* A suite may define it: kw_fatal_hook(code) has been called. 0: the run ends; else the suite expected it, and the call
 * returns. Any context; it must not call the kernel. */
int suite_fatal(int code);
#endif

#endif

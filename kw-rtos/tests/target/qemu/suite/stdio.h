/* The few things that the kernel suites of tests/kernel take from the C library of the host, for test firmware: suite.c. */
#ifndef SUITE_STDIO_H
#define SUITE_STDIO_H

#define stdout 0
#define fflush(stream) ((void)(stream))

/* To the console of the program that runs the test (test_host.h), by kw_vfmt(). No format attribute: a uint32_t is a long
 * here and an int on the host, and the suites print both with %u. Any context. */
int printf(const char *format, ...);

#endif

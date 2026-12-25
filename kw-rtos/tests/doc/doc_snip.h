/* The frame around the example programs of the documentation (tests/doc/snip/). An example defines doc_main(); it prints with
 * doc_print() what the page shows, and the build compares it. One source runs on the host simulation, on scripts/kwemu and on
 * QEMU. */
#ifndef DOC_SNIP_H
#define DOC_SNIP_H

#include <kw/kw.h>

/* Priority of the thread that runs doc_main(); an example gives its threads numbers from 1 to 6. */
#define DOC_PRIO 3

/* The example. Runs in the thread "main": priority DOC_PRIO, every core allowed. The program ends when it returns. */
void doc_main(void);
/* The conversions of kw/fmt.h, where %u is right for uint32_t on every CPU; so the compiler does not check them. Thread
 * context. */
void doc_print(const char *fmt, ...);
/* Runs fn(arg) in an interrupt handler, the tick of the core that keeps the time, and returns when it has run: the place of
 * a device interrupt in an example. Thread context. */
void doc_interrupt(void (*fn)(void *), void *arg);

#endif /* DOC_SNIP_H */

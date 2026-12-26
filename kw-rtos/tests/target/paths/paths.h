/* What paths.c and module.c share: the list of the measured calls. */
#ifndef PATHS_H
#define PATHS_H

#include <stdint.h>

/* One row of tests/emu/paths/budgets.tsv. The runner reads these from RAM. */
struct path {
    const char *name;
    void (*before)(void);               /* prepares it, or NULL */
    void (*run)(void);                  /* the call and nothing else: PATH() */
    int (*after)(void);                 /* 1: the call has done its work */
};

/* A function around the measured code. It has nothing but the code, so its first instruction behind a PUSH and its last one
 * before the return are the window. The barrier keeps the compiler from leaving with a jump into what it calls last. */
#define PATH(name, code) \
    static __attribute__((noinline, noclone)) void name(void) { code; __asm volatile("" : : : "memory"); }

/* Adds the rows of a module to those of the firmware. They must stay where they are. Thread. */
void path_add(const struct path *more, uint32_t count);

/* Has `end` called behind the last measurement, by the thread of the firmware; closed: the address of a register that is closed to
 * DMA. 0: good. Thread. */
void path_at_end(int (*end)(uint32_t closed));

/* Returns when the UART has sent 16 bytes: its FIFO is empty. Thread. */
void path_wait_serial(void);

#endif /* PATHS_H */

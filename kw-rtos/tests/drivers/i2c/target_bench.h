/* The other controller of the bus for the deterministic tests of the target role: one host thread, virtual time. While the
 * clock is held the test is asked what happens now, so every hold ends in the way that the test has chosen. */
#ifndef TARGET_BENCH_H
#define TARGET_BENCH_H

#include "i2c_world.h"
#include "kw_stub_kernel.h"

/* A failed check ends the program: in a long random run the first one is the one that says something. */
#undef CHECK
#define CHECK(c) do { checks++; if (!(c)) { failures++; bench_stop(__FILE__, __LINE__, #c); } } while (0)
void bench_stop(const char *file, int line, const char *what);

#define DATA (i2c0_data())
/* The clock is held for the driver: called until it is not. NULL: nobody expects a hold. */
extern void (*bench_on_hold)(void);
extern int bench_broken;                            /* the exchange was ended by bench_error() inside a hold */

/* Power-on state, the devices are up. prefetch, auto_ack: as in struct xi2c_model. */
void bench_reset(int prefetch, int auto_ack);
/* The commands of the other controller; each returns when it is done and the driver has served its interrupts. */
int  bench_start(uint32_t addr, int read);          /* 1 = acknowledged */
int  bench_write(uint32_t byte);                    /* 1 = acknowledged */
int  bench_read(int ack);                           /* the byte */
void bench_stop_condition(void);
void bench_error(void);                             /* START or STOP inside a byte; also from bench_on_hold */
void bench_pass_ms(uint32_t ms);                    /* lets time pass */
uint32_t rnd(void);

/* A write and a read as whole exchanges, for the directed cases. buf: the bytes; returns how many were acknowledged, for
 * bench_get() 0 if the address was refused, else n. stop: STOP at the end, else the next START is a repeated one. */
int bench_put(uint32_t addr, const void *buf, int n, int stop);
int bench_get(uint32_t addr, uint8_t *buf, int n);

#endif /* TARGET_BENCH_H */

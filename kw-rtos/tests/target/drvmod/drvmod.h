/* What the test firmware drvmod offers to the program pair.c: what its two threads shall do, and a place for their results. */
#ifndef DRVMOD_H
#define DRVMOD_H

#include <stdint.h>

/* A later order lets more threads end, so an order that a thread has missed does no harm. */
enum {
    DRVMOD_USE,                 /* both threads take a reference and use the device all the time */
    DRVMOD_HOLD,                /* both keep their reference and leave the device alone */
    DRVMOD_ONE_LEAVES,          /* thread 0 gives its reference back and ends, thread 1 uses the device */
    DRVMOD_END                  /* thread 1 ends, too */
};

/* The order that holds now. Any context. */
int drvmod_order(void);
/* Thread `who` (0 or 1) has done something with the device, with this result (KW_OK or an error of kw/kw_err.h). Thread. */
void drvmod_count(uint32_t who, int result);

#endif /* DRVMOD_H */

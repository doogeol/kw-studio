/* Clock controller of the bus tests, see bindings/clock/simclk.json. */
#ifndef SIMCLK_H
#define SIMCLK_H

#include <stdint.h>

extern int simclk_on[4];        /* enables of clocks 0 to 3 minus their disables; below 0: a disable too many */
extern int simclk_fail;         /* what the next enables return; KW_OK: they work */

#endif /* SIMCLK_H */

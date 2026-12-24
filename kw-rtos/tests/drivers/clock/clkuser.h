/* The test device "kw,sim-clkuser": probe() and resume() switch its clock on, suspend() switches it off. */
#ifndef CLKUSER_H
#define CLKUSER_H

#include <kw/device.h>

extern int clkuser_on;                          /* 0, the default: the device leaves its clock alone */
extern void (*clkuser_handler)(void);           /* what the interrupt handler of the device calls */

#endif /* CLKUSER_H */

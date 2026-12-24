/* Shared by the two drivers and the test: interrupts that each driver has served. */
#ifndef PORTS_H
#define PORTS_H

#include <stdint.h>

extern uint32_t ptnear_interrupts, ptfar_interrupts;

#endif /* PORTS_H */

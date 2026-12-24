/* Between the two files of the module tmod. */
#ifndef TMOD_H
#define TMOD_H
#include "fwapi.h"
struct tmod_big { uint32_t v[64]; };
uint32_t tmod_switch(uint32_t x);
struct tmod_big tmod_make(uint32_t seed);
uint32_t tmod_sum(const struct tmod_big *p);
int nowhere_fn(int x) __attribute__((weak));     /* in no firmware and in no key file */
#endif /* TMOD_H */

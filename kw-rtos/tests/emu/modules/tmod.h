/* Between the two files of the module tmod.
 * tmod 모듈의 두 파일이 공유하는 내용이다. */
#ifndef TMOD_H
#define TMOD_H
#include "fwapi.h"
struct tmod_big { uint32_t v[64]; };
uint32_t tmod_switch(uint32_t x);
struct tmod_big tmod_make(uint32_t seed);
uint32_t tmod_sum(const struct tmod_big *p);
int nowhere_fn(int x) __attribute__((weak));     /* in no firmware and in no key file / 어느 펌웨어나 키 파일에도 없다. */
#endif /* TMOD_H / TMOD_H 헤더 가드 */

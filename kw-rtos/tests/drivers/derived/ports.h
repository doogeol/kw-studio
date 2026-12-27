/* Shared by the two drivers and the test: interrupts that each driver has served.
 * 각 드라이버가 처리한 인터럽트를 두 드라이버와 테스트가 공유한다. */
#ifndef PORTS_H
#define PORTS_H

#include <stdint.h>

extern uint32_t ptnear_interrupts, ptfar_interrupts;

#endif /* PORTS_H / PORTS_H 헤더 가드 끝 */

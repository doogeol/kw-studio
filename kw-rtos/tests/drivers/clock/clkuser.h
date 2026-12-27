/* The test device "kw,sim-clkuser": probe() and resume() switch its clock on, suspend() switches it off.
 * 테스트 장치 "kw,sim-clkuser"는 probe()와 resume()에서 클록을 켜고 suspend()에서 끈다. */
#ifndef CLKUSER_H
#define CLKUSER_H

#include <kw/device.h>

extern int clkuser_on;                          /* 0, the default: the device leaves its clock alone
                                                 * 기본값 0이면 장치가 클록을 그대로 둔다. */
extern void (*clkuser_handler)(void);           /* what the interrupt handler of the device calls
                                                 * 장치의 인터럽트 핸들러가 호출하는 함수 */

#endif /* CLKUSER_H / CLKUSER_H 헤더 가드 끝 */

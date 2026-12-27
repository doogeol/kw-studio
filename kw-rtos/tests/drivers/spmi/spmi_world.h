/* What the two suites of class spmi share: the simulated bus with its slaves, and the cases that hold on the kernel
 * stand-in (test_spmi.c) and on the real kernel (test_spmi_kernel.c).
 * spmi 클래스의 두 테스트 모음이 공유하는 시뮬레이션 버스와 슬레이브, 커널 대역(test_spmi.c)과 실제 커널(test_spmi_kernel.c)
 * 양쪽에서 실행하는 케이스다. */
#ifndef SPMI_WORLD_H
#define SPMI_WORLD_H

#include <stdio.h>
#include <string.h>
#include <kw/drivers/spmi.h>
#include "devicetree_generated.h"
#include "../i2c/simclk.h"
#include "spmi/xspmi.h"
#include "xspmi_model.h"
#include "kw_sim_bus.h"

#ifdef SPMI_ON_KERNEL
#include "kw_test_pool.h"
#else
extern int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#endif

#define BUS     ((const struct kw_device *)&kw_dev_spmi0)

extern struct xspmi_model hw;
extern struct spmi_bus_model wires;
extern struct spmi_slave *s3, *s5, *s6, *s7;    /* numbers 3 and 7: version 2.0, in group 9; 5 and 6: version 1.0
                                                 * 번호 3과 7은 버전 2.0이고 그룹 9에 속한다. 5와 6은 버전 1.0이다. */
extern uint32_t clockless;                      /* register accesses of spmi0 while its clock was off
                                                 * 클록이 꺼진 동안 spmi0의 레지스터 접근 횟수 */

static inline struct xspmi_data *spmi0_data(void) { return kw_dev_spmi0.data; }

/* Power-on state of the bus and its slaves. Nothing else runs.
 * 버스와 슬레이브를 전원 켠 직후 상태로 둔다. 다른 것은 실행되지 않는다. */
void world_power_on(void);
/* The sequences since the last call as text: per sequence the command byte, "/" and the number of the slave, "g" for a
 * group, "@" and the address if it has one.
 * 마지막 호출 이후의 시퀀스를 텍스트로 표시한다. 시퀀스마다 명령 바이트, "/"와 슬레이브 번호를 넣고 그룹이면 "g", 주소가
 * 있으면 "@"와 주소를 넣는다. */
const char *world_trace(void);

/* Runs the cases that both suites have. Device spmi0 is ready.
 * 두 모음에 공통인 케이스를 실행한다. spmi0 장치가 준비된 상태다. */
void spmi_cases(void);

#endif /* SPMI_WORLD_H / SPMI_WORLD_H 헤더 가드 끝 */

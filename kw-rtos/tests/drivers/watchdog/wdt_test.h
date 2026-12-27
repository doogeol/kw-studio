/* What the programs of the watchdog tests share: the chip with its models, and the helper device.
 * watchdog 테스트 프로그램이 함께 쓰는 칩과 모델, 도우미 장치 */
#ifndef WDT_TEST_H
#define WDT_TEST_H

#include "clk_reg_model.h"
#include "clock/clk_reg.h"
#include "devicetree_generated.h"
#include "kw_sim_bus.h"
#include "watchdog/xwdt.h"
#include "xwdt_model.h"
#include <kw/boot.h>
#include <kw/drivers/clock.h>
#include <kw/drivers/watchdog.h>

#define WDT     (&kw_dev_wdt0)
#define GATE    0x10u, 2u
#define COUNT_OF_CLOCK (((const struct clk_reg_data *)kw_dev_clkc.data)->count[2])
#define REG(off) kw_regfile_get(&hw.f, off)

extern struct clk_reg_model clk;
extern struct xwdt_model hw;

/* Puts the chip after power-on on the empty bus. boot_ms: the watchdog runs already, with this time-out; 0: it does not.
 * 전원을 켠 직후의 칩을 빈 버스에 배치한다. boot_ms는 이미 실행 중인 watchdog의 타임아웃이다. 0이면 실행 중이 아니다. */
void chip_reset(int stoppable, uint32_t boot_ms);
/* No device is probed and no driver has kept anything.
 * 어느 장치도 probe하지 않았고 드라이버에도 남은 상태가 없다. */
void devices_reset(void);

/* The helper device: ticks that its probe() sleeps; feeds of its handler and how many of them were refused.
 * 도우미 장치의 probe()가 잠드는 틱 수, 핸들러의 갱신 횟수와 그중 거부된 횟수 */
extern uint32_t help_sleep, help_feeds, help_refused;

/* The information block and the trial, as the component boot would report them.
 * boot 구성 요소가 보고하는 형식의 정보 블록과 시험 부팅 정보 */
extern int trial;
extern struct kw_boot_info boot_info;

#endif /* WDT_TEST_H / WDT_TEST_H 헤더 가드 */

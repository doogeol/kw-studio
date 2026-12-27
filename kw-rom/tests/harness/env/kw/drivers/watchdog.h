/* Host tests: a layer over include/kw/drivers/watchdog.h. The watchdog of these tests is a setting (struct wdt) and has no
 * registers: every service and every start is a call of the harness, whatever watchdog the board under test has.
 * 호스트 테스트에서 include/kw/drivers/watchdog.h 위에 놓는 계층이다. 이 테스트의 watchdog은 설정(struct wdt)으로 레지스터가
 * 없다. 대상 보드의 watchdog 종류와 무관하게 모든 갱신과 시작은 하네스를 호출한다. */
#ifndef KW_TEST_WATCHDOG_H
#define KW_TEST_WATCHDOG_H
#include_next <kw/drivers/watchdog.h>

void t_wdt_feed(void);
int  t_wdt_arm(uint32_t s);
#define kw_wdt_feed()  t_wdt_feed()
#define kw_wdt_arm(s)  t_wdt_arm(s)
#endif

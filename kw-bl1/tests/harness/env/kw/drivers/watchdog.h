/* kw-bl1 host tests: the watchdog as BL1 calls it, behind the real header. Serving it also is the clock of the device models,
 * which charges the time that passes without a register access to the function that spends it. So kw_wdt_feed() has to be a
 * macro: __func__ is then the caller. Without T_SHIPPED there is a watchdog that can be started (options.h).
 * kw-bl1 호스트 테스트에서 BL1이 호출하는 워치독을 실제 헤더 뒤에 둔다. 워치독 서비스는 장치 모델의 시계 역할도 한다. 레지스터
 * 접근 없이 지난 시간은 그 시간을 쓴 함수에 합산한다. 따라서 __func__가 호출자 이름이 되도록 kw_wdt_feed()를 매크로로 둬야
 * 한다. T_SHIPPED가 없으면 시작할 수 있는 워치독을 제공한다(options.h). */
#ifndef T_WATCHDOG_H
#define T_WATCHDOG_H
#include_next <kw/drivers/watchdog.h>
void t_wdt_feed(const char *function);
#define kw_wdt_feed()            t_wdt_feed(__func__)
#ifndef T_SHIPPED
int  t_wdt_arm(uint32_t seconds);
#define kw_wdt_arm(s)            t_wdt_arm(s)
#endif
#endif

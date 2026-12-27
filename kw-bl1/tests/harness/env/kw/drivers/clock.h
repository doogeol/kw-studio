/* kw-bl1 host tests: the clock controller as BL1 calls it, behind the real header. Without T_SHIPPED a variable says whether
 * the board has one (options.h).
 * kw-bl1 호스트 테스트에서 BL1이 호출하는 클록 컨트롤러를 실제 헤더 뒤에 둔다. T_SHIPPED가 없으면 보드에 클록 컨트롤러가
 * 있는지를 변수로 정한다(options.h). */
#ifndef T_CLOCK_H
#define T_CLOCK_H
#include_next <kw/drivers/clock.h>
#ifndef T_SHIPPED
#include "options.h"
#define kw_clock_init()          (t_opt.pll ? kw_clock_init() : 0u)
#endif
#endif

/* kw-bl1 host tests: the build options of BL1 as variables, so one program can sweep them instead of being compiled
 * for every combination. The other headers of this directory put them in the place of the constants.
 *
 * With T_SHIPPED nothing is replaced: the sources see exactly the numbers of soc/ and boards/, and t_opt only tells
 * the tests what these are.
 * kw-bl1 호스트 테스트에서는 조합마다 다시 컴파일하지 않고 한 프로그램으로 모두 시험할 수 있게 BL1 빌드 옵션을 변수로 둔다. 이
 * 디렉터리의 다른 헤더들이 상수를 이 변수들로 대체한다. T_SHIPPED가 있으면 아무것도 대체하지 않는다. 소스는 soc/와 boards/의
 * 수치를 그대로 쓰고 t_opt는 테스트에 그 값만 알려 준다. */
#ifndef T_OPTIONS_H
#define T_OPTIONS_H
#include <stdint.h>

struct t_opt {
    /* the media (KW_DT_BOOT_*), the options (KW_CFG_BL1_*) and the identity of the board
     * 매체(KW_DT_BOOT_*), 옵션(KW_CFG_BL1_*), 보드 식별 정보 */
    uint32_t emmc, nor, stream, trials, trial_wdt_s, rounds, reliable, version, board_id, board_medium;
    /* the chip
     * 칩 */
    uint32_t code_base;                 /* first address of code RAM / 코드 RAM의 첫 주소 */
    /* hooks
     * 훅 */
    uint32_t floor;                     /* what bl1_floor() returns / bl1_floor()의 반환값 */
    uint32_t pll;                       /* 1: kw_clock_init() is the real one, drivers/clock/clkc.c
                                         * 1이면 kw_clock_init()은 drivers/clock/clkc.c의 실제 함수다. */
    uint32_t pll_lock_polls;            /* the clock controller reports "locked" at this poll
                                         * 클록 컨트롤러가 이 폴링에서 "잠김"을 알린다. */
    uint32_t wdt_present;               /* 0: the chip has no watchdog, kw_wdt_arm() does nothing
                                         * 0이면 칩에 워치독이 없고 kw_wdt_arm()은 아무것도 하지 않는다. */
    uint32_t wdt_running;               /* 1: it already runs when BL1 starts / 1이면 BL1이 시작할 때 이미 실행 중이다. */
    uint32_t sig_result;                /* what bl1_sig_check() returns: 0 = accept
                                         * bl1_sig_check()의 반환값이다. 0이면 허용한다. */
};
extern struct t_opt t_opt;
extern uint32_t t_sig_required;         /* KW_CFG_BL1_SIG_REQUIRED: a plain name, because an #if of kw/bl1.h reads it too (as 0)
                                         * kw/bl1.h의 #if에서도 0으로 읽으므로 KW_CFG_BL1_SIG_REQUIRED는 단순한 이름을 쓴다. */
#endif

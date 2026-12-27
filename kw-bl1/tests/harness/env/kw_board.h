/* kw-bl1 host tests: the hooks of the board under test. The failure signal is the harness's own in every build: it counts the
 * rounds of bl1_main(). Which medium the board has first is a variable unless T_SHIPPED is set.
 * kw-bl1 호스트 테스트의 대상 보드 훅이다. 모든 빌드에서 실패 신호는 테스트 환경이 직접 구현해 bl1_main()의 반복 횟수를 센다.
 * T_SHIPPED를 설정하지 않으면 보드에서 먼저 쓸 매체를 변수로 정한다. */
#ifndef T_BOARD_H
#define T_BOARD_H
#include_next <kw_board.h>
void host_fail_signal(void);            /* leaves bl1_main() by longjmp at the test's limit
                                         * 테스트 한도에 이르면 longjmp로 bl1_main()에서 빠져나온다. */
#undef  board_fail_signal
#define board_fail_signal()  host_fail_signal()
#ifndef T_SHIPPED
#include "options.h"
#undef  board_medium
#define board_medium()       t_opt.board_medium
#endif
#endif

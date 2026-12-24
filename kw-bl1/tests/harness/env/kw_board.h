/* kw-bl1 host tests: the hooks of the board under test. The failure signal is the harness's own in every build: it counts the
 * rounds of bl1_main(). Which medium the board has first is a variable unless T_SHIPPED is set. */
#ifndef T_BOARD_H
#define T_BOARD_H
#include_next <kw_board.h>
void host_fail_signal(void);            /* leaves bl1_main() by longjmp at the test's limit */
#undef  board_fail_signal
#define board_fail_signal()  host_fail_signal()
#ifndef T_SHIPPED
#include "options.h"
#undef  board_medium
#define board_medium()       t_opt.board_medium
#endif
#endif

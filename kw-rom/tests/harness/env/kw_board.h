/* Host tests: a layer over the kw_board.h of the board under test (see kw_soc.h beside this file): order of the media, board id
 * and strap become settings of the test.
 * 호스트 테스트에서 대상 보드의 kw_board.h 위에 놓는 계층이다(같은 디렉터리의 kw_soc.h 참고). 매체 순서, 보드 ID와 스트랩이
 * 테스트 설정이 된다. */
#ifndef KW_TEST_BOARD_H
#define KW_TEST_BOARD_H
#include_next <kw_board.h>
#include <devicetree_facts.h>

enum { KW_TEST_MEDIA = KW_DT_BOOT_MEDIA };      /* what the board itself says: the default of the tests
                                                 * 보드 자체가 정한 값을 테스트 기본값으로 쓴다 */

uint32_t t_board_media(void);
uint32_t t_board_id(void);
int      t_strap_recovery(void);
#undef  board_media
#define board_media() t_board_media()
#undef  board_id
#define board_id() t_board_id()
#undef  board_strap_recovery
#define board_strap_recovery() t_strap_recovery()
#endif

/* Host tests: a layer over the board.h of the board under test (see hooks.h beside this file). The build may choose
 * another set of media with KW_TEST_EMMC, KW_TEST_NOR and KW_TEST_STREAM; order of the media, board id and strap become
 * settings of the test. */
#ifndef KW_TEST_BOARD_H
#define KW_TEST_BOARD_H
#include_next <board.h>

#ifdef KW_TEST_EMMC
#undef  KW_ROM_EMMC
#define KW_ROM_EMMC KW_TEST_EMMC
#endif
#ifdef KW_TEST_NOR
#undef  KW_ROM_NOR
#define KW_ROM_NOR KW_TEST_NOR
#endif
#ifdef KW_TEST_STREAM
#undef  KW_ROM_STREAM
#define KW_ROM_STREAM KW_TEST_STREAM
#endif
enum { KW_TEST_MEDIA = board_media() }; /* what the board itself says: the default of the tests */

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

/* Board "ref_m0_t", PLACEHOLDER test board: ref_m0 whose order of the media and whose recovery button are read from straps. It is
 * the example of a board that decides something at run time. */
#ifndef KW_BOARD_REF_M0_T_H
#define KW_BOARD_REF_M0_T_H
#include <ref_m0/kw_board.h>
#include <stdint.h>
uint32_t ref_m0_t_media(void);
int      ref_m0_t_strap_recovery(void);
#define board_media()          ref_m0_t_media()
#define board_strap_recovery() ref_m0_t_strap_recovery()
#endif

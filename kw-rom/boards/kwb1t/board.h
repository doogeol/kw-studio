/* Board "kwb1t", PLACEHOLDER test board: kwb1 whose order of the media and whose recovery button are read from straps. It is
 * the example of a board that decides something at run time. */
#ifndef KW_BOARD_KWB1T_H
#define KW_BOARD_KWB1T_H
#include "../kwb1/board.h"
#include <stdint.h>
uint32_t kwb1t_media(void);
int      kwb1t_strap_recovery(void);
#undef  board_media
#define board_media()          kwb1t_media()
#define board_strap_recovery() kwb1t_strap_recovery()
#endif

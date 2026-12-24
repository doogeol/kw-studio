/* Board "kwb1", PLACEHOLDER reference board. For a ROM a "board" is what the ROM assumes about every board that will ever
 * carry the chip: it is frozen with the ROM. What must differ between boards goes through a strap, that is, through a
 * function in place of a constant in board_media() or board_strap_recovery().
 *
 * C only. src/rom.h lists the hooks. A hook function is declared here, named by a macro of the hook's name and defined in
 * hooks.c of this directory. */
#ifndef KW_BOARD_KWB1_H
#define KW_BOARD_KWB1_H
#define KW_ROM_EMMC    1                /* 0 none, 1 slots in the boot areas (medium 1), 2 slots in the user area (medium 2) */
#define KW_ROM_NOR     1                /* 1 = SPI NOR (medium 3) is built in */
#define KW_ROM_STREAM  1                /* 1 = recovery over the UART (medium 4) is built in */
#define board_media()  (KW_ROM_EMMC | 3u << 8)  /* order of the storage media: first in bits 7:0, next in 15:8, 0 ends */
#define board_id()     0u               /* 0 = the ROM cannot know the board: images for any board pass */
#endif

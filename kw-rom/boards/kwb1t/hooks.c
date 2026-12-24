/* Board "kwb1t", PLACEHOLDER test board: reads the straps from an invented register: bit 0 = SPI NOR before eMMC, bit 1 =
 * recovery button pressed. */
#include "rom.h"
#define STRAPS 0x40070000u

uint32_t kwb1t_media(void)
{
    return (rd32(STRAPS) & 1u) ? 3u | KW_ROM_EMMC << 8 : KW_ROM_EMMC | 3u << 8;
}

int kwb1t_strap_recovery(void)
{
    return (int)(rd32(STRAPS) >> 1 & 1u);
}

/* Board "ref_m0_t", PLACEHOLDER test board: reads the straps from an invented register, node "strap" of board.dts: bit 0 =
 * SPI NOR before eMMC, bit 1 = recovery button pressed. */
#include <kw/rom.h>
#define STRAPS (KW_DT_STRAP_BASE + 0u)

uint32_t ref_m0_t_media(void)
{
    return (rd32(STRAPS) & 1u) ? 3u | KW_DT_BOOT_EMMC << 8 : KW_DT_BOOT_EMMC | 3u << 8;
}

int ref_m0_t_strap_recovery(void)
{
    return (int)(rd32(STRAPS) >> 1 & 1u);
}

/* The product owns the first C call. The helpers below are optional.
 * 보드가 첫 C 진입점과 전체 부팅 순서를 정한다. */
#include <kw/bl1_main.h>

void bl1_main(uint32_t share, uint32_t magic)
{
    uint32_t recovery, result, retries = KW_CFG_BL1_ROUNDS;

    bl1_boot_prepare(share, magic);
    /* Apply the product's own lock policy here before either firmware or UART.
     * 저장 매체와 UART를 사용하기 전에 제품별 잠금 조건을 검사할 수 있다. */
    recovery = KW_DT_BOOT_STREAM && soc_stream_allowed() &&
               (SHARE->flags & KW_INFO_F_RECOVERY) ? KW_REQ_ROUNDS : 0u;
    if (recovery)
        SHARE->flags &= (uint8_t)~KW_INFO_F_RECOVERY;

    for (;;) {
        if (!recovery)
            bl1_scan_medium(KW_MEDIUM_NOR);
        result = bl1_try_recovery();
        if (SHARE->bl1_how == 2u)
            bl1_fault();  /* failed trial of this loader: return to the ROM */
        if (recovery)
            recovery--;
        else if (result == KW_RJ_NONE && !--retries)
            bl1_request_rom_recovery();
        board_fail_signal();
    }
}

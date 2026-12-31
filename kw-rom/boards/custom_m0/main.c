/* This is the first C function called by the reset code. The product owns the
 * entire scenario, including whether and when to use KW boot services.
 * 리셋 코드가 호출하는 첫 C 함수다. 제품에서 초기화, 부팅, 복구와 재시도 순서를 정한다. */
#include <kw/rom_main.h>

void rom_main(void)
{
    uint32_t rounds;

    soc_early_init();
    rom_boot_prepare();

    /* Apply any product lock here, before either storage or recovery is tried.
     * 제품 잠금 정책은 저장소와 복구 경로를 시도하기 전에 적용한다. */
    rounds = (rom_req & KW_REQ_RECOVERY) ? KW_REQ_ROUNDS : 0u;
    for (;;) {
        int recovery = rounds || board_strap_recovery();

        if (!recovery || !KW_DT_BOOT_STREAM || !soc_stream_allowed()) {
            if (recovery)
                SHARE->flags |= KW_INFO_F_RECOVERY;
            rom_scan_medium(KW_MEDIUM_NOR);
        }
#ifdef PRODUCT_FW_ONLY
        rom_try_fw_recovery();
#else
        rom_try_recovery();
#endif
        board_fail_signal();
        if (rounds)
            rounds--;
    }
}

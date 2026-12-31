/* Common boot services and the standard rom_main(). A board may instead
 * supply its own C entry. Fault handling and the ROM end record remain here.
 * 공통 부팅 서비스와 기본 진입점이다. 보드가 진입점을 대체해도 예외 처리와 끝 레코드는 유지한다. */
#include <kw/rom_main.h>

uint32_t rom_req;                       /* bits 15:0 of the request of this start / 이번 부팅 요청의 비트 15:0 */

static uint32_t request_take(void)
{
    struct kw_share *s = SHARE;
    uint32_t cmd = 0;

    if (s->req_magic == KW_REQ_MAGIC && s->req_check == ~s->req_cmd)
        cmd = s->req_cmd;
    else
        s->req_magic = 0;
    s->req_cmd = cmd & ~0xFFu;          /* bits 7:0 act once: gone before anything can hang. The seconds stay
                                         * 비트 7:0은 한 번만 적용한다. 어디서든 멈출 수 있기 전에 지운다. 초 단위 시간은
                                         * 남긴다. */
    s->req_check = ~(cmd & ~0xFFu);     /* for a BL1, bits 31:16 for the firmware (contract 5.3)
                                         * BL1용이다. 비트 31:16은 펌웨어용이다(규약 5.3). */
    return cmd & 0xFFFFu;
}

/* A policy owns the search, never the lifetime of the medium.
 * 매체를 여닫는 책임은 공통 코드에 두고 부팅 순서만 보드에 맡긴다. */
static void default_order(uint32_t t)
{
    uint32_t k;
    for (k = 2; k; k--) {               /* requested and confirmed images of both pairs, then the unconfirmed ones
                                         * 두 쌍 모두에서 요청된 이미지와 확정된 이미지를 먼저 시도한 뒤 미확정 이미지를
                                         * 시도한다 */
        rom_boot_pair(KW_IMG_TYPE_BL1, 1, 2, rom_req & 3u, k);
        rom_boot_pair(KW_IMG_TYPE_FW, 3, 2, t ? t + 2u : 0u, k);
    }
}

#ifdef board_boot_policy
void rom_boot_default(void)
{
    uint32_t k;

    /* A new standard scan must not inherit probes for a different format. */
    for (k = 0; k < 4; k++)
        SHARE->reject[k] = KW_RJ_NONE;
    default_order((rom_req >> 2) & 3u);
}
#endif

static void scan(uint32_t medium)
{
#ifndef board_boot_policy
    uint32_t t = (rom_req >> 2) & 3u;
#endif
    uint32_t k;

    if (medium_open(medium))
        return;
    SHARE->medium = (uint8_t)medium;
    for (k = 0; k < 4; k++)
        SHARE->reject[k] = KW_RJ_NONE;  /* the codes describe the slots of `medium`, never those of the medium before
                                         * 코드는 현재 `medium`의 slot만 설명한다. 이전 매체의 slot은 제외한다. */
#ifdef board_boot_policy
    board_boot_policy(medium);
#else
    default_order(t);
#endif
    medium_close();
}

static void prepare(void)
{
    struct kw_share *s = SHARE;
    uint32_t *w = &s->version, i;

    for (i = 0; i < 8; i++)
        w[i] = 0;
    s->version = 1;
    s->rom = (uint32_t)KW_DT_CHIP_ID << 16 | KW_DT_ROM_VERSION;
    s->reset = (uint8_t)soc_reset_reason();
    s->cores = KW_DT_NUM_CPUS;
    s->clk_hz = KW_DT_RESET_HZ;
    rom_req = request_take();
    if (rom_req & 0xFFu)
        s->flags = KW_INFO_F_REQ;
}

/* On rejection the stream sends E and the reason. Closing it would also send K. */
/* Keep the standard ROM's recovery code in its original call site. */
static inline __attribute__((always_inline)) uint32_t recover(uint32_t type)
{
    uint32_t reason;

    if (!KW_DT_BOOT_STREAM || medium_open(KW_MEDIUM_STREAM))
        return KW_RJ_NONE;
    SHARE->medium = KW_MEDIUM_STREAM;
    reason = rom_boot_pair(type, 0, 1, 0, 1);
    stream_reply(0, reason);
    return reason;
}

#ifdef KW_BOARD_HAS_MAIN
void rom_boot_prepare(void)
{
    prepare();
}

void rom_scan_medium(uint32_t medium)
{
    if (medium == KW_MEDIUM_EMMC_BOOT || medium == KW_MEDIUM_EMMC_USER || medium == KW_MEDIUM_NOR)
        scan(medium);
}

uint32_t rom_try_recovery(void)
{
    return KW_DT_BOOT_STREAM && soc_stream_allowed() ? recover(0) : KW_RJ_NONE;
}

uint32_t rom_try_fw_recovery(void)
{
    return KW_DT_BOOT_STREAM && soc_stream_allowed() ? recover(KW_IMG_TYPE_FW) : KW_RJ_NONE;
}
#else
void rom_main(void)
{
    struct kw_share *s = SHARE;
    uint32_t rec, m, strm;

    soc_early_init();
    prepare();
    strm = KW_DT_BOOT_STREAM && soc_stream_allowed();
    rec = (rom_req & KW_REQ_RECOVERY) ? KW_REQ_ROUNDS : 0u;
    if (!strm && (rec || board_strap_recovery())) {
        s->flags |= KW_INFO_F_RECOVERY;             /* this ROM has no stream: a later stage serves it
                                                     * 이 ROM에는 스트림이 없어 다음 단계가 처리한다 */
        rec = 0;
    }
    for (;;) {
        if (!strm || !(rec || board_strap_recovery()))
            for (m = board_media(); m; m >>= 8)
                scan(m & 0xFFu);
        if (strm)
            recover(0);
        board_fail_signal();                        /* nothing to start: show it, then try everything again
                                                     * 시작할 것이 없으므로 알리고 처음부터 다시 시도한다 */
        if (rec)
            rec--;                                  /* a request holds the media off for some rounds, a strap while it is set
                                                     * 요청이 있으면 몇 차례 동안, 스트랩이 설정돼 있으면 설정된 동안 매체
                                                     * 사용을 보류한다 */
    }
}
#endif

/* Any exception while the relay word is 0 (or on a CPU with VTOR while the ROM's table is active).
 * 전달 워드가 0일 때 발생하는 모든 예외다. VTOR가 있는 CPU에서는 ROM의 테이블이 활성화된 동안의 예외다. */
void rom_fault(void)
{
    board_fail_signal();
    kw_arch_reset();
    for (;;)
        ;
}

#ifndef KW_HOST_TEST                    /* the section belongs to the ROM's linker script, not to a host object format
                                         * 이 섹션은 ROM 링커 스크립트용이다. 호스트 객체 형식에는 속하지 않는다. */
/* Last 16 bytes of the ROM (doc/contract-notes.md): magic, chip id << 16 | ROM version, ROM size, CRC-32 of all
 * bytes before the CRC word. For mask verification and production test; scripts/romfix.py fills in the CRC.
 * ROM의 마지막 16바이트다(doc/contract-notes.md). 매직 값, 칩 ID << 16 | ROM 버전, ROM 크기, CRC 워드 앞의 전체 바이트에 대한
 * CRC-32 순이다. 마스크 검증과 생산 테스트에 쓰며 scripts/romfix.py가 CRC를 채운다. */
const uint32_t rom_end[4] __attribute__((section(".romend"), used)) = {
    0x4D4F524Bu, (uint32_t)KW_DT_CHIP_ID << 16 | KW_DT_ROM_VERSION, KW_DT_ROM_SIZE, 0
};
#endif

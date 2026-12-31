/* kw-bl1: the main flow. Takes over the information block of the ROM, applies the chip's work-arounds and
 * clock, then goes in rounds through the places a firmware can come from. A round that starts nothing falls
 * through to the ways back to the ROM; bl1_main() itself never returns.
 * kw-bl1의 주 실행 흐름이다. ROM의 정보 블록을 이어받고 칩의 오류 우회 방법과 클록 설정을 적용한다. 이어서 펌웨어를 가져올 수
 * 있는 곳을 차례로 돌며 시도한다. 한 바퀴 돌아도 아무것도 시작하지 못하면 ROM으로 돌아가는 절차로 넘어간다. bl1_main() 자체는
 * 반환하지 않는다. */
#include <kw/bl1.h>
#include <kw/bl1_main.h>

/* The options of kw_config.h, here because every BL1 has this file. The host tests have variables in their place.
 * 모든 BL1에 이 파일이 있으므로 kw_config.h 옵션을 여기에 둔다. 호스트 테스트에서는 변수로 대체한다. */
#ifndef KW_HOST_TEST
_Static_assert(KW_CFG_BL1_TRIALS >= 1 && KW_CFG_BL1_TRIALS <= 4, "KW_CFG_BL1_TRIALS is 1 to 4: the state record has four tried words");
_Static_assert(KW_CFG_BL1_TRIAL_WDT_S <= 255, "KW_CFG_BL1_TRIAL_WDT_S is 0 to 255 seconds");
_Static_assert(KW_CFG_BL1_ROUNDS >= 1, "KW_CFG_BL1_ROUNDS is at least 1: with 0 BL1 would never ask the ROM for its recovery");
#endif

struct kw_share *bl1_share;
uint32_t bl1_rom, bl1_chip, bl1_wdt;
static struct kw_share foreign;         /* stands in for a block of a later contract, which BL1 must not change
                                         * 이후 규약의 블록은 BL1이 바꾸면 안 되므로 대신 쓴다. */

/* One try with the firmware pair of a storage medium. Returns if nothing there starts.
 * 저장 매체의 펌웨어 쌍으로 한 번 시도한다. 아무것도 시작하지 못하면 반환한다. */
static void from_storage(uint32_t m)
{
    if (!medium_open(m)) {
#ifdef board_boot_policy
        SHARE->reject[2] = SHARE->reject[3] = KW_RJ_NONE;
        board_boot_policy(m);
#else
        bl1_boot_pair(3, 2);
#endif
        medium_close();
    }
}

static inline __attribute__((always_inline)) struct kw_share *attach(uint32_t share, uint32_t magic)
{
    struct kw_share *s = ram_ptr(KW_DT_DATA_RAM_BASE);
    uint32_t *w = &s->version, i;
    int by_rom = share == KW_DT_DATA_RAM_BASE && magic == KW_JUMP_MAGIC;

    if (by_rom && s->version > 1) {
        s = &foreign;                   /* a ROM of a later contract ran: its block stays as it is (contract 8)
                                         * 이후 규약의 ROM이 실행되었으므로 그 블록을 그대로 둔다(규약 8). */
    } else if (!by_rom || !s->version || s->crc != kw_crc32(w, 28)) {   /* versions count from 1 / 버전은 1부터 센다. */
        for (i = 0; i < 8; i++)         /* no ROM of this contract ran (debugger, test): say what is known
                                         * 이 규약의 ROM을 실행하지 않았다(디버거, 테스트). 아는 값만 채운다. */
            w[i] = 0;
        if (!KW_DT_VECTOR_RELAY)
            s->vectors = 0;             /* where the word is in use, bl1_jump() clears it
                                         * 이 워드를 쓰는 경우 bl1_jump()가 지운다. */
        s->version = 1;
        s->cores = 1;                   /* nobody vouches for parked cores / 다른 코어가 대기 상태라는 보장이 없다. */
    }
    bl1_share = s;
    bl1_rom = s->rom & 0xFFFFu;
    bl1_chip = s->rom >> 16 ? s->rom >> 16 : KW_DT_CHIP_ID;
    return s;
}

static inline __attribute__((always_inline)) void setup_clock(struct kw_share *s)
{
    uint32_t hz;
    soc_fixups(bl1_rom);                /* work-arounds, chosen by the ROM version / ROM 버전에 따라 고른 오류 우회 방법 */
    hz = kw_clock_init();               /* PLL: the new CPU clock in Hz, 0 = unchanged
                                         * PLL 설정 뒤의 새 CPU 클록(Hz). 0이면 변경 없음이다. */
    if (hz) {
        s->clk_hz = hz;
        s->flags |= KW_INFO_F_CLK;
    }
}

static inline __attribute__((always_inline)) void take_watchdog(struct kw_share *s)
{
    bl1_wdt = KW_CFG_BL1_TRIAL_WDT_S;
    if (s->req_magic == KW_REQ_MAGIC && s->req_check == ~s->req_cmd) {
        if (s->req_cmd & 0xFF00u)
            bl1_wdt = (s->req_cmd >> 8) & 0xFFu;    /* the seconds the updater asked for (contract 5.3)
                                                     * 업데이터가 요청한 시간(초, 규약 5.3) */
        s->req_cmd &= ~0xFF00u;                     /* they act in this start only / 이번 시작에서만 적용한다. */
        s->req_check = ~s->req_cmd;
    }
}

static inline __attribute__((always_inline)) void request_recovery(struct kw_share *s)
{
    s->req_cmd = (s->req_magic == KW_REQ_MAGIC && s->req_check == ~s->req_cmd ? s->req_cmd & KW_REQ_FW_BITS : 0u) |
                 KW_REQ_RECOVERY;       /* R4, or R5 over the bits of the firmware (contract 5.3)
                                         * R4 또는 펌웨어 비트 위에 적용한 R5(규약 5.3) */
    s->req_magic = KW_REQ_MAGIC;
    s->req_check = ~s->req_cmd;
}

#ifdef KW_BOARD_HAS_MAIN
void bl1_boot_attach(uint32_t share, uint32_t magic)
{
    take_watchdog(attach(share, magic));
}

void bl1_start_clock(void)
{
    if (SHARE)
        setup_clock(SHARE);
}

void bl1_boot_prepare(uint32_t share, uint32_t magic)
{
    struct kw_share *s = attach(share, magic);
    setup_clock(s);
    take_watchdog(s);
}

void bl1_scan_medium(uint32_t medium)
{
    if (SHARE && medium - 1u < 3u)
        from_storage(medium);
}

uint32_t bl1_try_recovery(void)
{
    uint32_t reason;
    if (!SHARE || !KW_DT_BOOT_STREAM || !soc_stream_allowed() || medium_open(KW_MEDIUM_STREAM))
        return KW_RJ_NONE;
    reason = bl1_boot_pair(0, 1);
    medium_close();
    stream_reply(0, reason);
    return reason;
}

void bl1_request_rom_recovery(void)
{
    if (SHARE)
        request_recovery(SHARE);
    bl1_fault();
}
#else
void bl1_main(uint32_t share, uint32_t magic)
{
    struct kw_share *s = attach(share, magic);
    uint32_t i, m, m2 = 0, rec, n = KW_CFG_BL1_ROUNDS;

    setup_clock(s);
    take_watchdog(s);
    m = s->medium;
    if (m - 1u > 2u) {                  /* BL1 came by stream, or the block is new: nobody said where the firmware is,
                                         * BL1이 스트림으로 왔거나 새 블록이라 펌웨어 위치가 지정되지 않았다. */
        m = board_medium();             /* so every medium of this build is searched, that of the board first
                                         * 따라서 보드가 지정한 매체부터 이 빌드의 모든 매체를 검색한다. */
        if (KW_DT_BOOT_EMMC && KW_DT_BOOT_NOR)
            m2 = m == KW_MEDIUM_NOR ? KW_DT_BOOT_EMMC : KW_MEDIUM_NOR;
    }
    rec = KW_DT_BOOT_STREAM && soc_stream_allowed() && (s->flags & KW_INFO_F_RECOVERY) ? KW_REQ_ROUNDS : 0u;
    if (rec)
        s->flags &= (uint8_t)~KW_INFO_F_RECOVERY;   /* served here; a BL1 without stream passes the flag on
                                                     * 여기서 처리한다. 스트림이 없는 BL1은 플래그를 넘긴다. */
    for (;;) {
        if (!rec) {
            from_storage(m);
            if (m2)
                from_storage(m2);
        }
        if (KW_DT_BOOT_STREAM && soc_stream_allowed() && !medium_open(KW_MEDIUM_STREAM)) {
            i = bl1_boot_pair(0, 1);
            medium_close();
            stream_reply(0, i);
        }
        if (s->bl1_how == 2u)           /* on trial and nothing to start: back to the confirmed BL1 (contract 4.3)
                                         * 시험 중인데 시작할 것이 없으면 확정된 BL1으로 돌아간다(규약 4.3). */
            bl1_fault();
        if (rec) {
            rec--;
        } else if ((!KW_DT_BOOT_STREAM || !soc_stream_allowed()) && !--n) {        /* nothing to start, no stream here: the ROM's recovery (contract 4.1)
                                                         * 시작할 것이 없고 여기에는 스트림도 없으면 ROM의 복구 기능을
                                                         * 쓴다(규약 4.1). */
            request_recovery(s);
            bl1_fault();
        }
        board_fail_signal();
    }
}

#endif

void bl1_fault(void)
{
    board_fail_signal();
    kw_arch_reset();
    for (;;)
        ;
}

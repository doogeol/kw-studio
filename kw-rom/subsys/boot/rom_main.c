/* kw-rom: main flow. rom_main() runs on core 0 right after the start code: it fills the information block, takes the
 * request out of RAM, then goes round for ever: the storage media of the board in order, the recovery stream, the
 * failure signal. The only ways out are an image that starts (rom_image.c) and an exception (rom_fault()).
 * Here is also the end record that closes the ROM.
 * kw-rom의 주 실행 흐름이다. 시작 코드 직후 코어 0에서 rom_main()이 정보 블록을 채우고 RAM에서 요청을 꺼낸다. 이어서 보드의
 * 저장 매체를 순서대로 시도하고 복구 스트림, 실패 신호까지 무한히 반복한다. 이 루프를 벗어나는 경우는 이미지
 * 시작(rom_image.c)과 예외(rom_fault())뿐이다. ROM을 마무리하는 끝 레코드도 여기에 있다. */
#include <kw/rom.h>
#include <kw/drivers/serial.h>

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

static void scan(uint32_t medium)
{
    uint32_t t = (rom_req >> 2) & 3u, k;

    if (medium_open(medium))
        return;
    SHARE->medium = (uint8_t)medium;
    for (k = 0; k < 4; k++)
        SHARE->reject[k] = KW_RJ_NONE;  /* the codes describe the slots of `medium`, never those of the medium before
                                         * 코드는 현재 `medium`의 slot만 설명한다. 이전 매체의 slot은 제외한다. */
    for (k = 2; k; k--) {               /* requested and confirmed images of both pairs, then the unconfirmed ones
                                         * 두 쌍 모두에서 요청된 이미지와 확정된 이미지를 먼저 시도한 뒤 미확정 이미지를
                                         * 시도한다 */
        rom_boot_pair(KW_IMG_TYPE_BL1, 1, 2, rom_req & 3u, k);
        rom_boot_pair(KW_IMG_TYPE_FW, 3, 2, t ? t + 2u : 0u, k);
    }
    medium_close();
}

void rom_main(void)
{
    struct kw_share *s = SHARE;
    uint32_t *w = &s->version, i, rec, m, strm;

    soc_early_init();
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
        if (strm && !medium_open(KW_MEDIUM_STREAM)) {
            s->medium = KW_MEDIUM_STREAM;
            m = rom_boot_pair(0, 0, 1, 0, 1);       /* returns only when the stream was refused
                                                     * 스트림이 거부됐을 때만 반환한다 */
            kw_uart_putc(KW_DEV_RECOVERY_UART, 'E');
            kw_uart_putc(KW_DEV_RECOVERY_UART, m);
            kw_uart_flush(KW_DEV_RECOVERY_UART);    /* else the next stream_open() would cut the code off
                                                     * 그렇지 않으면 다음 stream_open()이 코드 전송을 끊는다 */
        }
        board_fail_signal();                        /* nothing to start: show it, then try everything again
                                                     * 시작할 것이 없으므로 알리고 처음부터 다시 시도한다 */
        if (rec)
            rec--;                                  /* a request holds the media off for some rounds, a strap while it is set
                                                     * 요청이 있으면 몇 차례 동안, 스트랩이 설정돼 있으면 설정된 동안 매체
                                                     * 사용을 보류한다 */
    }
}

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

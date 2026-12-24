/* kw-rom: main flow. rom_main() runs on core 0 right after the start code: it fills the information block, takes the
 * request out of RAM, then goes round for ever: the storage media of the board in order, the recovery stream, the
 * failure signal. The only ways out are an image that starts (rom_image.c) and an exception (rom_fault()).
 * Here is also the end record that closes the ROM. */
#include <kw/rom.h>
#include <kw/drivers/serial.h>

uint32_t rom_req;                       /* bits 15:0 of the request of this start */

static uint32_t request_take(void)
{
    struct kw_share *s = SHARE;
    uint32_t cmd = 0;

    if (s->req_magic == KW_REQ_MAGIC && s->req_check == ~s->req_cmd)
        cmd = s->req_cmd;
    else
        s->req_magic = 0;
    s->req_cmd = cmd & ~0xFFu;          /* bits 7:0 act once: gone before anything can hang. The seconds stay */
    s->req_check = ~(cmd & ~0xFFu);     /* for a BL1, bits 31:16 for the firmware (contract 5.3) */
    return cmd & 0xFFFFu;
}

static void scan(uint32_t medium)
{
    uint32_t t = (rom_req >> 2) & 3u, k;

    if (medium_open(medium))
        return;
    SHARE->medium = (uint8_t)medium;
    for (k = 0; k < 4; k++)
        SHARE->reject[k] = KW_RJ_NONE;  /* the codes describe the slots of `medium`, never those of the medium before */
    for (k = 2; k; k--) {               /* requested and confirmed images of both pairs, then the unconfirmed ones */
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
        s->flags |= KW_INFO_F_RECOVERY;             /* this ROM has no stream: a later stage serves it */
        rec = 0;
    }
    for (;;) {
        if (!strm || !(rec || board_strap_recovery()))
            for (m = board_media(); m; m >>= 8)
                scan(m & 0xFFu);
        if (strm && !medium_open(KW_MEDIUM_STREAM)) {
            s->medium = KW_MEDIUM_STREAM;
            m = rom_boot_pair(0, 0, 1, 0, 1);       /* returns only when the stream was refused */
            kw_uart_putc(KW_DEV_RECOVERY_UART, 'E');
            kw_uart_putc(KW_DEV_RECOVERY_UART, m);
            kw_uart_flush(KW_DEV_RECOVERY_UART);    /* else the next stream_open() would cut the code off */
        }
        board_fail_signal();                        /* nothing to start: show it, then try everything again */
        if (rec)
            rec--;                                  /* a request holds the media off for some rounds, a strap while it is set */
    }
}

/* Any exception while the relay word is 0 (or on a CPU with VTOR while the ROM's table is active). */
void rom_fault(void)
{
    board_fail_signal();
    kw_arch_reset();
    for (;;)
        ;
}

#ifndef KW_HOST_TEST                    /* the section belongs to the ROM's linker script, not to a host object format */
/* Last 16 bytes of the ROM (doc/contract-notes.md): magic, chip id << 16 | ROM version, ROM size, CRC-32 of all
 * bytes before the CRC word. For mask verification and production test; scripts/romfix.py fills in the CRC. */
const uint32_t rom_end[4] __attribute__((section(".romend"), used)) = {
    0x4D4F524Bu, (uint32_t)KW_DT_CHIP_ID << 16 | KW_DT_ROM_VERSION, KW_DT_ROM_SIZE, 0
};
#endif

/* kw-bl1: the main flow. Takes over the information block of the ROM, applies the chip's work-arounds and
 * clock, then goes in rounds through the places a firmware can come from. A round that starts nothing falls
 * through to the ways back to the ROM; bl1_main() itself never returns. */
#include <kw/bl1.h>
#include <kw/drivers/serial.h>

struct kw_share *bl1_share;
uint32_t bl1_rom, bl1_chip, bl1_wdt;
static struct kw_share foreign;         /* stands in for a block of a later contract, which BL1 must not change */

/* One try with the firmware pair of a storage medium. Returns if nothing there starts. */
static void from_storage(uint32_t m)
{
    if (!medium_open(m)) {
        bl1_boot_pair(3, 2);
        medium_close();
    }
}

void bl1_main(uint32_t share, uint32_t magic)
{
    struct kw_share *s = ram_ptr(KW_DT_DATA_RAM_BASE);
    uint32_t *w = &s->version, i, hz, m, m2 = 0, rec, n = KW_CFG_BL1_ROUNDS;
    int by_rom = share == KW_DT_DATA_RAM_BASE && magic == KW_JUMP_MAGIC;

    if (by_rom && s->version > 1) {
        s = &foreign;                   /* a ROM of a later contract ran: its block stays as it is (contract 8) */
    } else if (!by_rom || !s->version || s->crc != kw_crc32(w, 28)) {   /* versions count from 1 */
        for (i = 0; i < 8; i++)         /* no ROM of this contract ran (debugger, test): say what is known */
            w[i] = 0;
        if (!KW_DT_VECTOR_RELAY)
            s->vectors = 0;             /* where the word is in use, bl1_jump() clears it */
        s->version = 1;
        s->cores = 1;                   /* nobody vouches for parked cores */
    }
    bl1_share = s;
    bl1_rom = s->rom & 0xFFFFu;
    bl1_chip = s->rom >> 16 ? s->rom >> 16 : KW_DT_CHIP_ID;
    soc_fixups(bl1_rom);                /* work-arounds, chosen by the ROM version */
    hz = kw_clock_init();               /* PLL: the new CPU clock in Hz, 0 = unchanged */
    if (hz) {
        s->clk_hz = hz;
        s->flags |= KW_INFO_F_CLK;
    }
    bl1_wdt = KW_CFG_BL1_TRIAL_WDT_S;
    if (s->req_magic == KW_REQ_MAGIC && s->req_check == ~s->req_cmd) {
        if (s->req_cmd & 0xFF00u)
            bl1_wdt = (s->req_cmd >> 8) & 0xFFu;    /* the seconds the updater asked for (contract 5.3) */
        s->req_cmd &= ~0xFF00u;                     /* they act in this start only */
        s->req_check = ~s->req_cmd;
    }
    m = s->medium;
    if (m - 1u > 2u) {                  /* BL1 came by stream, or the block is new: nobody said where the firmware is, */
        m = board_medium();             /* so every medium of this build is searched, that of the board first */
        if (KW_DT_BOOT_EMMC && KW_DT_BOOT_NOR)
            m2 = m == KW_MEDIUM_NOR ? KW_DT_BOOT_EMMC : KW_MEDIUM_NOR;
    }
    rec = KW_DT_BOOT_STREAM && (s->flags & KW_INFO_F_RECOVERY) ? KW_REQ_ROUNDS : 0u;
    if (rec)
        s->flags &= (uint8_t)~KW_INFO_F_RECOVERY;   /* served here; a BL1 without stream passes the flag on */
    for (;;) {
        if (!rec) {
            from_storage(m);
            if (m2)
                from_storage(m2);
        }
        if (KW_DT_BOOT_STREAM && !medium_open(KW_MEDIUM_STREAM)) {
            i = bl1_boot_pair(0, 1);
            kw_uart_putc(KW_DEV_RECOVERY_UART, 'E');
            kw_uart_putc(KW_DEV_RECOVERY_UART, i);
            kw_uart_flush(KW_DEV_RECOVERY_UART);        /* before a reset, or the next set-up of the UART */
        }
        if (s->bl1_how == 2u)           /* on trial and nothing to start: back to the confirmed BL1 (contract 4.3) */
            bl1_fault();
        if (rec) {
            rec--;
        } else if (!KW_DT_BOOT_STREAM && !--n) {        /* nothing to start, no stream here: the ROM's recovery (contract 4.1) */
            s->req_cmd = (s->req_magic == KW_REQ_MAGIC && s->req_check == ~s->req_cmd ? s->req_cmd & KW_REQ_FW_BITS : 0u) |
                         KW_REQ_RECOVERY;       /* R4, or R5 over the bits of the firmware (contract 5.3) */
            s->req_magic = KW_REQ_MAGIC;
            s->req_check = ~s->req_cmd;
            bl1_fault();
        }
        board_fail_signal();
    }
}

void bl1_fault(void)
{
    board_fail_signal();
    kw_arch_reset();
    for (;;)
        ;
}

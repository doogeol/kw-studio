/* kw-bl1: the main flow. Takes over the information block of the ROM, applies the chip's work-arounds and
 * clock, then goes in rounds through the places a firmware can come from. A round that starts nothing falls
 * through to the ways back to the ROM; bl1_main() itself never returns. */
#include "bl1.h"

struct kw_share *bl1_share;
uint32_t bl1_rom, bl1_chip, bl1_wdt;
static struct kw_share foreign;         /* stands in for a block of a later contract, which BL1 must not change */

/* One try with the firmware pair of a storage medium. Returns if nothing there starts. */
static void from_storage(uint32_t m)
{
    if (!dev_open(m)) {
        bl1_boot_pair(3, 2);
        dev_close();
    }
}

void bl1_main(uint32_t share, uint32_t magic)
{
    struct kw_share *s = ram_ptr(KW_CHIP_DATA_BASE);
    uint32_t *w = &s->version, i, hz, m, m2 = 0, rec, n = KW_BL1_ROUNDS;

    if (share == KW_CHIP_DATA_BASE && magic == KW_JUMP_MAGIC && s->version != 1) {
        s = &foreign;                   /* a ROM of a later contract ran: its block stays as it is (contract 8) */
    } else if (share != KW_CHIP_DATA_BASE || magic != KW_JUMP_MAGIC || s->crc != bl1_crc32(w, 28)) {
        for (i = 0; i < 8; i++)         /* no ROM of this contract ran (debugger, test): say what is known */
            w[i] = 0;
        s->version = 1;
        s->cores = 1;                   /* nobody vouches for parked cores */
    }
    bl1_share = s;
    bl1_rom = s->rom & 0xFFFFu;
    bl1_chip = s->rom >> 16 ? s->rom >> 16 : KW_CHIP_ID;
    chip_fixups(bl1_rom);               /* work-arounds, chosen by the ROM version */
    hz = chip_clock_init();             /* PLL: the new CPU clock in Hz, 0 = unchanged */
    if (hz) {
        s->clk_hz = hz;
        s->flags |= KW_INFO_F_CLK;
    }
    bl1_wdt = KW_BL1_TRIAL_WDT_S;
    if (s->req_magic == KW_REQ_MAGIC && s->req_check == ~s->req_cmd) {
        if (s->req_cmd & 0xFF00u)
            bl1_wdt = (s->req_cmd >> 8) & 0xFFu;    /* the seconds the updater asked for (contract 5.3) */
        s->req_cmd &= ~0xFF00u;                     /* they act in this start only */
        s->req_check = ~s->req_cmd;
    }
    m = s->medium;
    if (m - 1u > 2u) {                  /* BL1 came by stream, or the block is new: nobody said where the firmware is, */
        m = board_medium();             /* so every medium of this build is searched, that of the board first */
        if (KW_BL1_EMMC && KW_BL1_NOR)
            m2 = m == KW_MEDIUM_NOR ? KW_BL1_EMMC : KW_MEDIUM_NOR;
    }
    rec = KW_BL1_STREAM && (s->flags & KW_INFO_F_RECOVERY) ? KW_REQ_ROUNDS : 0u;
    if (rec)
        s->flags &= (uint8_t)~KW_INFO_F_RECOVERY;   /* served here; a BL1 without stream passes the flag on */
    for (;;) {
        if (!rec) {
            from_storage(m);
            if (m2)
                from_storage(m2);
        }
        if (KW_BL1_STREAM && !dev_open(KW_MEDIUM_STREAM)) {
            i = bl1_boot_pair(0, 1);
            uart_putc('E');
            uart_putc(i);
        }
        if (s->bl1_how == 2u)           /* on trial and nothing to start: back to the confirmed BL1 (contract 4.3) */
            bl1_fault();
        if (rec) {
            rec--;
        } else if (!KW_BL1_STREAM && !--n) {        /* nothing to start, no stream here: the ROM's recovery (contract 4.1) */
            s->req_magic = KW_REQ_MAGIC;
            s->req_cmd = KW_REQ_RECOVERY;
            s->req_check = ~KW_REQ_RECOVERY;
            bl1_fault();
        }
        board_fail_signal();
    }
}

void bl1_fault(void)
{
    board_fail_signal();
    chip_reset();
    for (;;)
        ;
}

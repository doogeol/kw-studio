/* kw-bl1 host tests: a SPI NOR flash behind the placeholder SPI controller of drivers/spi/xspi.c.
 *
 * A program clears bits only, needs a write enable before it and wraps inside its 256-byte page. The flash is one with
 * built-in ECC: a 16-byte unit takes one program between two erases (contract 2.5); a second one fails the test, unless
 * a power cut had torn the first: then it works, or, with the knob one_program, is ignored. After 0xAB the flash hears
 * nothing for a millisecond (contract 3.2). An erase opcode, or any opcode BL1 does not need, fails the test. */
#include "host.h"

#define PAGE 256u
#define EN       1u                                     /* control of the controller: on, chip select active */
#define SELECTED 0x10000u
#define BUSY     1u                                     /* its status */
#define RXVALID  2u
#define TXNF     4u

struct nor_knobs nor_k;
uint32_t nor_programs, spi_bytes, spi_programs_at;
static struct {
    uint32_t ctrl, clkdiv, rx, came, done_in;           /* the controller; came: a byte that BL1 has not taken */
    int stalled;                                        /* it hangs in a byte, which the flash did not get */
    uint32_t n, op, addr;                               /* bytes since chip select, opcode, address */
    int wel, deep, reset_armed, ignored;
    double busy_until, awake_at;                        /* milliseconds of this start */
    uint8_t page[PAGE];                                 /* bytes of a program, by their place in the page */
    uint32_t bytes;
} s;
static uint8_t used[0x100000 / 16];                     /* per unit: 1 programmed, 2 torn by a power cut */

void nor_tool_wrote(uint32_t off, uint32_t len)
{
    uint32_t i, k;

    for (i = off / 16; i < (off + len) / 16; i++) {
        const uint8_t *p = slot_ptr(3, 1) + 16 * i;

        for (used[i] = 0, k = 0; k < 16; k++)
            used[i] |= p[k] != 0xFF;
    }
}

void nor_start(void)
{
    memset(&s, 0, sizeof(s));
    s.clkdiv = 0xFFFF;                                  /* what the ROM has left there: BL1 has to set it */
    s.deep = nor_k.deep;
    s.busy_until = nor_k.busy_ms == FOR_EVER ? 1e12 : nor_k.busy_ms;
    nor_programs = spi_bytes = spi_programs_at = 0;
}

static void program(void)
{
    uint32_t i, bit, at, left = nor_k.cut_bits;
    uint8_t now[PAGE], *flash = slot_ptr(3, 1);

    nor_programs++;
    CHECK(s.wel, "NOR: program without write enable");
    CHECK((s.bytes == 4 && s.addr % 4 == 0) || s.stalled, "NOR: a program of %u bytes, end %06X", s.bytes, s.addr);
    s.addr = (s.addr & ~(PAGE - 1)) | ((s.addr - s.bytes) & (PAGE - 1));        /* back to the first byte */
    if (!s.wel || s.bytes > PAGE)
        return;
    s.wel = 0;
    for (i = 0; i < s.bytes; i++)
        now[i] = s.page[(s.addr + i) & (PAGE - 1)];
    storage_write(3, 0, s.addr, now, s.bytes);
    if (nor_k.protect && s.addr - storage_offset(3, nor_k.protect) < 0x70000u)
        return;
    CHECK(used[s.addr / 16] != 1, "NOR: second program of the 16-byte unit at %06X", s.addr & ~15u);
    if (used[s.addr / 16] == 2 && nor_k.one_program)
        return;
    if (nor_k.cut == CUT_BEFORE)
        cut_power();
    used[s.addr / 16] = nor_k.cut == CUT_GARBAGE ? 2 : 1;
    for (i = 0; i < s.bytes; i++) {
        at = (s.addr & ~(PAGE - 1)) | ((s.addr + i) & (PAGE - 1));
        for (bit = 1; bit < 256; bit <<= 1)
            if ((flash[at] & bit) && !(now[i] & bit) && (nor_k.cut != CUT_GARBAGE || left)) {
                flash[at] &= (uint8_t)~bit;
                left--;
            }
    }
    if (nor_k.cut)
        cut_power();
    s.busy_until = nor_k.prog_busy ? 1e12 : now_ms() + 0.7;
}

static uint32_t exchange(uint32_t tx)
{
    uint32_t n = s.n++;
    int busy = now_ms() < s.busy_until;

    if (n == 0) {
        s.op = tx;
        if (tx == 0x06)
            spi_programs_at = spi_bytes;
        s.addr = s.bytes = 0;
        ev_add(EV_OPCODE, 0, tx);
        CHECK(tx == 0xAB || tx == 0x66 || tx == 0x99 || tx == 0x05 || tx == 0x03 || tx == 0x06 || tx == 0x02,
              "NOR: opcode %02X is not one of BL1", tx);
        s.ignored = (s.deep && tx != 0xAB) || (busy && tx != 0x05 && tx != 0x66 && tx != 0x99);
        CHECK(tx != 0x99 || s.reset_armed, "NOR: 0x99 without 0x66 just before it");
        s.reset_armed = tx == 0x66;
        CHECK(now_ms() >= s.awake_at, "NOR: opcode %02X before the flash is awake", tx);
        return 0xFF;
    }
    if (nor_k.absent)
        return 0xFF;
    if (s.ignored && s.op != 0x03)
        return 0xFF;
    if (s.op == 0x05)
        return (busy ? 1u : 0) | (s.wel ? 2u : 0);
    if (s.op != 0x03 && s.op != 0x02)
        return 0xFF;
    if (n < 4) {
        s.addr = s.addr << 8 | tx;
        return 0xFF;
    }
    if (s.op == 0x03) {
        const uint8_t *p = s.addr % 512 && n != 4 ? slot_ptr(3, 1) + (s.addr & 0xFFFFFu) : storage_read(3, 0, s.addr);

        if (nor_k.size)
            p = slot_ptr(3, 1) + s.addr % nor_k.size;
        s.addr++;
        return s.ignored ? 0xFF : *p;
    }
    s.page[s.addr & (PAGE - 1)] = (uint8_t)tx;
    s.addr = (s.addr & ~(PAGE - 1)) | ((s.addr + 1) & (PAGE - 1));
    s.bytes++;
    return 0xFF;
}

static void deselect(void)                              /* commands act when chip select goes up */
{
    if (nor_k.absent || s.ignored)
        return;
    if (s.op == 0xAB) {
        s.deep = 0;
        s.awake_at = now_ms() + 0.999;                  /* a double: not the last digit of the millisecond */
    }
    if (s.op == 0x06 && s.n == 1)
        s.wel = 1;
    if (s.op == 0x02 && s.n > 4)
        program();
}

/* Registers: control 0, clock divider 4, data 8, status 12. */
uint32_t spi_model_rd(uint32_t off)
{
    if (nor_k.spi_dead)
        return nor_k.spi_dead == 2 ? 0 : 0xFFFFFFFFu;
    if (off == 12) {
        if (s.stalled)
            return BUSY;
        if (s.done_in)
            s.done_in--;
        return TXNF | (s.done_in ? BUSY : s.came ? RXVALID : 0);
    }
    CHECK(off == 8 && !s.done_in && s.came, "SPI: register %X read before the byte was exchanged, or twice", off);
    s.came = 0;
    return s.rx;
}

void spi_model_wr(uint32_t off, uint32_t v)
{
    int given_up = s.stalled || nor_k.spi_dead;

    if (off == 0) {
        CHECK(!v || v == EN || v == (EN | SELECTED), "SPI: control %08X, a mode the flash does not know", v);
        CHECK(!v || !(s.done_in || given_up) || !(s.ctrl & SELECTED), "SPI: control %08X written during a byte", v);
        CHECK(!v || !(s.ctrl & SELECTED) || !s.came, "SPI: control %08X written before the last byte was taken", v);
        CHECK(!(v & EN) || s.clkdiv == KW_DT_SPI0_DIV, "SPI: controller switched on with divider %u", s.clkdiv);
        CHECK(!(v & SELECTED) || (s.ctrl & EN), "SPI: chip select of a controller that was off");
        if (!(v & SELECTED) && (s.ctrl & SELECTED))
            deselect();
        if ((v & SELECTED) && !(s.ctrl & SELECTED))
            s.n = s.op = 0;
        if (!v)
            s.stalled = 0, s.done_in = s.came = 0;
        s.ctrl = v;
        return;
    }
    if (off == 4) {
        CHECK(!(s.ctrl & EN), "SPI: divider written while the controller is on");
        s.clkdiv = v;
        return;
    }
    CHECK(off == 8 && s.ctrl == (EN | SELECTED) && !s.done_in && !s.came,
          "SPI: register %X written without chip select, during a byte or before the last one was taken", off);
    if (++spi_bytes == nor_k.stall_at || (nor_k.bad_block && s.op == 0x03 && s.n > 3 && s.addr == 512 * nor_k.bad_block + 511)) {
        s.stalled = 1;
        s.done_in = 1;
        return;
    }
    s.rx = exchange(v & 0xFFu);
    s.came = !nor_k.spi_dead;
    s.done_in = nor_k.spi_dead ? 0 : 2;
}

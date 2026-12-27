/* Host tests: SPI NOR with the PLACEHOLDER SPI controller of drivers/spi/xspi.c.
 *
 * Chip: 0x03 read, 0x05 status, 0x66 + 0x99 reset, 0xAB wake (contract 3.2). Any other command is a failure of the test,
 * a program or erase command above all. Deep power-down: deaf to everything but 0xAB. After 0xAB and after a reset it
 * is deaf for 30 us, as real parts are (order of size only; the ROM must not rely on less).
 * Controller: 0x00 control (bit 0 enable, bits 10:8 number of the chip select, bit 16 chip select active; the others are modes
 * the ROM does not use), 0x04 divider (one byte takes 16 x (divider + 1) cycles), 0x08 data, 0x0C status (bit 0 busy, bit 1 a byte
 * came in, bit 2 room to send). Reading a byte before it is there, starting the next one before that, and letting go of the chip
 * with a byte that nobody took are failures. After a byte that was never finished nobody knows what the chip has understood:
 * another byte in the same selection is a failure. */
#include "harness.h"

#define DEAF_TIME  US(30)
#define BYTE_TIME  (16u * (KW_DT_SPI0_DIV + 1u))
#define EN         1u
#define SELECTED   0x10000u
#define BUSY       1u
#define RXVALID    2u
#define TXNF       4u

struct nor nor;
static uint32_t ctrl, clkdiv, rx, op, count, addr, busy_left, sent;
static uint64_t finished, deaf_until;
static int asleep, addr4, reset_enabled;
static int came, lost;                  /* came: a byte nobody has read; lost: the last byte is never finished */

void nor_model_reset(void)
{
    ctrl = rx = op = count = sent = 0;
    clkdiv = 0xFFFF;                    /* what a stage before may have left */
    finished = deaf_until = 0;
    reset_enabled = came = lost = 0;
    asleep = nor.asleep;                /* the chip is not reset together with the SoC here: the harder case */
    addr4 = nor.addr4;
    busy_left = nor.busy_polls;
}

void nor_end(void)
{
    CHECK(!(ctrl & SELECTED), "NOR is still selected at the jump");
}

static uint32_t chip_byte(uint32_t tx)          /* one byte in, one byte out while the chip is selected */
{
    uint32_t n = count++, addr_bytes = addr4 ? 4 : 3;

    if (nor.absent)
        return 0xFF;
    if (!n) {
        op = tx;
        addr = 0;
        if (op == 0x02 || op == 0x06 || op == 0x20 || op == 0x52 || op == 0xD8 || op == 0xC7 || op == 0x60 || op == 0x01)
            t_fail("NOR command %02x writes or erases", op);
        else if (op != 0x03 && op != 0x05 && op != 0x66 && op != 0x99 && op != 0xAB)
            t_fail("NOR command %02x is not in contract 3.2", op);
    }
    if (now < deaf_until || (asleep && op != 0xAB)) {
        op = 0;                                 /* ignored to the end of this selection */
        return 0xFF;
    }
    if (op == 0x05 && n) {
        if (!busy_left)
            return 0;
        busy_left--;
        return 1;
    }
    if (op == 0x03 && !busy_left) {             /* a busy chip does not answer a read */
        if (n && n <= addr_bytes)
            addr = addr << 8 | tx;
        else if (n) {
            if (n == addr_bytes + 1 || addr % 512 == 0)
                judge_read(3, 0, addr);
            return nor_mem[addr++ % (nor.size ? nor.size : NOR_SIZE)];
        }
    }
    return 0xFF;
}

static void deselected(void)                    /* a command without data takes effect now */
{
    if (count == 1 && op == 0xAB) {
        asleep = 0;
        deaf_until = now + DEAF_TIME;
    }
    if (count == 1 && op == 0x99 && reset_enabled) {
        addr4 = 0;
        deaf_until = now + DEAF_TIME;
    }
    reset_enabled = count == 1 && op == 0x66;
    count = 0;
    op = 0;
}

static int dead(void)
{
    return nor.spi_dead || (nor.spi_stops_at && sent >= nor.spi_stops_at);
}

static int in_bad_block(void)           /* is the byte that is about to be sent the last one of nor.bad_block? */
{
    return nor.bad_block && op == 0x03 && count > (addr4 ? 4u : 3u) && addr == 512 * nor.bad_block + 511;
}

static int busy(void)
{
    return lost || now < finished;
}

uint32_t spi_rd(uint32_t off, uint32_t size)
{
    CHECK(size == 4, "SPI register %02x read with size %u", off, size);
    if (nor.spi_dead)
        return nor.spi_dead == SPI_READS_FF ? 0xFFFFFFFFu : 0;
    if (off == 0x0C)
        return dead() ? BUSY : busy() ? BUSY | TXNF : came ? RXVALID | TXNF : TXNF;
    CHECK(off == 0x08, "SPI register %02x read", off);
    CHECK(came && !busy(), "SPI data read before the byte is finished, or twice");
    came = 0;
    return rx;
}

void spi_wr(uint32_t off, uint32_t size, uint32_t v)
{
    CHECK(size == 4, "SPI register %02x written with size %u", off, size);
    if (off == 0x00) {
        CHECK(!v || v == EN || v == (EN | SELECTED), "SPI control %08x: a mode the flash does not know", v);
        CHECK(!v || dead() || !busy(), "the SPI chip select changes while a byte is on its way");
        CHECK(!(v & EN) || clkdiv == KW_DT_SPI0_DIV, "the SPI controller is switched on with divider %u", clkdiv);
        CHECK(!(ctrl & SELECTED) || (v & SELECTED) || !v || dead() || !came, "the SPI chip is let go, and nobody took its last byte");
        CHECK(!(v & SELECTED) || (ctrl & EN), "the SPI chip is selected by a controller that was off");
        if ((ctrl & SELECTED) && !(v & SELECTED))
            deselected();
        if (!v)
            lost = came = 0;
        ctrl = v;
    } else if (off == 0x04) {
        CHECK(!(ctrl & EN), "the SPI divider is written while the controller is on");
        clkdiv = v;
    } else if (off == 0x08) {
        CHECK(ctrl == (EN | SELECTED), "SPI byte sent while no chip is selected");
        CHECK(!lost, "SPI byte %02x sent after one that was never finished", v);
        CHECK(dead() || (!busy() && !came), "SPI byte %02x sent before the last one came back", v);
        sent++;
        lost = dead() || sent == nor.spi_loses || in_bad_block();            /* the chip does not see it */
        rx = lost ? 0xFF : chip_byte(v & 0xFFu);
        came = !lost;
        finished = now + BYTE_TIME;
    } else {
        t_fail("SPI register %02x written", off);
    }
}

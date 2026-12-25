/* kw-bl1: driver "spi_nor", class flash: a SPI NOR flash with 24-bit addresses on a controller of class spi, "bus" of its
 * device. Opcodes: 0xAB wake, 0x66/0x99 reset, 0x05 status, 0x03 read, 0x06 + 0x02 program (state words only); there is no
 * erase. scripts/check_names.py reads this file and refuses any other one.
 *
 * A byte that the controller does not finish ends the transfer there: with one address byte missing, the flash would take the
 * data for the address. */
#include <kw/bl1.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/spi.h>

/* The end of a transfer; r: what its last byte brought. */
static int end(const struct kw_device *bus, uint32_t r)
{
    kw_spi_cs(bus, 0);
    return r == KW_SPI_TIMEOUT ? -1 : 0;
}

static int op(const struct kw_device *bus, uint32_t code)
{
    uint32_t r;

    kw_spi_cs(bus, 1);
    r = kw_spi_xfer(bus, code);
    return end(bus, r);
}

/* The three address bytes behind an opcode; r and the result: as for end(). */
static uint32_t address(const struct kw_device *bus, uint32_t r, uint32_t off)
{
    uint32_t n;

    for (n = 3; n && r != KW_SPI_TIMEOUT; n--, off <<= 8)
        r = kw_spi_xfer(bus, off >> 16);
    return r;
}

static int wait_ready(const struct kw_device *bus, uint32_t ms)
{
    uint32_t st;

    for (; ms; ms--) {
        kw_delay_ms(1);
        kw_spi_cs(bus, 1);
        st = kw_spi_xfer(bus, 0x05);
        if (st != KW_SPI_TIMEOUT)
            st = kw_spi_xfer(bus, 0xFF);
        if (end(bus, st))
            break;
        if (!(st & 1u))
            return 0;
    }
    return -1;                                          /* no chip (0xFF), busy for ever, or a dead controller */
}

static int spi_nor_init(const struct kw_device *dev)
{
    const struct spi_nor_cfg *c = dev->cfg;

    kw_spi_init(c->bus);
    op(c->bus, 0xAB);                                   /* out of deep power-down, should a firmware have left it there; */
    kw_delay_ms(1);                                     /* if this one gets lost, a sleeping flash is never ready below */
    if (op(c->bus, 0x66) || op(c->bus, 0x99))
        return -1;
    return wait_ready(c->bus, 500);                     /* an erase cut by the reset may still run */
}

static int spi_nor_read(const struct kw_device *dev, uint32_t first, uint32_t blk, uint8_t *dst)
{
    const struct spi_nor_cfg *c = dev->cfg;
    uint32_t r, len = 512;

    if (first > KW_BL1_NOR_CEIL >> 9 || blk >= (KW_BL1_NOR_CEIL >> 9) - first)
        return -1;                                      /* behind the slots: nothing is sent */
    kw_spi_cs(c->bus, 1);
    r = kw_spi_xfer(c->bus, 0x03);
    r = address(c->bus, r, (first + blk) << 9);
    for (; len && r != KW_SPI_TIMEOUT; len--) {
        r = kw_spi_xfer(c->bus, 0xFF);
        *dst++ = (uint8_t)r;
    }
    return end(c->bus, r);
}

static int spi_nor_program(const struct kw_device *dev, uint32_t off, const uint8_t *src, uint32_t len)
{
    const struct spi_nor_cfg *c = dev->cfg;
    uint32_t r;
    int e;

    /* A tried word in block 1, the state record, of slot 3 or 4 (contract 2.5, 3): BL1 has nothing else to write. */
    if (len != 4u || (off & 15u) || (off & 511u) - 32u > 48u || (off >> 9 != 256u + 1u && off >> 9 != 1152u + 1u))
        return -1;
    if (op(c->bus, 0x06))
        return -1;
    kw_spi_cs(c->bus, 1);
    r = kw_spi_xfer(c->bus, 0x02);
    r = address(c->bus, r, off);
    for (; len && r != KW_SPI_TIMEOUT; len--)
        r = kw_spi_xfer(c->bus, *src++);
    e = end(c->bus, r);
    return wait_ready(c->bus, 20) ? -1 : e;             /* the wait in any case: it may program what it got */
}

const struct kw_flash_ops spi_nor_api = {
    .init = spi_nor_init,
    .read = spi_nor_read,
    .program = spi_nor_program,
};

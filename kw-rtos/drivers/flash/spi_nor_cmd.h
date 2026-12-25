/* SPI NOR flash: what the devicetree driver (spi_nor.c) and the interface with callbacks (spinor_cb.c) have in common:
 * waiting for the chip, the write enable, finding out whether a chip is there.
 *
 * Static functions over five that the including file defines before it includes this header:
 *
 *   nor_dev_t                                        type of its handle
 *   int nor_cmd(nor_dev_t d, uint32_t op)            one chip-select cycle with the opcode alone
 *   int nor_get(nor_dev_t d, uint32_t op, uint8_t *v, uint32_t n)      one cycle: the opcode, then n bytes into v
 *   uint32_t nor_pause(nor_dev_t d, uint32_t us)     waits; returns the microseconds that are KNOWN to have passed: 0 if
 *                                                    nobody knows. Such a file defines NOR_MAX_POLLS
 *   void nor_delay(nor_dev_t d, uint32_t us)         lets this time pass for certain; with KW_CFG_SPI_NOR_SOFT_RESET only
 *   uint8_t *nor_state(nor_dev_t d)                  one byte of the device: NOR_ST_*
 *
 * All results are KW_*. Thread or boot; the caller keeps everybody else away from the chip. */
#ifndef DRV_SPI_NOR_CMD_H
#define DRV_SPI_NOR_CMD_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>

/* Commands that every chip has (JEDEC). */
#define NOR_OP_WREN     0x06u       /* write enable */
#define NOR_OP_RDSR     0x05u       /* read status register 1 */
#define NOR_OP_RDID     0x9Fu       /* read the JEDEC ID */
#define NOR_OP_READ     0x03u
#define NOR_OP_PP       0x02u       /* page program */
#define NOR_OP_SE4K     0x20u       /* erase 4 KiB */
#define NOR_OP_RSTEN    0x66u       /* reset enable, directly before */
#define NOR_OP_RST      0x99u       /* reset */
#define NOR_SR_WIP      0x01u       /* status register 1: a write is in progress */
#define NOR_SR_WEL      0x02u       /* write enable latch */
#define NOR_RESET_US    100u        /* after NOR_OP_RST: until then the chip answers nothing */
#define NOR_PAGE        256u        /* a program command stays inside one page */
#define NOR_SECTOR      4096u

/* State byte of a device; 0: not initialised. */
#define NOR_ST_READY    0x01u
#define NOR_ST_BUSY     0x02u       /* set from a write enable, or a command of the user, until the chip has been seen ready: it
                                     * may be at work */
#define NOR_ST_OTP      0x04u       /* the chip may still be in the OTP mode (spi_nor.c) */
#define NOR_ST_ERASE    0x08u       /* with NOR_ST_BUSY: an erase runs whose thread sleeps with the bus free (spi_nor.c) */
#define NOR_ST_ASKED    0x10u       /* somebody else has wanted the chip during that erase (spi_nor.c) */
#define NOR_ST_SIZE     0x20u       /* the ID and the table of the chip tell different sizes: it is not written (spi_nor.c) */

/* Reads the status register until the chip is ready. Never gives up before `ms` milliseconds (at most 600,000) are known to
 * have passed, and looks once more after the last pause: ten looks 100 us apart, then one per millisecond. */
static int nor_wait(nor_dev_t d, uint32_t ms)
{
    uint32_t waited = 0u, step = 100u;
#ifdef NOR_MAX_POLLS
    uint32_t polls = 0u;
#endif
    uint8_t sr;
    int r;

    for (;;) {
        r = nor_get(d, NOR_OP_RDSR, &sr, 1u);
        if (r != KW_OK)
            return r;
        if ((sr & NOR_SR_WIP) == 0u) {
            *nor_state(d) &= (uint8_t)~NOR_ST_BUSY;
            return KW_OK;
        }
        if (waited >= ms * 1000u)
            return KW_ETIMEOUT;
#ifdef NOR_MAX_POLLS
        if (++polls > NOR_MAX_POLLS)
            return KW_ETIMEOUT;
#endif
        waited += nor_pause(d, step);
        if (waited >= 1000u)
            step = 1000u;
    }
}

/* First step of every operation. A chip that is still at work, because the wait behind a write timed out or the bus failed
 * in it, ignores a read, and the bus then gives FFh, which must not pass for data: one look at the status, and no second
 * wait. */
static int nor_settle(nor_dev_t d)
{
    uint8_t sr;
    int r;

    if ((*nor_state(d) & NOR_ST_BUSY) == 0u)
        return KW_OK;
    r = nor_get(d, NOR_OP_RDSR, &sr, 1u);
    if (r != KW_OK)
        return r;
    if ((sr & NOR_SR_WIP) != 0u)
        return KW_ETIMEOUT;
    *nor_state(d) &= (uint8_t)~NOR_ST_BUSY;
    return KW_OK;
}

/* Write enable; the chip must show that it took it. KW_EIO: it did not. nor_wait() follows behind the command. */
static int nor_wren(nor_dev_t d)
{
    uint8_t sr;
    int r;

    *nor_state(d) |= NOR_ST_BUSY;
    r = nor_cmd(d, NOR_OP_WREN);
    if (r == KW_OK)
        r = nor_get(d, NOR_OP_RDSR, &sr, 1u);
    if (r != KW_OK)
        return r;
    return (sr & NOR_SR_WEL) != 0u ? KW_OK : KW_EIO;
}

/* Reads the ID of the chip. ms: how long an erase may still run that a reset of the CPU has cut off from its firmware.
 * KW_OK: id is valid and the chip is ready; KW_ENODEV: no chip answers; KW_ETIMEOUT: one answers but stays busy. */
static int nor_detect(nor_dev_t d, uint8_t id[3], uint32_t ms)
{
    uint32_t attempt;
    uint8_t sr;
    int r;

#if KW_CFG_SPI_NOR_SOFT_RESET
    r = nor_cmd(d, NOR_OP_RSTEN);
    if (r == KW_OK)
        r = nor_cmd(d, NOR_OP_RST);
    if (r != KW_OK)
        return r;
    nor_delay(d, NOR_RESET_US);     /* not nor_pause(): a chip that is not back yet looks like none at all */
#endif
    for (attempt = 0u;; attempt++) {
        r = nor_get(d, NOR_OP_RDID, id, 3u);
        if (r != KW_OK)
            return r;
        if (!((id[0] == 0x00u && id[1] == 0x00u) || (id[0] == 0xFFu && id[1] == 0xFFu)))
            return nor_wait(d, ms);
        if (attempt != 0u)
            return KW_ENODEV;
        r = nor_get(d, NOR_OP_RDSR, &sr, 1u);
        if (r != KW_OK)
            return r;
        if (sr == 0xFFu)
            return KW_ENODEV;           /* nobody drives the line */
        /* A busy chip does not give its ID. The erase may also have ended between the two reads: then the ID is there now. */
        if ((sr & NOR_SR_WIP) != 0u) {
            r = nor_wait(d, ms);
            if (r != KW_OK)
                return r;
        }
    }
}

/* Bytes of a chip by the capacity code of its ID, or 0: not one of 64 KiB to 16 MiB. */
static uint32_t nor_size(uint32_t code)
{
    return code >= 0x10u && code <= 0x18u ? 1u << code : 0u;
}

#endif /* DRV_SPI_NOR_CMD_H */

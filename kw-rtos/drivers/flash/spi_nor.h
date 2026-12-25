/* Driver spi_nor ("jedec,spi-nor"): SPI NOR flash behind class "flash", on any controller of class "spi". */
#ifndef DRV_SPI_NOR_H
#define DRV_SPI_NOR_H

#include <stdint.h>
#include <kw/drivers/spi.h>
#include <kw/span.h>

#define SPI_NOR_MAX_SIZE    0x01000000u     /* 16 MiB: what 3 address bytes reach */

struct spi_nor_family;                      /* spi_nor_parts.h */

/* Data of one chip: 56 bytes. The driver has no lock of its own: all of it changes under the lock of the bus, which every
 * operation holds. There is no copy of the protection in force: the chip is asked each time. */
struct spi_nor_data {
    struct kw_spi_config spi;               /* clock: the lower one of the node and of what the chip takes */
    uint32_t size;                          /* bytes: for the checks of what a caller says */
    struct kw_seal top;                     /* the same, sealed: for the last check of an address before it leaves */
    const struct spi_nor_family *fam;       /* what this maker does; for an unknown chip one that does nothing */
    uint16_t erase_min;                     /* 4096 or 256 */
    uint8_t id[3];                          /* JEDEC ID */
    uint8_t state;                          /* NOR_ST_* (spi_nor_cmd.h) */
    uint8_t st[3];                          /* the STORED values of the status registers. The registers show volatile settings,
                                             * too, which must never be written back for good */
    uint8_t part;                           /* KW_NOR_*, 0: unknown */
    uint8_t rd, wr;                         /* commands in use for reading and programming: rows of the tables in spi_nor.c */
    uint8_t ambiguous;                      /* 1: several parts have this ID and the node names none */
    uint8_t op_4k;                          /* opcode that erases 4 KiB; 0: there is none (an unknown chip) */
    uint8_t sec_now;                        /* number + 1 of the security register that the call which has the bus may change, 0:
                                             * none: for the last check of an address */
    uint32_t sec_open;                      /* kw_flash_sec_unlock(): the same for the next call. Atomic: every call closes it,
                                             * also one that is refused before it has the bus */
    /* Erase commands of this chip whose wait leaves the bus free. At most one runs: begun == ended, or begun == ended + 1.
     * Whoever sees its end first counts it, which need not be the thread that began it. 32 bits: hundreds of erases of others
     * may end while that thread sleeps, and a count that wraps would show its own as still running. */
    uint32_t begun, ended;
    uint8_t failed;                         /* how the last eight ended, the newest in bit 0; 1: with an error */
    /* A stored status write whose end was not read back: the chip may hold the new value, and st[] holds the old one. */
    uint8_t unsure;                         /* bit n: register n + 1; until a stored write of it is read back. NOR_UNSURE_QE */
    uint8_t asked[2];                       /* registers 1, 2: the one-time and lock bits that such a write was to change */
};

/* Start of a chip, for probe and resume: finds out what it is, resets it, enables four lines if the board has them, chooses
 * the commands and applies kw,protect-at-start. A chip whose ID and table (SFDP) tell different sizes starts with the smaller
 * one and is not written: NOR_ST_SIZE. Can be repeated.
 *   KW_OK
 *   KW_ENODEV    no chip answers (the driver core takes that for "not fitted"), or the node names a part with another ID
 *   KW_ETIMEOUT  a chip answers but stays busy for 10 x kw,erase-timeout-ms
 *   KW_ENOTSUP   the chip is larger than 16 MiB, or kw,protect-at-start on a chip without protection
 *   KW_EINVAL    nothing tells the size, or something that no such chip has, the chip is smaller than the node says, or a
 *                malformed kw,protect-at-start
 *   KW_EIO       two reads of the status registers differ, or the protection did not set
 *   KW_ERANGE, KW_EPERM, KW_EPROT   kw,protect-at-start cannot be set: kw_flash_protect()
 *   other        an error of the bus controller, unchanged
 * Thread or boot. */
int spi_nor_hw_init(const struct kw_device *dev);

#endif /* DRV_SPI_NOR_H */

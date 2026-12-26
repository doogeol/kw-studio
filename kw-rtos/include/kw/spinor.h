/* kw-rtos: SPI NOR flash behind two functions of the application, for firmware without a devicetree node for its flash (or
 * without the driver model at all): a block device for kw_fs_mount().
 *
 * One line, 3 address bytes, 4 KiB sectors. A board that describes its flash in the devicetree uses the device instead
 * (kw/drivers/flash.h), which knows protection, four lines and the security registers.
 *
 * Every request is checked against the size of the chip, twice (kw/guard.h). What is NOT here: this driver knows no partitions,
 * so nothing keeps its user from writing over a boot slot or another part of the chip that holds something else.
 *
 * The two functions may use an SPI bus of class "spi" only for a chip that no devicetree node describes: the bus API refuses the
 * chip select of a flash node (kw/drivers/spi.h). To protect such a chip, describe it and use the device. */
#ifndef KW_SPINOR_H
#define KW_SPINOR_H

#include <stdint.h>
#include <kw/blockdev.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One chip. The application sets the first four members; the object must stay valid while its block device is in use. */
typedef struct kw_spinor {
    /* Drives the chip select: on = 1 asserts it (low), 0 releases it. */
    void (*select)(void *ctx, int on);
    /* Clocks `len` bytes. tx == NULL sends 0xFF; rx == NULL discards. */
    void (*xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, uint32_t len);
    /* Called between two looks at the status while the chip is busy (an erase takes about 50 ms, a page program 1 ms). It
     * may return at once or sleep: nobody knows how long it takes, so the wait ends after 4,000,000 looks. NULL: the driver
     * sleeps itself, and the wait ends after 100 ms (program) or 3000 ms (erase). */
    void (*wait)(void *ctx);
    void *ctx;                  /* first argument of the three */
    uint32_t size;              /* bytes; filled in by kw_spinor_init() */
    uint8_t id[3];              /* JEDEC ID: maker, type, capacity */
    uint8_t state;              /* private */
    struct kw_seal top;         /* private: size, for the last check before an address is sent */
    kw_blockdev_t dev;          /* pass &dev to kw_fs_mount() */
} kw_spinor_t;

/* Detects the chip and fills in nor->dev: 4 KiB blocks, read and program size 1. Set select, xfer, wait and ctx first.
 *   size_bytes   size of the chip, a multiple of 4 KiB from 16 KiB to 16 MiB; 0: take it from the JEDEC ID. Less than the ID
 *                tells: the rest of the chip is out of reach
 * KW_OK; KW_EIO: no flash answers or it stays busy; KW_EINVAL: select or xfer is NULL, the size is out of range, more than the
 * ID tells or, with 0, not told by the chip. The functions of nor->dev return 0 or a negative KW_* code; KW_EINVAL: a block or
 * a piece outside the chip or its block, buf NULL; KW_EGUARD: see kw/guard.h; after a program or erase that timed out they
 * return KW_ETIMEOUT as long as the chip is still at work. Thread, or before the scheduler starts. */
int kw_spinor_init(kw_spinor_t *nor, uint32_t size_bytes);

#ifdef __cplusplus
}
#endif
#endif /* KW_SPINOR_H */

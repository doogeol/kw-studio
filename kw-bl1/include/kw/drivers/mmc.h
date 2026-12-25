/* kw-bl1, class mmc: an eMMC host controller, and the eMMC device behind it (drivers/mmc/mmc_core.c), which is the only user of
 * the host functions. One data line, single blocks, polling. Results: 0 = done, -1 = failed. */
#ifndef KW_DRIVERS_MMC_H
#define KW_DRIVERS_MMC_H
#include <kw/device.h>

/* The commands BL1 sends: indices of kw_mmc_ops.word. CMD0_INIT is CMD0 behind the 74 clocks of the identification. */
enum { KW_MMC_CMD0_INIT, KW_MMC_CMD0, KW_MMC_CMD1, KW_MMC_CMD2, KW_MMC_CMD3, KW_MMC_CMD6, KW_MMC_CMD7, KW_MMC_CMD13,
       KW_MMC_CMD17, KW_MMC_CMD23, KW_MMC_CMD24, KW_MMC_CMD25, KW_MMC_NCMD };

struct kw_mmc_ops {
    int (*init)(const struct kw_device *dev);                           /* controller from reset; never waits for DAT0 */
    int (*set_clock)(const struct kw_device *dev, uint32_t div);        /* div in the encoding of the IP */
    int (*cmd)(const struct kw_device *dev, uint32_t word, uint32_t arg, uint32_t *resp);
    int (*read512)(const struct kw_device *dev, uint8_t *dst);          /* data phase of CMD17 */
    int (*write512)(const struct kw_device *dev, const uint8_t *src);   /* data phase of CMD24, CMD25 with the programming */
    uint32_t word[KW_MMC_NCMD];                                         /* the host's own command word of each command */
};

KW_INLINE int kw_mmc_host_init(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_mmc_ops)->init(dev);
}

KW_INLINE int kw_mmc_host_clock(const struct kw_device *dev, uint32_t div)
{
    return KW_API(dev, struct kw_mmc_ops)->set_clock(dev, div);
}

KW_INLINE int kw_mmc_host_cmd(const struct kw_device *dev, uint32_t i, uint32_t arg, uint32_t *resp)
{
    const struct kw_mmc_ops *o = KW_API(dev, struct kw_mmc_ops);

    return o->cmd(dev, o->word[i], arg, resp);
}

KW_INLINE int kw_mmc_host_read512(const struct kw_device *dev, uint8_t *dst)
{
    return KW_API(dev, struct kw_mmc_ops)->read512(dev, dst);
}

KW_INLINE int kw_mmc_host_write512(const struct kw_device *dev, const uint8_t *src)
{
    return KW_API(dev, struct kw_mmc_ops)->write512(dev, src);
}

/* The eMMC device. area = 0 user area, 1 or 2 boot area; selected when it changes (CMD6 + CMD13). */
/* Host reset, CMD0, CMD1 (about 1 s at most), CMD2, CMD3, CMD7, transfer clock. Nothing protects the answer "byte addresses": such a
 * device has to refuse a CMD17 at KW_BL1_LBA_ODD, and all of it is done a second time. Overwrites bl1_blk. */
int  kw_mmc_init(const struct kw_device *dev);
/* Block blk of the slot that begins at block first; retried once from reset. Before a block whose number is a multiple of 512 the
 * one behind it is read, too. Another area, first outside of the slots (KW_BL1_LBA_FLOOR, KW_BL1_LBA_CEIL), or a block behind their
 * end: -1, and nothing is sent. */
int  kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t first, uint32_t blk, uint8_t *dst);
/* Sets the 4 bytes at off of the state record at block lba to those at rec + off. Everything else that is written comes from the
 * device: the block is read again into rec just before. CMD23 (reliable) + CMD25, or CMD24; then CMD13. Never repeated; after an
 * error the device is started again from reset, because a refused block can leave it in the receive state. Another block than the
 * state records of slot 3 and 4, or an off that is no tried word: -1, and nothing is sent. */
int  kw_mmc_write(const struct kw_device *dev, uint32_t area, uint32_t lba, uint8_t *rec, uint32_t off);
int  kw_mmc_known(void);                            /* 1 = a device was identified, so its host has a clock */
void kw_mmc_done(const struct kw_device *dev);      /* CMD0: the device is idle */
#endif

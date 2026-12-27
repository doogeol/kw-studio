/* kw-rom: device class "mmc": an eMMC device on a host controller. Results: 0 = done, -1 = failed. */
#ifndef KW_DRIVERS_MMC_H
#define KW_DRIVERS_MMC_H
#include <kw/device.h>

/* The commands of contract 3.1, all that the ROM can send. CMD0_INIT is CMD0 behind the initial clocks. */
enum { KW_MMC_CMD0_INIT, KW_MMC_CMD0, KW_MMC_CMD1, KW_MMC_CMD2, KW_MMC_CMD3, KW_MMC_CMD6, KW_MMC_CMD7, KW_MMC_CMD13,
       KW_MMC_CMD17, KW_MMC_NCMD };

/* What a host driver offers to mmc_core.c. */
struct kw_mmc_ops {
    int (*init)(const struct kw_device *dev);   /* controller reset, power, identification clock; never waits for DAT0 */
    int (*set_clock)(const struct kw_device *dev, uint32_t div);        /* card clock divider in the IP's own encoding */
    int (*cmd)(const struct kw_device *dev, uint32_t word, uint32_t arg, uint32_t *resp);       /* waits for the answer and
                                                                         * the end of busy; resp may be 0 */
    int (*read512)(const struct kw_device *dev, uint8_t *dst);  /* data of the CMD17 just sent; dst word aligned */
    uint32_t word[KW_MMC_NCMD];                 /* the host's own command word of each command */
};
KW_INLINE int kw_mmc_host_init(const struct kw_device *dev) { return KW_API(dev, struct kw_mmc_ops)->init(dev); }
KW_INLINE int kw_mmc_host_clock(const struct kw_device *dev, uint32_t div)
{ return KW_API(dev, struct kw_mmc_ops)->set_clock(dev, div); }
KW_INLINE int kw_mmc_host_read512(const struct kw_device *dev, uint8_t *dst)
{ return KW_API(dev, struct kw_mmc_ops)->read512(dev, dst); }
KW_INLINE int kw_mmc_host_cmd(const struct kw_device *dev, uint32_t i, uint32_t arg, uint32_t *resp)
{ const struct kw_mmc_ops *o = KW_API(dev, struct kw_mmc_ops); return o->cmd(dev, o->word[i], arg, resp); }

/* The eMMC device on a host: drivers/mmc/mmc_core.c, the only user of the four calls above. */
/* Host reset, supply ramp, CMD0, CMD1 (about 1 s at most), CMD2, CMD3, CMD7, transfer clock. Nothing protects the answer "byte
 * addressing": such a device has to refuse a CMD17 at KW_ROM_LBA_ODD, and all of it is done a second time. Overwrites rom_blk. */
int  kw_mmc_init(const struct kw_device *dev);
/* Block blk of the slot that begins at block first of area 0 (user area), 1 or 2 (boot area): selects the area when it changes
 * (CMD6 + CMD13), then CMD17; before a block whose number is a multiple of 512, one more CMD17 for the second block behind it. After any
 * error once more from a new kw_mmc_init(). Another area, first outside of the slots (KW_ROM_LBA_FLOOR, KW_ROM_LBA_CEIL), or a
 * block behind their end: -1, and nothing is sent. */
int  kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t first, uint32_t blk, uint8_t *dst);
int  kw_mmc_known(void);                                /* 1 = a device was identified, so its host has a clock */
void kw_mmc_done(const struct kw_device *dev);          /* CMD0: device idle, user area selected */
#endif

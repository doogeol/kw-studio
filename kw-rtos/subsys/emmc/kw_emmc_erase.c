/* eMMC subsystem: trim and discard, option KW_CFG_EMMC_ERASE.
 * TEMPORARY stand-in: the sequence CMD35, CMD36, CMD38 is not written yet, so the answer is that of a device without it. */
#include <kw/emmc.h>
#include <kw/kw_export.h>

#if KW_CFG_EMMC_ERASE
int kw_emmc_erase(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t mode)
{
    (void)dev; (void)area; (void)block; (void)count; (void)mode;
    return KW_ENOTSUP;
}
KW_EXPORT(mmc, kw_emmc_erase);
#endif

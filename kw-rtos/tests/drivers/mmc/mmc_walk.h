/* The eMMC protocol, as little of it as a test of a host controller needs: single commands, the way from CMD0 to the
 * transfer state, transfers of blocks of the user area. It uses the operations of the host only and stops at the first
 * error, without a repeat. The caller owns the lock of the host, or each command takes it for itself (mmc_door.h). */
#ifndef MMC_WALK_H
#define MMC_WALK_H

#include "mmc_door.h"

#define WALK_RCA 0x00010000u
/* The request of the last command, with what the host has put into it. */
extern struct kw_mmc_req walk_req;

/* One command without data. The result of the host. */
int walk_cmd(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t flags);
/* One command with data: n blocks at buf. dir: KW_MMC_DATA_*. */
int walk_data(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t dir, void *buf, uint32_t n, uint32_t ms);
/* set_ios of the host. */
int walk_ios(const struct kw_device *dev, uint32_t hz, uint32_t width, uint32_t timing);
/* Waits up to one second for the end of busy. KW_OK, KW_ETIMEOUT. */
int walk_busy(const struct kw_device *dev);
/* CMD0 to CMD7, then the clock and the width: 52 MHz with high-speed timing for hz > 26,000,000. KW_ENODEV: nothing answers
 * CMD1. *sector: whether the device takes sector numbers. */
int walk_up(const struct kw_device *dev, uint32_t hz, uint32_t width, int *sector);
/* The device back to the transfer state behind a failed command: CMD13, CMD12 if it asks for it, busy. */
int walk_settle(const struct kw_device *dev);
/* n blocks from `block` on: CMD17 or CMD24 for one, CMD23 and CMD18 or CMD25 for more; then the end of busy. */
int walk_rw(const struct kw_device *dev, int sector, uint32_t block, void *buf, uint32_t n, uint32_t dir);

#endif /* MMC_WALK_H */

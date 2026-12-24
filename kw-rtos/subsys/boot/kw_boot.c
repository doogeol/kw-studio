/* kw-rtos: the firmware's side of the shared block at the base of data RAM (kw/boot_share.h): checks and copies the
 * information block, takes the request of the last run, writes the one for the next start. */
#include <stddef.h>
#include <kw/boot.h>
#include <kw/crc.h>
#include <kw/kw_arch.h>
#include <kw/kw_err.h>
#include <kw/kw_export.h>
#include <kw/storage.h>

static struct kw_boot_info info;        /* version 0: there was no valid block */
static uint32_t request_bits;
static volatile uint8_t trial;          /* a trial that nobody has confirmed yet */

/* A rate that is known and wrong. An earlier stage may say 0, "unknown", as long as it has not touched the clock tree. */
static int wrong_clock(void)
{
    return info.clk_hz != KW_CFG_CPU_HZ && (info.clk_hz != 0 || (info.flags & KW_BOOT_F_CLK));
}

KW_USED int kw_boot_init(void)
{
    struct kw_boot_req *rq = &KW_BOOT_SHARE->req;
    uint32_t keep = 0;

    info = KW_BOOT_SHARE->info;
    if (info.version != KW_BOOT_SHARE_VERSION || info.crc != kw_crc32(0, &info, offsetof(struct kw_boot_info, crc))) {
        info.version = 0;
    } else {
        if (info.cores > KW_BOOT_NUM_CPUS || (!KW_CFG_BOARD_CLOCK_INIT && wrong_clock()))
            kw_fatal_hook(6, NULL);
        if (info.fw_how == KW_BOOT_HOW_TRIAL || info.bl1_how == KW_BOOT_HOW_TRIAL)
            keep = KW_BOOT_REQ_TRIAL_SENT;
    }
    trial = keep != 0;
    /* The data cache is still off: what is written here is in RAM. */
    request_bits = 0;
    if (rq->magic == KW_BOOT_REQ_MAGIC && rq->check == ~rq->cmd) {
        request_bits = rq->cmd & ~(uint32_t)KW_BOOT_REQ_LOADER_BITS;
        rq->cmd &= keep;                /* the bits of the earlier stages have acted, too */
        rq->check = ~rq->cmd;
    }
    return info.version ? KW_OK : KW_ENOENT;
}

const struct kw_boot_info *kw_boot_info(void)
{
    return info.version ? &info : NULL;
}
KW_EXPORT_HEADER(boot, "kw/boot.h");
KW_EXPORT(boot, kw_boot_info);

uint32_t kw_boot_cores(void)
{
    if (!info.version)
        return 1;
    return info.cores < KW_CFG_NUM_CORES ? info.cores : KW_CFG_NUM_CORES;
}

int kw_boot_clock_ready(void)
{
    return info.version && (info.flags & KW_BOOT_F_CLK) && info.clk_hz == KW_CFG_CPU_HZ;
}

uint32_t kw_boot_request_bits(void)
{
    return request_bits;
}

int kw_boot_trial_pending(void)
{
    return trial;
}

void kw_boot_trial_end(void)
{
    trial = 0;
}

int kw_boot_request(uint32_t set, uint32_t clear)
{
    struct kw_boot_req *rq = &KW_BOOT_SHARE->req;
    uint32_t cmd = rq->magic == KW_BOOT_REQ_MAGIC && rq->check == ~rq->cmd ? rq->cmd : 0;

    cmd = (cmd & ~clear) | set;
    rq->magic = KW_BOOT_REQ_MAGIC;
    rq->cmd = cmd;
    rq->check = ~cmd;
    /* Whole cache lines, from the base of the block on, which is one of data RAM. */
    kw_arch_dcache_clean(KW_BOOT_SHARE, 64);
    return KW_OK;
}

void kw_boot_reset(void)
{
    (void)kw_storage_sync_all();
    kw_arch_reset();
}

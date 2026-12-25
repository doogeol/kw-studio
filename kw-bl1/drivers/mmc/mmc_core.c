/* kw-bl1, class mmc: the eMMC device behind a host controller: identification, choice of the boot area, read and write of one
 * block. "dev" is the host; everything that depends on the controller is behind the kw_mmc_host_*() functions, and a command
 * is named by its index KW_MMC_CMD*. One data line, single blocks, polling. This is the only file that sends commands:
 * scripts/check_names.py checks it. */
#include <kw/bl1.h>
#include <kw/drivers/mmc.h>

/* What gives an address its meaning, behind every guard: bit 8 = the device takes sector numbers, bits 7:0 = the area selected
 * last. Kept twice, the second time inverted: when a stray write hit one of them, neither is believed and nothing is sent. */
#define BY_SECTOR 0x100u
KW_HOST_STATIC uint32_t mmc_state[2];

static void keep(uint32_t state)
{
    mmc_state[0] = state;
    mmc_state[1] = ~state;
}

static int damaged(void)
{
    return mmc_state[0] != ~mmc_state[1];
}

/* An identification that ends half way. The image that starts now comes from another medium or the stream, nobody calls
 * kw_mmc_done(), and the device has to be idle at the jump all the same (contract 7): so CMD0 goes out here. */
static int give_up(const struct kw_device *dev)
{
    kw_mmc_done(dev);
    return -1;
}

static int identify(const struct kw_device *dev)
{
    const struct kw_mmc_cfg *c = dev->cfg;      /* the members that every host of the class begins with */
    uint32_t r, n;

    mmc_state[1] = mmc_state[0];        /* nothing is known until the device has answered */
    if (kw_mmc_host_init(dev))
        return -1;
    kw_delay_ms(c->power_ms);           /* >= 74 clocks at 400 kHz; the supply, if BL1 is the first to use it */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD0_INIT, 0, 0))   /* whatever DAT0 shows: legal in every state */
        return -1;                      /* it has no answer: the host is dead or DAT0 stays low, and more commands take minutes */
    for (n = 0; ; n++) {
        if (n == 1000)
            return give_up(dev);        /* not ready after about 1 s */
        if (!kw_mmc_host_cmd(dev, KW_MMC_CMD1, 0x40FF8080u, &r)) {
            if (r & 0x80000000u)
                break;
        } else {
            if (n >= 50)
                return give_up(dev);    /* silent: no device */
            if (kw_mmc_host_cmd(dev, KW_MMC_CMD0_INIT, 0, 0))   /* it may have missed CMD0 while its supply was rising */
                return -1;
        }
        kw_delay_ms(1);
    }
    keep((r >> 22) & BY_SECTOR);        /* bit 30; CMD0 selected area 0 */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD2, 0, 0) || kw_mmc_host_cmd(dev, KW_MMC_CMD3, 1u << 16, &r) ||
        kw_mmc_host_cmd(dev, KW_MMC_CMD7, 1u << 16, &r) || kw_mmc_host_clock(dev, c->div_xfer))
        return give_up(dev);
    return 0;
}

/* No CRC protects bit 30 of the answer to CMD1. If it gets lost, BL1 would send 512 times the block number, to a write as well,
 * and the device would take it. So "byte addresses" has to be said twice. The other way round the device refuses: no state
 * block has a number that is a legal byte address. */
int kw_mmc_init(const struct kw_device *dev)
{
    if (identify(dev))
        return -1;
    return mmc_state[0] & BY_SECTOR ? 0 : identify(dev);
}

#define R1_ILLEGAL_COMMAND 0x00400000u  /* the command before this one: it had no answer */

/* A status (R1) without an error bit, state tran. */
static int good(uint32_t r)
{
    return (r & 0xFDF81E00u) == 0x0800u;
}

static int sw(const struct kw_device *dev, uint32_t arg)
{
    uint32_t r;

    if (kw_mmc_host_cmd(dev, KW_MMC_CMD6, arg, &r) || kw_mmc_host_cmd(dev, KW_MMC_CMD13, 1u << 16, &r))
        return -1;
    return (r & 0x1F80u) == 0x0900u ? 0 : -1;           /* tran, READY_FOR_DATA, no SWITCH_ERROR */
}

static int select_area(const struct kw_device *dev, uint32_t area)
{
    uint32_t mode = mmc_state[0] & BY_SECTOR;

    if (area == (mmc_state[0] & 0xFFu))
        return 0;
    keep(mode | 0xFFu);
    if (sw(dev, 0x02B30700u) || (area && sw(dev, 0x01B30000u | area << 8)))
        return -1;
    keep(mode | area);
    return 0;
}

int kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t lba, uint8_t *dst)
{
    uint32_t r, t;

    if (area > 2u || lba >= KW_BL1_LBA_CEIL)            /* behind the slots: nothing is sent. The area goes into a CMD6, where */
        return -1;                                      /* a larger number would change the boot configuration of the device */
    for (t = 0; t < 2; t++) {
        if (!damaged() && !(KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && select_area(dev, area)) &&
            !kw_mmc_host_cmd(dev, KW_MMC_CMD17, mmc_state[0] & BY_SECTOR ? lba : lba << 9, &r) && !kw_mmc_host_read512(dev, dst))
            return 0;
        if (kw_mmc_init(dev))           /* the one recovery, for every error: again from the controller reset */
            break;
    }
    return -1;
}

void kw_mmc_done(const struct kw_device *dev)
{
    /* The device has to be idle at the jump (contract 7): once more when the host did not take the command. */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD0, 0, 0))
        kw_mmc_host_cmd(dev, KW_MMC_CMD0, 0, 0);
}

int kw_mmc_write(const struct kw_device *dev, uint32_t area, uint32_t lba, const uint8_t *src)
{
    uint32_t r, cmd = KW_MMC_CMD24;

    /* Block 1, the state record, of slot 3 or 4 (contract 3): BL1 has nothing else to write. */
    if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT ? area - 1u > 1u || lba != 128u + 1u :
        area || (lba != 2048u + 256u + 1u && lba != 2048u + 1152u + 1u))
        return -1;
    if (damaged())
        goto fail;
    if (!(KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && select_area(dev, area))) {
        if (KW_CFG_BL1_EMMC_RELIABLE) {
            if (!kw_mmc_host_cmd(dev, KW_MMC_CMD23, 0x80000001u, &r)) {
                if (good(r))            /* an error bit: the device says no, and gets a plain write */
                    cmd = KW_MMC_CMD25; /* reliable write of one sector: old or new after a power cut */
            } else if (kw_mmc_host_cmd(dev, KW_MMC_CMD13, 1u << 16, &r) || !good(r ^ R1_ILLEGAL_COMMAND)) {
                goto fail;              /* no answer, and not because the device does not know CMD23: no plain write then */
            }
        }
        if (!kw_mmc_host_cmd(dev, cmd, mmc_state[0] & BY_SECTOR ? lba : lba << 9, &r) && !kw_mmc_host_write512(dev, src) &&
            !kw_mmc_host_cmd(dev, KW_MMC_CMD13, 1u << 16, &r) && good(r))
            return 0;
    }
fail:
    kw_mmc_init(dev);                   /* a refused block can leave the device in the receive state: start it again; */
    return -1;                          /* the write is not repeated (no trial then) */
}

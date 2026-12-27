/* kw-rom: eMMC device: identification, choice of the area, read of single blocks. Commands 0, 1, 2, 3, 6, 7, 13 and 17
 * only, one data line, at most 400 kHz until CMD7 and at most 20 MHz after it (contract 3.1). There is one recovery
 * for every error: everything again from the controller reset. */
#include <kw/rom.h>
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
    mmc_state[1] = mmc_state[0];        /* what identify() noted is believed no longer: damaged() from here on */
    kw_mmc_done(dev);
    return -1;
}

static int identify(const struct kw_device *dev)
{
    const struct kw_mmc_cfg *c = dev->cfg;              /* the common members come first in the cfg of every host */
    uint32_t r, n;

    mmc_state[1] = mmc_state[0];        /* nothing is known until the device has answered */
    if (kw_mmc_host_init(dev))
        return -1;
    kw_delay_ms(c->power_ms);                          /* supply ramp of the device; >= 74 clocks at 400 kHz */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD0_INIT, 0, 0))   /* sent whatever DAT0 shows: legal in every state */
        return -1;                                      /* no answer is due: the host is dead or DAT0 stays low */
    for (n = 0; ; n++) {
        if (n == 1000)
            return give_up(dev);                        /* not ready after about 1 s */
        if (!kw_mmc_host_cmd(dev, KW_MMC_CMD1, 0x40FF8080u, &r)) {
            if (r & 0x80000000u)
                break;
        } else {
            if (n >= 50)
                return give_up(dev);                    /* silent: no device */
            /* It may have missed CMD0 while its supply was rising, or be ready with its answer lost: no CMD1 before a CMD0. */
            if (kw_mmc_host_cmd(dev, KW_MMC_CMD0_INIT, 0, 0))
                return give_up(dev);                    /* the host did not send it: again from the controller reset */
        }
        kw_delay_ms(1);
    }
    keep((r >> 22) & BY_SECTOR);        /* bit 30; CMD0 selected area 0 */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD2, 0, 0) || kw_mmc_host_cmd(dev, KW_MMC_CMD3, 1u << 16, &r) ||
        kw_mmc_host_cmd(dev, KW_MMC_CMD7, 1u << 16, &r) || kw_mmc_host_clock(dev, c->div_xfer))
        return give_up(dev);
    return 0;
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

/* One block: 0 when the device took the address and the data came. */
static int block(const struct kw_device *dev, uint32_t arg, uint8_t *dst)
{
    uint32_t r;

    return kw_mmc_host_cmd(dev, KW_MMC_CMD17, arg, &r) || (r & 0xC0000000u) || kw_mmc_host_read512(dev, dst);
}

/* The answer to CMD1 is the only one without a CRC, and its bit 30 decides what every address means. "Byte" where it is "sector"
 * would read wrong blocks that exist, and a confirmed image would count as unconfirmed. So "byte", which only devices up to 2 GB
 * say, is believed when the device behaves so and says it twice: it has to refuse a block at an address that is no multiple of
 * 512. A device that counts sectors delivers that one, block 1 of slot 1, and is not used. "Sector" is tested in kw_mmc_read().
 * What rom_blk holds is lost; no caller needs it. */
int kw_mmc_init(const struct kw_device *dev)
{
    if (identify(dev))
        return -1;
    if (mmc_state[0] & BY_SECTOR)
        return 0;
    if ((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && select_area(dev, 1)) || !block(dev, KW_ROM_LBA_ODD, rom_blk))
        return give_up(dev);
    return identify(dev);               /* the refused block may have left an error behind; and "byte" a second time */
}

_Static_assert(!(KW_ROM_LBA_CEIL & 511u) && (KW_ROM_LBA_ODD & 511u) && KW_ROM_LBA_ODD == KW_ROM_LBA_FLOOR + 1u,
               "the two blocks behind a multiple of 512 lie below the ceiling; the odd address is misaligned in bytes");

/* A device with byte addresses that is asked by sector numbers refuses them, but for the multiples of 512: a foreign block. So the
 * second block behind such a one is read before it, and thrown away. Not the next one: behind the header of slot 1 or 2 that is the
 * state block, and an image whose state block a power cut has left unreadable has to start (contract 2.3). Block 2 of a slot is
 * padding, which nobody rewrites. first and blk come apart: a sum could have wrapped. */
int kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t first, uint32_t blk, uint8_t *dst)
{
    uint32_t t, lba = first + blk;      /* used behind the checks only, where it did not wrap */

    /* Outside of the slots: nothing is sent. The area goes into a CMD6: a larger number would change the boot configuration. */
    if (area > 2u || first - KW_ROM_LBA_FLOOR > KW_ROM_LBA_CEIL - KW_ROM_LBA_FLOOR || blk >= KW_ROM_LBA_CEIL - first)
        return -1;
    for (t = 0; t < 2; t++) {
        if (!damaged() && !(KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && select_area(dev, area)) &&
            !((mmc_state[0] & BY_SECTOR) && !(lba & 511u) && block(dev, lba + 2u, dst)) &&
            !block(dev, mmc_state[0] & BY_SECTOR ? lba : lba << 9, dst))
            return 0;
        if (kw_mmc_init(dev))                           /* the one recovery: again from the controller reset */
            break;
    }
    return -1;
}

int kw_mmc_known(void)
{
    return !damaged();
}

void kw_mmc_done(const struct kw_device *dev)
{
    /* The device has to be idle at the jump (contract 7): once more when the host did not take the command. */
    if (kw_mmc_host_cmd(dev, KW_MMC_CMD0, 0, 0))
        kw_mmc_host_cmd(dev, KW_MMC_CMD0, 0, 0);
}

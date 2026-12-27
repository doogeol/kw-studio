/* eMMC subsystem: identification and mode selection of the device behind a host, transfers with their recovery, boot areas,
 * suspend and hand-over.
 *
 * The host sends single commands and never waits for the device: every sequence, every wait and every repeat is here and runs
 * under the lock of the host. What the lock protects between two calls stands in kw_emmc_priv.h. */
#include <stddef.h>
#include <string.h>
#include <kw/kw_export.h>
#include "kw_emmc_priv.h"

/* What CMD9 tells. Never kept: the clock of the data transfer mode is not the one of the identification. */
struct emmc_id {
    uint32_t legacy_hz;                 /* highest clock without high-speed timing */
    uint16_t csd_units, csd_shift;      /* capacity of a device of at most 2 GiB: C_SIZE + 1 units of 2^shift blocks; 0 units: the
                                         * CSD has blocks of less than 512 bytes, as no eMMC does */
};

static int emmc_reinit(const struct kw_device *dev);

static uint32_t min_u32(uint32_t a, uint32_t b) { return a < b ? a : b; }
static uint32_t max_u32(uint32_t a, uint32_t b) { return a > b ? a : b; }

/* ---- commands and waits ------------------------------------------------------------------------------------------------ */

int kw_emmc_cmd(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t flags, uint32_t *resp)
{
    struct kw_mmc_req req = { .arg = arg, .opcode = (uint8_t)opcode, .flags = (uint8_t)flags };
    int r = kw_mmc_owner_request(dev, &req);

    if (resp != NULL)
        *resp = req.resp[0];
    return r;
}

__attribute__((always_inline))                          /* a frame of its own would lie below every transfer */
static inline int emmc_status(const struct kw_device *dev, uint32_t *st)
{
    return kw_emmc_cmd(dev, EMMC_SEND_STATUS, EMMC_RCA_ARG, KW_MMC_RSP_R1, st);
}

int kw_emmc_status_error(uint32_t st)
{
    if (st & ST_WRITE_PROTECT)
        return KW_EPERM;
    if (st & ST_ADDRESS)
        return KW_EINVAL;
    return st & ST_ERRORS ? KW_EIO : KW_OK;
}

static int is_idle(uint32_t st) { return ST_STATE(st) == ST_TRAN && (st & ST_READY) != 0u; }

int kw_emmc_check(const struct kw_device *dev)
{
    uint32_t st;
    int r = emmc_status(dev, &st);

    if (r != KW_OK)
        return r;
    return is_idle(st) ? kw_emmc_status_error(st) : KW_EIO;     /* no error of its own stands for "still in a transfer" */
}

/* Has the limit passed? The tick decides, because a sleep may last two ticks longer than asked: counted sleeps would make
 * every limit twice as long at 1 kHz. */
static int emmc_over(uint32_t start, uint32_t limit_ms)
{
    return (uint32_t)kw_tick_get() - start > limit_ms * (uint32_t)KW_CFG_TICK_HZ / 1000u + 1u;
}

int kw_emmc_wait_busy(const struct kw_device *dev, uint32_t limit_ms)
{
    uint32_t start = (uint32_t)kw_tick_get(), looks;

    for (looks = 0; ; looks++) {
        int over = emmc_over(start, limit_ms);

        if (!kw_mmc_owner_busy(dev))
            return KW_OK;
        if (over)                       /* asked before the look, so a thread that did not run is no slow device */
            return KW_ETIMEOUT;
        if (looks < 20u)
            kw_drv_udelay(100u);        /* most phases are short: a sleep would cost up to two ticks */
        else
            kw_drv_sleep(1000u);
    }
}

int kw_emmc_recover(const struct kw_device *dev)
{
    uint32_t st, i;

    for (i = 0; i < 3u; i++) {
        if (emmc_status(dev, &st) != KW_OK)     /* what the device had latched is told once and dropped here */
            continue;
        if (ST_STATE(st) == ST_DATA || ST_STATE(st) == ST_RCV)      /* CMD12 is illegal in every other state */
            (void)kw_emmc_cmd(dev, EMMC_STOP, 0, KW_MMC_RSP_R1B, NULL);
        if (kw_emmc_wait_busy(dev, EMMC_BUSY_MAX_MS) != KW_OK)
            return KW_ETIMEOUT;                 /* only a reset helps */
        if (emmc_status(dev, &st) == KW_OK && is_idle(st))
            return KW_OK;
    }
    return KW_EIO;
}

void kw_emmc_settle(const struct kw_device *dev)
{
    if (kw_emmc_recover(dev) != KW_OK)
        emmc_card(dev)->state = KW_EMMC_ST_STALE;
}

/* New bus conditions. The device needs 8 more clocks behind a command or a block, and a change may stop the clock. */
static int emmc_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    kw_drv_udelay(100u);
    return kw_mmc_owner_set_ios(dev, ios);
}

/* ---- CMD6 -------------------------------------------------------------------------------------------------------------- */

/* One CMD6 with its busy phase. No status is asked: after a change of the bus that is only possible on the new settings, and
 * after a power-off notification every command would take it back. */
static int emmc_sw(const struct kw_device *dev, uint32_t arg, uint32_t limit_ms)
{
    int r = kw_emmc_cmd(dev, EMMC_SWITCH, arg, KW_MMC_RSP_R1B, NULL);

    return r == KW_OK ? kw_emmc_wait_busy(dev, limit_ms) : r;
}

/* Access mode 3: writes the byte. */
static int emmc_switch_start(const struct kw_device *dev, uint32_t index, uint32_t value, uint32_t limit_ms)
{
    return emmc_sw(dev, 0x03000000u | index << 16 | value << 8, limit_ms);
}

static int emmc_switch(const struct kw_device *dev, uint32_t index, uint32_t value, uint32_t limit_ms)
{
    int r = emmc_switch_start(dev, index, value, limit_ms);

    return r == KW_OK ? kw_emmc_check(dev) : r;         /* SWITCH_ERROR is one of the error bits */
}

/* Bits 2:0 of PARTITION_CONFIG select the area. The others, the boot source, are not volatile and may wear out: so the bits
 * are set and cleared one by one (access modes 1 and 2), and the byte is never written as a whole. The area is 0 before. */
static inline __attribute__((always_inline))            /* a frame of its own would lie on the deepest path of a read */
int emmc_area_switch(const struct kw_device *dev, uint32_t area, uint32_t arg)
{
    struct kw_emmc_card *c = emmc_card(dev);
    int r;

    c->area = EMMC_AREA_UNSURE;                         /* until the device has said that it is done */
    r = emmc_sw(dev, EXT_PARTITION << 16 | arg, c->part_ms);
    if (r == KW_OK)
        r = kw_emmc_check(dev);
    if (r == KW_OK)
        c->area = (uint8_t)area;
    return r;
}

static int emmc_area_set(const struct kw_device *dev, uint32_t area) { return emmc_area_switch(dev, area, 0x01000000u | area << 8); }
static int emmc_area_clear(const struct kw_device *dev) { return emmc_area_switch(dev, KW_EMMC_AREA_USER, 0x02000000u | 7u << 8); }

int kw_emmc_area_begin(const struct kw_device *dev, uint32_t area)
{
    uint32_t i;
    int r;

    for (i = 0; ; i++) {
        r = emmc_area_set(dev, area);
        if (r == KW_OK)
            return KW_OK;
        emmc_card(dev)->state = KW_EMMC_ST_STALE;       /* which area is selected is not known: CMD0 selects the user area */
        if (emmc_reinit(dev) != KW_OK || i != 0u)
            return r;
    }
}

int kw_emmc_area_end(const struct kw_device *dev, int r)
{
    struct kw_emmc_card *c = emmc_card(dev);
    int end = KW_EIO;

    if (c->state == KW_EMMC_ST_READY)
        end = emmc_area_clear(dev);
    if (end != KW_OK) {
        c->state = KW_EMMC_ST_STALE;
        end = emmc_reinit(dev);
    }
    return r != KW_OK ? r : end;                        /* the transfer itself was good if r is KW_OK */
}

/* ---- identification ---------------------------------------------------------------------------------------------------- */

/* CMD0, then CMD1 until the device is ready. A device answers CMD1 in its idle state only, so CMD0 is sent again until there
 * is an answer: a single one can get lost. *ocr: the answer. KW_ENODEV: there was none at all. */
static int emmc_wake(const struct kw_device *dev, uint32_t *ocr)
{
    uint32_t start = (uint32_t)kw_tick_get();
    int over, seen = 0, r;

    for (;;) {
        struct kw_mmc_req q = { .arg = EMMC_OCR_ARG, .opcode = EMMC_SEND_OP_COND, .flags = KW_MMC_RSP_R3 };

        over = emmc_over(start, seen ? EMMC_READY_MS : EMMC_RAMP_MS);
        if (!seen) {
            r = kw_emmc_cmd(dev, EMMC_GO_IDLE, 0, KW_MMC_RSP_NONE | KW_MMC_F_INIT, NULL);
            if (r != KW_OK)
                return r;
            kw_drv_udelay(100u);                        /* at least 8 clocks */
        }
        r = kw_mmc_owner_request(dev, &q);
        if (r == KW_OK) {
            *ocr = q.resp[0];
            if (q.resp[0] & 0x80000000u)
                return KW_OK;
            if (!seen)
                over = 0;                               /* it has just come: the longer limit holds from now on */
            seen = 1;
        } else if (seen || q.err != KW_MMC_ERR_RSP_TIMEOUT) {
            return r;                                   /* a fault of the controller, or a device that fell silent */
        }
        if (over)
            return seen ? KW_ETIMEOUT : KW_ENODEV;
        kw_drv_sleep(10000u);
    }
}

/* CMD2 and CMD9. */
__attribute__((noinline))                               /* its request would lie below every other command of the caller */
static int emmc_long_cmd(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t reg[4])
{
    struct kw_mmc_req q = { .arg = arg, .opcode = (uint8_t)opcode, .flags = KW_MMC_RSP_R2 };
    int r = kw_mmc_owner_request(dev, &q);

    memcpy(reg, q.resp, sizeof q.resp);
    return r;
}

/* From any state of the device to the transfer state: 1 line, legacy timing, nothing written, no data phase. The card state is
 * NONE: the facts of the device are stored. STALE: it must be the same device. */
static int emmc_identify(const struct kw_device *dev, struct emmc_id *id)
{
    struct kw_mmc_host *h = dev->data;
    struct kw_emmc_card *c = &h->card;
    struct kw_mmc_ios ios = { .clock_hz = 400000u, .bus_width = 1, .timing = KW_MMC_TIMING_LEGACY, .power = KW_MMC_POWER_ON };
    uint32_t reg[4], ocr, sector, bl;
    int r;

    /* A healthy device may still be busy, with a CMD6 whose response was lost. Its clock must not change before it is ready.
     * One that is stuck gets RST_n, which it obeys if it was configured so, and the clock changes all the same: CMD0 is the
     * next command then, the one that it has to accept. */
    if (h->actual_hz != 0u)
        (void)kw_emmc_wait_busy(dev, c->cmd6_ms != 0u ? max_u32(c->cmd6_ms, c->part_ms) : EMMC_CMD6_MS);
    if (h->caps & KW_MMC_CAP_HW_RESET)
        (void)kw_mmc_owner_hw_reset(dev);
    r = emmc_set_ios(dev, &ios);
    if (r != KW_OK)
        return r;
    kw_drv_sleep(1000u);                                /* 1 ms and 74 clocks from a stable supply */
    r = emmc_wake(dev, &ocr);
    if (r != KW_OK)
        return r;
    c->area = KW_EMMC_AREA_USER;                        /* CMD0 */

    r = emmc_long_cmd(dev, EMMC_ALL_SEND_CID, 0, reg);
    if (r != KW_OK)
        return r;
    reg[0] &= 0xFFFFFF00u;                              /* CRC7 and end bit: not defined by the host */
    sector = ocr & 0x40000000u ? KW_EMMC_F_SECTOR : 0u; /* never concluded from the size */
    if (c->state == KW_EMMC_ST_NONE) {
        memcpy(c->cid, reg, sizeof c->cid);
        c->flags = (uint8_t)sector;
        c->shift = sector != 0u ? 0u : EMMC_BLOCK_SHIFT;
    } else if (memcmp(c->cid, reg, sizeof c->cid) != 0 || (c->flags & KW_EMMC_F_SECTOR) != sector) {
        return KW_EIO;                                  /* another device: what is known of the size would be wrong */
    }
    r = kw_emmc_cmd(dev, EMMC_SET_RCA, EMMC_RCA_ARG, KW_MMC_RSP_R1, NULL);
    if (r == KW_OK)
        r = emmc_long_cmd(dev, EMMC_SEND_CSD, EMMC_RCA_ARG, reg);
    if (r != KW_OK)
        return r;
    if (((reg[3] >> 26) & 15u) < 4u)                    /* SPEC_VERS: before 4.0 there is no EXT_CSD */
        return KW_ENOTSUP;
    id->legacy_hz = (reg[3] & 0xFFu) == 0x32u ? 26000000u : 20000000u;          /* TRAN_SPEED */
    bl = (reg[2] >> 16) & 15u;                          /* READ_BL_LEN; then (C_SIZE + 1) x 4 x 2^C_SIZE_MULT blocks of it */
    id->csd_units = (uint16_t)(bl < 9u ? 0u : ((reg[2] & 0x3FFu) << 2 | reg[1] >> 30) + 1u);
    id->csd_shift = (uint16_t)(((reg[1] >> 15) & 7u) + bl - 7u);

    ios.clock_hz = min_u32(h->f_max, id->legacy_hz);
    r = emmc_set_ios(dev, &ios);
    if (r == KW_OK)
        r = kw_emmc_cmd(dev, EMMC_SELECT, EMMC_RCA_ARG, KW_MMC_RSP_R1, NULL);
    return r == KW_OK ? kw_emmc_check(dev) : r;
}

int kw_emmc_read_ext_csd(const struct kw_device *dev, void *buf)
{
    struct kw_mmc_req q = { .buf = buf, .blocks = 1, .timeout_ms = 1000, .opcode = EMMC_SEND_EXT_CSD,
                            .flags = KW_MMC_RSP_R1 | KW_MMC_DATA_READ };
    int r = kw_mmc_owner_request(dev, &q);

    return r == KW_OK ? kw_emmc_status_error(q.resp[0]) : r;
}

/* The blocks of the user area, from what EXT_CSD states and what the CSD states. Writes size_doubt: do they fit together?
 *
 * By the standard a device above 2 GiB has sector addresses, its size in SEC_COUNT and 0xFFF in C_SIZE; a smaller one has byte
 * addresses and its size in C_SIZE. Devices do not all keep to that: there are small ones with sector addresses and the
 * size in SEC_COUNT only (known from U-Boot). So nothing of this refuses a device. Where both registers state a size, the
 * smaller one holds. */
__attribute__((noinline))                               /* the caller has a large frame already */
static uint32_t emmc_size(struct kw_emmc_card *c, uint32_t stated, const struct emmc_id *id)
{
    uint32_t unit, csd;

    if (c->flags & KW_EMMC_F_SECTOR) {
        c->size_doubt = stated <= 0x400000u || id->csd_units != 4096u;
        return stated;
    }
    c->size_doubt = 0;
    if (id->csd_units == 0u)
        return stated;
    unit = 1u << id->csd_shift;
    csd = (uint32_t)id->csd_units << id->csd_shift;     /* at most 2^12 units of 2^15 */
    if (stated == 0u)
        return csd;
    c->size_doubt = stated - csd + unit - 1u >= 2u * unit - 1u;        /* a unit apart, or more */
    return c->size_doubt ? min_u32(stated, csd) : stated;
}

/* Reads EXT_CSD and decides the modes; for attach only. The one function with a buffer of 512 bytes, so it must not become a
 * part of its caller.
 * verify: the second time, on the final width of the bus, which the device cannot tell: so the bytes are compared. The sealed
 * limits are made of this reading, the plain ones of the first. */
__attribute__((noinline))
static int emmc_ext_csd(const struct kw_device *dev, const struct emmc_id *id, int verify)
{
    struct kw_mmc_host *h = dev->data;
    struct kw_emmc_card *c = &h->card;
    uint8_t e[512];
    uint32_t sec, size, boot, row, shift, hs_hz;
    int r = kw_emmc_read_ext_csd(dev, e);

    if (r != KW_OK)
        return r;
    sec = e[EXT_SEC_COUNT] | (uint32_t)e[EXT_SEC_COUNT + 1u] << 8 | (uint32_t)e[EXT_SEC_COUNT + 2u] << 16 |
          (uint32_t)e[EXT_SEC_COUNT + 3u] << 24;
    size = emmc_size(c, sec, id);
    boot = e[EXT_REV] >= 3u ? e[EXT_BOOT_MULT] * 256u : 0u;                     /* units of 128 KiB */
    if (sec == 0u)
        sec = size;                                     /* a device of at most 2 GiB may state its size in the CSD only */
    if (!(c->flags & KW_EMMC_F_SECTOR) && sec > EMMC_BYTE_BLOCKS)
        return KW_ENOTSUP;                              /* CMD arguments cannot address the last block */
    if (!KW_GUARD_CHECK(EMMC_L1, sec <= size))
        sec = size;
    if (verify) {
        kw_seal_set(&c->top_user, size);
        kw_seal_set(&c->top_boot, boot);
#if KW_CFG_EMMC_BOOT_WP
        if (boot != 0u && ((e[EXT_BOOT_WP] & 0x80u) != 0u || (e[EXT_BOOT_WP] & 0x05u) == 0u))
            return KW_ENOTSUP;                          /* neither until power-off nor for good, or only one of the areas */
#endif
        return KW_GUARD_CHECK(EMMC_READ2, e[EXT_REV] == c->rev && e[EXT_DEVICE_TYPE] == c->device_type && sec == c->sec_count &&
                              boot == c->boot_blocks && (e[EXT_PARTITION] & 0xF8u) == c->part_cfg) ? KW_OK : KW_EIO;
    }
    if (sec == 0u || e[EXT_DATA_SECTOR] == 1u)          /* no size, or no blocks of 512 bytes */
        return KW_ENOTSUP;

    c->sec_count = sec;
    c->rev = e[EXT_REV];
    c->device_type = e[EXT_DEVICE_TYPE];
    c->part_cfg = e[EXT_PARTITION] & 0xF8u;
    c->boot_blocks = boot;
    c->cmd6_ms = (uint16_t)max_u32(c->rev >= 6u ? e[EXT_CMD6_TIME] * 10u : 0u, EMMC_CMD6_MIN_MS);
    c->part_ms = (uint16_t)max_u32(e[EXT_PART_SWITCH] * 10u, EMMC_CMD6_MIN_MS);
    c->trim_mult = e[EXT_TRIM_MULT];
    c->sleep_exp = (uint8_t)min_u32(e[EXT_SLEEP_NOTIFY], 23u);
    if (e[EXT_SEC_FEATURE] & 0x10u)
        c->flags |= KW_EMMC_F_TRIM;
    if (e[EXT_RST_N] == 1u)
        c->flags |= KW_EMMC_F_RST_N;
    if (e[EXT_WR_REL_PARAM] & 0x04u)
        c->flags |= KW_EMMC_F_REL_WR;
    if (c->rev >= 6u) {
        c->flags |= KW_EMMC_F_DISCARD;
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
        c->flags |= KW_EMMC_F_NOTIFY;                   /* this one and the next: emmc_features() switches it on */
#endif
#if KW_CFG_EMMC_CACHE
        if (e[EXT_CACHE_SIZE] | e[EXT_CACHE_SIZE + 1u] | e[EXT_CACHE_SIZE + 2u] | e[EXT_CACHE_SIZE + 3u])
            c->flags |= KW_EMMC_F_CACHE;
#endif
    }

    if ((h->caps & KW_MMC_CAP_HS) && (c->device_type & 3u)) {
        c->timing = KW_MMC_TIMING_HS;
        hs_hz = c->device_type & 2u ? 52000000u : 26000000u;
    } else {
        c->timing = KW_MMC_TIMING_LEGACY;
        hs_hz = id->legacy_hz;
    }
    c->hz = min_u32(h->f_max, hs_hz);                   /* the only place that writes it: a later set-up goes back to it */
    c->width = h->caps & KW_MMC_CAP_8BIT ? 8 : h->caps & KW_MMC_CAP_4BIT ? 4 : 1;
    if (c->width != 1u) {                               /* a nibble per width; the voltage is not known here: the larger one */
        row = EXT_PWR_CL + (c->hz > 26000000u ? 0u : 1u);
        shift = c->width == 8u ? 4u : 0u;
        c->power_class = (uint8_t)max_u32((e[row] >> shift) & 15u, (e[row + 2u] >> shift) & 15u);
    }
    return KW_OK;
}

#if KW_CFG_EMMC_BOOT_WP
/* Write protection of both boot areas until the power goes or RST_n is pulsed. CMD0 leaves it on, so the device may refuse to be told
 * again: that is no error here, and the second reading of EXT_CSD shows whether it is on. */
static int emmc_boot_protect(const struct kw_device *dev)
{
    uint32_t st;
    int r = emmc_sw(dev, 0x01000000u | EXT_BOOT_WP << 16 | 1u << 8, emmc_card(dev)->cmd6_ms);

    if (r == KW_OK)
        r = emmc_status(dev, &st);
    if (r != KW_OK)
        return r;
    return is_idle(st) ? kw_emmc_status_error(st & ~ST_SWITCH_ERROR) : KW_EIO;
}
#endif

/* The options that are switched on in the device. */
static int emmc_features(const struct kw_device *dev)
{
    int r = KW_OK;
#if KW_CFG_EMMC_BOOT_WP || KW_CFG_EMMC_ERASE || KW_CFG_EMMC_POWER_OFF_NOTIFY || KW_CFG_EMMC_CACHE
    const struct kw_emmc_card *c = emmc_card(dev);
#endif

#if KW_CFG_EMMC_BOOT_WP
    if (c->boot_blocks != 0u)
        r = emmc_boot_protect(dev);
#endif
#if KW_CFG_EMMC_ERASE
    if (r == KW_OK && c->rev >= 3u)
        r = emmc_switch(dev, EXT_ERASE_GROUP, 1, c->cmd6_ms);
#endif
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
    if (r == KW_OK && (c->flags & KW_EMMC_F_NOTIFY))
        r = emmc_switch(dev, EXT_POWER_OFF, 1, c->cmd6_ms);
#endif
#if KW_CFG_EMMC_CACHE
    if (r == KW_OK && (c->flags & KW_EMMC_F_CACHE))
        r = emmc_switch(dev, EXT_CACHE_CTRL, 1, c->cmd6_ms);
#endif
    (void)dev;
    return r;
}

/* Behind emmc_identify(): timing, clock, power class, width and features as struct kw_emmc_card has them. Writes none of it, so
 * the same modes come back after every CMD0. */
static int emmc_select_modes(const struct kw_device *dev)
{
    const struct kw_mmc_host *h = dev->data;
    const struct kw_emmc_card *c = &h->card;
    struct kw_mmc_ios ios = { .clock_hz = h->actual_hz, .bus_width = 1, .timing = c->timing, .power = KW_MMC_POWER_ON };
    int r = KW_OK;

    if (c->timing == KW_MMC_TIMING_HS) {                /* the timing, then its result, and only then the higher clock: a device */
        r = emmc_switch_start(dev, EXT_HS_TIMING, 1, c->cmd6_ms);       /* that has refused must not see it */
        if (r == KW_OK)
            r = emmc_set_ios(dev, &ios);
        if (r == KW_OK)
            r = kw_emmc_check(dev);
    }
    if (r == KW_OK) {
        ios.clock_hz = c->hz;
        r = emmc_set_ios(dev, &ios);
    }
    if (r == KW_OK && c->power_class != 0u)
        r = emmc_switch(dev, EXT_POWER_CLASS, c->power_class, c->cmd6_ms);
    if (r == KW_OK && c->width > 1u) {
        r = emmc_switch_start(dev, EXT_BUS_WIDTH, c->width == 8u ? 2u : 1u, c->cmd6_ms);
        ios.bus_width = c->width;
        if (r == KW_OK)
            r = emmc_set_ios(dev, &ios);
        if (r == KW_OK)
            r = kw_emmc_check(dev);
    }
    return r == KW_OK ? emmc_features(dev) : r;
}

/* Is a sequence that ended so to be sent again? One disturbed command must not fail it; an answer of the device or of the host
 * is no disturbance. */
static int emmc_disturbed(int r)
{
    return r != KW_OK && r != KW_ENODEV && r != KW_ENOTSUP && r != KW_EINVAL;
}

int kw_emmc_attach(const struct kw_device *dev)
{
    static const struct kw_mmc_ios off = { .bus_width = 1, .timing = KW_MMC_TIMING_LEGACY, .power = KW_MMC_POWER_OFF };
    struct kw_emmc_card *c = emmc_card(dev);
    struct emmc_id id;
    uint32_t left;
    int r = kw_mmc_life(dev, KW_MMC_LIFE_START);        /* on a device in use CMD0 would lose what its cache holds */

    if (r == KW_OK)
        r = kw_mmc_host_lock(dev);
    if (r != KW_OK)
        return r;
    if (((const struct kw_mmc_host *)dev->data)->max_blocks == 0u) {
        kw_mmc_host_unlock(dev);                        /* no transfer would ever end */
        return KW_EINVAL;
    }
    for (left = KW_CFG_EMMC_RETRIES; ; left--) {
        memset(c, 0, sizeof *c);
        r = emmc_identify(dev, &id);
        if (r == KW_OK)
            r = emmc_ext_csd(dev, &id, 0);
        if (r == KW_OK)
            r = emmc_select_modes(dev);
        if (r == KW_OK)
            r = emmc_ext_csd(dev, &id, 1);              /* no way back to a narrower bus: a broken line has to be seen */
        if (!emmc_disturbed(r) || left == 0u)
            break;
    }
    if (r == KW_OK)
        c->state = KW_EMMC_ST_READY;
    else
        (void)emmc_set_ios(dev, &off);
    kw_mmc_host_unlock(dev);
    return r;
}

/* ---- write cache of the device ----------------------------------------------------------------------------------------- */

#if KW_CFG_EMMC_CACHE
/* The device tells once that a flush has failed, and what it could not store may be gone then: the next flush has nothing to do
 * and ends well. So a flush is never repeated behind an error that the device names, nor behind a status that nobody has seen. One
 * repeat is for a CMD6 that was disturbed: the status behind it names no error, or only that this command never arrived. */
static int emmc_flush(const struct kw_device *dev)
{
    uint32_t st, i;
    int r;

    for (i = 0; ; i++) {
        r = emmc_switch_start(dev, EXT_FLUSH_CACHE, 1, EMMC_FLUSH_MS);
        if (r == KW_OK)
            return kw_emmc_check(dev);
        if (i != 0u || kw_emmc_wait_busy(dev, EMMC_FLUSH_MS) != KW_OK || emmc_status(dev, &st) != KW_OK || !is_idle(st) ||
            kw_emmc_status_error(st & ~ST_COM_CRC) != KW_OK)
            return r;
    }
}

int kw_emmc_flush(const struct kw_device *dev)
{
    struct kw_emmc_card *c = emmc_card(dev);
    int r = KW_OK;

    if (c->flags & KW_EMMC_F_DIRTY) {                   /* also behind a loss: what was written since then can be stored */
        r = emmc_flush(dev);
        if (r == KW_OK)
            c->flags &= (uint8_t)~KW_EMMC_F_DIRTY;
        else
            kw_emmc_settle(dev);
    }
    if (c->lost) {                                      /* told once */
        c->lost = 0;
        if (r == KW_OK)
            r = KW_EIO;
    }
    return r;
}

/* CMD0 empties the cache: what is in it goes to the medium before, or its loss is noted. */
static void emmc_save_cache(const struct kw_device *dev)
{
    struct kw_emmc_card *c = emmc_card(dev);

    if ((c->flags & KW_EMMC_F_DIRTY) &&
        (kw_emmc_wait_busy(dev, EMMC_FLUSH_MS) != KW_OK || emmc_switch(dev, EXT_FLUSH_CACHE, 1, EMMC_FLUSH_MS) != KW_OK))
        c->lost = 1;
    c->flags &= (uint8_t)~KW_EMMC_F_DIRTY;
}

#else
static void emmc_save_cache(const struct kw_device *dev) { (void)dev; }
#endif

/* ---- transfers --------------------------------------------------------------------------------------------------------- */

/* A card that is stale, from CMD0 to the modes it had. Neither a data phase nor a large buffer: this runs deep in the stack of a
 * file system, when things go wrong already. After two failures in a row the card stays unusable until the next resume or
 * kw_emmc_restart(). */
static int emmc_reinit(const struct kw_device *dev)
{
    struct kw_emmc_card *c = emmc_card(dev);
    struct emmc_id id;                                  /* what it gets was used by attach */
    uint32_t i;
    int r = KW_EIO;

    if (c->fails < 2u) {
        emmc_save_cache(dev);
        for (i = 0; i < 2u; i++) {
            r = emmc_identify(dev, &id);
            if (r == KW_OK)
                r = emmc_select_modes(dev);
            if (!emmc_disturbed(r))
                break;
        }
        if (r == KW_OK) {
            c->state = KW_EMMC_ST_READY;
            c->fails = 0;
            return KW_OK;
        }
        c->fails++;
    }
    if (c->fails >= 2u)
        c->state = KW_EMMC_ST_FAILED;
    return r == KW_ENODEV ? KW_EIO : r;                 /* the device was there: "not fitted" is no answer now */
}

int kw_emmc_again(const struct kw_device *dev, uint32_t *left)
{
    if (kw_emmc_recover(dev) == KW_OK && *left != 0u && *left != EMMC_RENEWED) {
        (*left)--;
        return 1;
    }
    emmc_card(dev)->state = KW_EMMC_ST_STALE;
    if (*left == EMMC_RENEWED || emmc_reinit(dev) != KW_OK)
        return 0;
    *left = EMMC_RENEWED;
    return 1;
}

int kw_emmc_enter(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count)
{
    const struct kw_emmc_card *c = emmc_card(dev);
    uint32_t limit;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if (c->state == KW_EMMC_ST_STALE) {
        int r = emmc_reinit(dev);

        if (r != KW_OK)
            return r;
    } else if (c->state != KW_EMMC_ST_READY) {
        return c->state == KW_EMMC_ST_FAILED ? KW_EIO : KW_ENODEV;
    }
    limit = area == KW_EMMC_AREA_USER ? c->sec_count : c->boot_blocks;
    return KW_GUARD_CHECK(EMMC_L2, limit != 0u && kw_span_ok(block, count, limit)) ? KW_OK : KW_EINVAL;
}

/* ---- the issue check --------------------------------------------------------------------------------------------------- */
/* It shares nothing with kw_emmc_enter(): neither the numbers nor the time at which it is asked. */
int kw_emmc_guard(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count)
{
    const struct kw_emmc_card *c = emmc_card(dev);
    const struct kw_seal *top = area == KW_EMMC_AREA_USER ? &c->top_user : &c->top_boot;
    uint32_t site = KW_GUARD_SITE_SEAL;
    /* Sector or byte addresses, stored twice: by a wrong answer every request would go to another place of the device. */
    int mode = c->shift == (c->flags & KW_EMMC_F_SECTOR ? 0u : EMMC_BLOCK_SHIFT);

    if (KW_GUARD_CHECK(SEAL, kw_seal_ok(top)) && KW_GUARD_CHECK(EMMC_MODE, mode)) {
        if (KW_GUARD_CHECK(EMMC_L4, area <= KW_EMMC_AREA_BOOT2 && count != 0u && kw_span_ok(block, count, top->v) &&
                                    (c->shift == 0u || kw_span_ok(block, count, EMMC_BYTE_BLOCKS))))
            return KW_OK;
        site = KW_GUARD_SITE_EMMC;
    }
    return kw_guard_trip(site, block, count);
}

/* A selection that went wrong would send a block number of a boot area into the user area: a range that is good in both. */
int kw_emmc_issue(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t most, uint32_t *arg)
{
    const struct kw_emmc_card *c = emmc_card(dev);
    int r;

    if (!KW_GUARD_CHECK(EMMC_L4, area == c->area && count <= most))
        return kw_guard_trip(KW_GUARD_SITE_EMMC, block, count);
    r = kw_emmc_guard(dev, area, block, count);
    if (r == KW_OK)
        *arg = block << c->shift;                       /* below EMMC_BYTE_BLOCKS: it fits */
    return r;
}

int kw_emmc_judged(int r, uint32_t block, uint32_t count)
{
    if (!KW_GUARD_CHECK(EMMC_CARD, r != KW_EINVAL))
        (void)kw_guard_trip(KW_GUARD_SITE_EMMC_CARD, block, count);
    return r;
}

/* The host saw no data of a read. KW_EIO if the device cannot read the block and says so: no trouble of the device, or of the bus. */
__attribute__((noinline))                               /* a transfer that goes well carries neither its code nor its stack */
static int emmc_no_data(const struct kw_device *dev)
{
    uint32_t st;

    return emmc_status(dev, &st) == KW_OK && (st & ST_UNREADABLE) != 0u ? KW_EIO : KW_ETIMEOUT;
}

/* One attempt at n blocks, at most what the host takes at once. */
static int emmc_attempt(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t n, uint32_t op)
{
    struct kw_mmc_host *h = dev->data;
    int rel = KW_CFG_EMMC_RELIABLE && op == EMMC_OP_WRITE_REL, many = n > 1u || rel, r, said;
    struct kw_mmc_req q = { .buf = buf, .blocks = (uint16_t)n };        /* max_blocks has 16 bits, and n is at most that */

    r = kw_emmc_issue(dev, area, block, n, h->max_blocks, &q.arg);
    if (r != KW_OK)
        return r;
    if (op == EMMC_OP_READ) {
        q.opcode = many ? EMMC_READ_MANY : EMMC_READ_ONE;
        q.flags = KW_MMC_RSP_R1 | KW_MMC_DATA_READ;
        q.timeout_ms = (uint16_t)min_u32(1000u + 100u * n, 65535u);
    } else {
        q.opcode = many ? EMMC_WRITE_MANY : EMMC_WRITE_ONE;
        q.flags = KW_MMC_RSP_R1 | KW_MMC_DATA_WRITE;
        q.timeout_ms = (uint16_t)min_u32(3000u + 600u * n, 65535u);
#if KW_CFG_EMMC_CACHE
        if (!rel && (h->card.flags & KW_EMMC_F_CACHE))
            h->card.flags |= KW_EMMC_F_DIRTY;
#endif
    }
    if (many) {                                         /* the count of the very next command: nothing may come between */
        r = kw_emmc_cmd(dev, EMMC_BLOCK_COUNT, n | (rel ? EMMC_RELIABLE_BIT : 0u), KW_MMC_RSP_R1, &q.resp[0]);
        if (r == KW_OK)
            r = kw_emmc_status_error(q.resp[0]);
        if (r != KW_OK)
            return r == KW_ETIMEOUT ? r : KW_EIO;       /* the address has not been sent: no such error can be meant */
    }
    r = kw_mmc_owner_request(dev, &q);
    said = kw_emmc_status_error(q.resp[0]);
    if (said == KW_EINVAL || said == KW_EPERM) {        /* the device moved no data, for the host that is a time-out */
        (void)kw_emmc_judged(said, block, n);
        return kw_emmc_recover(dev) == KW_OK ? said : KW_EIO;
    }
    if (r == KW_OK)
        r = said;
    if (r == KW_ETIMEOUT && op == EMMC_OP_READ)
        r = emmc_no_data(dev);
    if (r == KW_OK && op != EMMC_OP_READ)
        r = kw_emmc_wait_busy(dev, min_u32(2000u + 500u * n, EMMC_BUSY_MAX_MS));
    /* Only here the device tells of errors while it programmed. */
    return r == KW_OK ? kw_emmc_judged(kw_emmc_check(dev), block, n) : r;
}

/* n blocks, whatever it takes. A write is repeated as a whole: what a failed attempt left on the medium is not defined. */
static int emmc_chunk(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t n, uint32_t op)
{
    uint32_t left = KW_CFG_EMMC_RETRIES;
    int r;

    for (;;) {
        r = emmc_attempt(dev, area, block, buf, n, op);
        if (r == KW_OK || r == KW_EINVAL || r == KW_EPERM || r == KW_EGUARD || !kw_emmc_again(dev, &left))
            return r;
        if (left == EMMC_RENEWED && area != KW_EMMC_AREA_USER && kw_emmc_area_begin(dev, area) != KW_OK)
            return r;                                   /* CMD0 has selected the user area */
    }
}

int kw_emmc_transfer(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count, uint32_t op)
{
    const struct kw_mmc_host *h = dev->data;
    uint8_t *p = buf;
    int r = kw_emmc_guard(dev, area, block, count);

    if (r == KW_OK && area != KW_EMMC_AREA_USER)
        r = kw_emmc_area_begin(dev, area);
    if (r != KW_OK)
        return r;
    while (r == KW_OK && count != 0u) {
        uint32_t n = min_u32(count, h->max_blocks);

        r = emmc_chunk(dev, area, block, p, n, op);
        block += n;
        p += n * KW_MMC_BLOCK;
        count -= n;
        if (r == KW_OK && count != 0u)
            r = kw_emmc_may(dev, area, block, count, op);       /* others may have tripped or closed the area meanwhile */
    }
    return area != KW_EMMC_AREA_USER ? kw_emmc_area_end(dev, r) : r;
}

/* ---- the end of the use ------------------------------------------------------------------------------------------------ */

/* The device before its clock or its power goes. suspend: with the sleep command, if the option is on. An error is that of the
 * flush, and nothing has changed then. A card that is not READY gets no command; KW_EIO, once, if acknowledged data may be
 * gone with it. */
static int emmc_park(const struct kw_device *dev, int suspend)
{
    int r = KW_OK, sleep = KW_CFG_EMMC_SLEEP && suspend;
#if KW_CFG_EMMC_CACHE || KW_CFG_EMMC_SLEEP || KW_CFG_EMMC_POWER_OFF_NOTIFY
    struct kw_emmc_card *c = emmc_card(dev);

    if (c->state != KW_EMMC_ST_READY) {
        if (KW_CFG_EMMC_CACHE && (c->lost || (c->flags & KW_EMMC_F_DIRTY))) {
            c->lost = 0;
            c->flags &= (uint8_t)~KW_EMMC_F_DIRTY;
            r = KW_EIO;
        }
        return r;
    }
    r = kw_emmc_flush(dev);
#endif
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
    /* No status afterwards: any command but the two that lead to sleep would take the notification back. A device that refuses
     * or is still busy at the end of the limit gets nothing more. */
    if (r == KW_OK && (c->flags & KW_EMMC_F_NOTIFY)) {
        if (sleep && c->rev >= 7u)                      /* SLEEP_NOTIFICATION, its time in units of 10 us */
            sleep = emmc_switch_start(dev, EXT_POWER_OFF, 4,
                                      min_u32((1u << c->sleep_exp) / 100u + 1u, EMMC_BUSY_MAX_MS)) == KW_OK;
        else                                            /* POWER_OFF_SHORT */
            sleep &= emmc_switch_start(dev, EXT_POWER_OFF, 2, max_u32(c->cmd6_ms, 1000u)) == KW_OK;
    }
#endif
    if (r == KW_OK && sleep) {
        (void)kw_emmc_cmd(dev, EMMC_SELECT, 0, KW_MMC_RSP_NONE, NULL);
        (void)kw_emmc_cmd(dev, EMMC_SLEEP, EMMC_RCA_ARG | EMMC_SLEEP_BIT, KW_MMC_RSP_R1B, NULL);
        (void)kw_emmc_wait_busy(dev, EMMC_SLEEP_MS);
    }
    return r;
}

int kw_emmc_detach(const struct kw_device *dev, int park)
{
    struct kw_emmc_card *c = emmc_card(dev);
    int r = kw_mmc_life(dev, KW_MMC_LIFE_STOP);

    if (r != KW_OK)
        return r;
    if (park)
        r = emmc_park(dev, 1);
    kw_drv_udelay(100u);                                /* the caller stops the clock: see emmc_set_ios() */
    if (r == KW_OK)
        c->state = KW_EMMC_ST_NONE;
    return r;
}

/* The next two are not exported: a reset of the board is the business of the firmware. */
int kw_emmc_quiesce(const struct kw_device *dev)
{
    struct kw_emmc_card *c = emmc_card(dev);
    int r;

    if (!kw_dev_is_ready(dev))                          /* before the lock: a host that was never probed has none */
        return KW_ENODEV;
    r = kw_mmc_host_lock(dev);
    if (r != KW_OK)
        return r;
    r = emmc_park(dev, 0);
    if (c->state != KW_EMMC_ST_NONE)
        c->state = KW_EMMC_ST_QUIET;
    kw_mmc_host_unlock(dev);
    return r;
}

int kw_emmc_restart(const struct kw_device *dev)
{
    struct kw_emmc_card *c = emmc_card(dev);
    int r;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    r = kw_mmc_host_lock(dev);
    if (r != KW_OK)
        return r;
    if (c->state == KW_EMMC_ST_NONE) {
        r = KW_ENODEV;
    } else {
        c->fails = 0;
        c->state = KW_EMMC_ST_STALE;
        r = emmc_reinit(dev);
    }
    kw_mmc_host_unlock(dev);
    return r;
}

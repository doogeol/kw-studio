/* eMMC subsystem: disturbed commands and blocks, devices that refuse, hang, die or lose their power. */
#include "../../../subsys/emmc/kw_emmc_priv.h"
#include "mmc_fixture.h"

#define TRIES   (KW_CFG_EMMC_RETRIES + 1u)

static uint32_t transfers(void)
{
    return mmc_card.commands[17] + mmc_card.commands[18] + mmc_card.commands[24] + mmc_card.commands[25];
}

/* ---- attach ---- */
/* One disturbance at any command of an attach, at power-on and after a suspend: the device is ready all the same, and the
 * sequence has started again once at most. A device that is still busy with the CMD6 behind a lost response keeps its clock. */
static void test_attach_one_fault(void)
{
    static uint8_t order[64];
    uint32_t n, k, kind, resume;

    for (resume = 0; resume < 2u; resume++) {
        CHECK(mmc_start('A') == KW_DEV_READY);
        CHECK(mmc_reattach() == KW_DEV_READY && mmc_card.nlog < 64u);
        for (n = 0, k = 0; k < mmc_card.nlog; k++)
            if (mmc_card.log[k].what < 64u)
                order[n++] = mmc_card.log[k].what;
        CHECK(n >= 13u && order[0] == 0u && order[1] == 1u && order[n - 1u] == 8u);
        for (k = 0; k < n; k++)
            for (kind = 0; kind < 3u; kind++) {
                uint32_t twice = kind == 1u || order[k] > 1u;       /* neither CMD0 nor CMD1 has a CRC to be wrong */

                if (kind == 2u && order[k] != 8u)
                    continue;
                if (resume) {
                    (void)mmc_start('A');
                    CHECK(kw_pm_suspend() == KW_OK);
                } else {
                    mmc_power_on('A');
                }
                emmc_card_log_clear(&mmc_card);
                if (kind == 2u)
                    mmc_card.fault.rd_crc_block = k == n - 1u;
                else
                    *(kind == 0u ? &mmc_card.fault.rsp_crc_cmd : &mmc_card.fault.silent_cmd) = (int32_t)k;
                CHECK((resume ? kw_pm_resume() : mmc_probe()) == 0 && kw_dev_is_ready(HOST) && mmc_sound());
                if (k == 0u && !resume)
                    twice = 0;                                      /* after power-on the device is idle without it */
                CHECK(mmc_card.commands[0] == 1u + twice);
            }
    }
}

/* The same disturbance in every attempt. */
static void test_attach_every_time(void)
{
    static const uint8_t index[] = { 2, 3, 9, 7, 13, 8, 6 };
    uint32_t i, kind;

    for (i = 0; i < sizeof index; i++)
        for (kind = FAULT_CRC; kind <= FAULT_SILENT; kind++) {
            mmc_power_on('A');
            mmc_fault_on(index[i], (int)kind, 0, 1000);
            CHECK(mmc_probe() == 1 && kw_dev_state(HOST) == KW_DEV_FAILED &&
                  kw_dev_error(HOST) == (kind == FAULT_CRC ? KW_EIO : KW_ETIMEOUT));
            CHECK(mmc_card.commands[0] == TRIES && mmc_card.hz == 0u && H->actual_hz == 0u && mmc_clean());
        }
    mmc_power_on('A');
    mmc_fault_on(1, FAULT_SILENT, 0, 1000);                     /* no answer at all: nothing is fitted */
    CHECK(mmc_probe() == 0 && kw_dev_error(HOST) == KW_ENODEV);
    mmc_power_on('A');
    mmc_card.fault.cmd1_busy_polls = 3;
    mmc_fault_on(1, FAULT_SILENT, 2, 1000);                     /* it was there and fell silent, but once more it is not there */
    CHECK(mmc_probe() == 0 && kw_dev_error(HOST) == KW_ENODEV && mmc_card.commands[0] > 1u);
}

static void test_switch_error(void)
{
    static const uint8_t index[] = { 185, 183 };
    uint32_t i;

    for (i = 0; i < sizeof index; i++) {
        mmc_power_on('A');
        mmc_card.fault.switch_error_index = index[i];
        CHECK(mmc_probe() == 1 && kw_dev_error(HOST) == KW_EIO && mmc_card.commands[0] == TRIES);
    }
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_card.fault.switch_error_index = 179;                    /* the select fails, is repeated once, and fails again */
    CHECK(kw_emmc_read(HOST, BOOT1, 0, mmc_back, 1) == KW_EIO && mmc_count(6, 0x01B30100u) == 2u && transfers() == 0u);
    CHECK(mmc_card.commands[8] == 0u && mmc_sound());
    CHECK(kw_emmc_read(HOST, USER, 0, mmc_back, 1) == KW_OK);
    mmc_card.fault.switch_error_index = 0;
    CHECK(kw_emmc_read(HOST, BOOT1, 0, mmc_back, 1) == KW_OK && mmc_sound());
}

/* The set-up of a card that was in use, with one disturbance at any of its commands: the device is healthy, and that is what the
 * caller hears. The sequence starts again once. */
static void test_restart_one_fault(void)
{
    uint32_t n, k, kind;

    CHECK(mmc_start('A') == KW_DEV_READY && kw_emmc_restart(HOST) == KW_OK);
    for (n = k = 0; k < 64u; k++)
        n += mmc_card.commands[k];
    CHECK(n > 10u);
    for (k = 0; k < n; k++)
        for (kind = FAULT_CRC; kind <= FAULT_SILENT; kind++) {
            CHECK(mmc_start('A') == KW_DEV_READY);
            *(kind == FAULT_CRC ? &mmc_card.fault.rsp_crc_cmd : &mmc_card.fault.silent_cmd) = (int32_t)k;
            CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_card.commands[0] <= 2u && mmc_sound());
        }
    CHECK(mmc_start('A') == KW_DEV_READY);                      /* a fault that stays */
    mmc_fault_on(9, FAULT_CRC, 0, 1000);
    CHECK(kw_emmc_restart(HOST) == KW_EIO && mmc_card.commands[0] == 2u && H->card.fails == 1u);
    mmc_fault_on(9, 0, 0, 0);
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_sound());
}

/* ---- one fault in a transfer ---- */
static int short_call(uint32_t job)
{
    uint32_t status = 0;
    int r;

    switch (job) {
    case 0:  return kw_emmc_read(HOST, USER, 5, mmc_back, 3) == KW_OK && mmc_same(mmc_back, 3, 1);
    case 1:  return kw_emmc_write(HOST, BOOT1, 5, mmc_buf, 2) == KW_OK && mmc_holds(BOOT1, 5, 2, 2);
    case 2:  return kw_emmc_get_ext_csd(HOST, mmc_back) == KW_OK && mmc_back[192] == 8u;
    default: r = kw_emmc_get_status(HOST, &status);
             return r == KW_OK && (status & 0x1F00u) == 0x900u;
    }
}

/* The power of the device goes for a moment, at any command of a call: it is set up again, once, and the call succeeds. */
static void test_short_loss(void)
{
    uint32_t job, k;

    for (job = 0; job < 4u; job++)
        for (k = 0; k < 20u; k++) {
            CHECK(mmc_start('A') == KW_DEV_READY);
            mmc_put(USER, 5, 3, 1);
            mmc_fill(mmc_buf, 2, 2);
            mmc_power_cycle_at(k);
            CHECK(short_call(job));
            if (mmc_power_cycles_left())
                break;
            mmc_forgive();
            CHECK(mmc_sound() || (k != 0u && H->card.state == KW_EMMC_ST_READY));
        }
    mmc_forgive();
}

/* What the status behind a transfer says: every bit that names an error counts, once. */
static uint32_t told;
static void tell(void *arg, struct emmc_card *c, uint8_t index, uint32_t cmd_arg)
{
    (void)arg; (void)cmd_arg;
    if (index == 13u) {
        c->latched |= told;
        told = 0;
    }
}

static void test_status_bits(void)
{
    static const uint32_t refuse = 0xC0000000u, protect = 0x04008000u, again = 0x39F90080u;
    uint32_t bit, dir;

    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_put(USER, 5, 1, 1);
    mmc_fill(mmc_buf, 1, 1);
    mmc_card.hook = tell;
    for (bit = 0; bit < 32u; bit++)
        for (dir = 0; dir < 2u; dir++) {
            uint32_t mask = 1u << bit;
            int r;

            if (mask & 0x1F00u)
                continue;                                       /* the state, and "ready" */
            emmc_card_log_clear(&mmc_card);
            mmc_guard_forget();                                 /* a refused address stops all writes */
            told = mask;
            r = dir ? kw_emmc_write(HOST, USER, 5, mmc_buf, 1) : kw_emmc_read(HOST, USER, 5, mmc_back, 1);
            CHECK(r == (mask & refuse ? KW_EINVAL : mask & protect ? KW_EPERM : KW_OK));
            CHECK(transfers() == (mask & again ? 2u : 1u) && mmc_card.commands[0] == 0u && mmc_sound());
        }
}

/* A device in the transfer state that is not ready for data yet: no transfer is sent before it says so. */
static void test_not_ready(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_card.fault.rd_crc_block = 0;
    mmc_card.fault.not_ready = 3;
    CHECK(kw_emmc_read(HOST, USER, 5, mmc_back, 1) == KW_OK);
    CHECK(mmc_logged("17:5 13:10000 13:10000 13:10000 13:10000 17:5 13:10000") && mmc_sound());
}
static void test_data_crc(void)
{
    static const uint8_t cases[][2] = { { 1, 0 }, { 2, 1 }, { 9, 0 }, { 9, 4 }, { 9, 8 } };     /* blocks, the bad one */
    uint32_t i, area;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++)
        for (area = USER; area <= BOOT1; area++) {
            uint32_t n = cases[i][0];

            CHECK(mmc_start('A') == KW_DEV_READY);
            mmc_put(area, 64, n, i);
            mmc_card.fault.rd_crc_block = cases[i][1];
            CHECK(kw_emmc_read(HOST, area, 64, mmc_back, n) == KW_OK && mmc_same(mmc_back, n, i) && mmc_sound());
            CHECK(transfers() == 2u && mmc_card.commands[0] == 0u && mmc_card.commands[12] == (cases[i][1] != n - 1u));
            emmc_card_log_clear(&mmc_card);
            mmc_fill(mmc_buf, n, i + 50u);
            mmc_card.fault.wr_crc_block = cases[i][1];
            CHECK(kw_emmc_write(HOST, area, 64, mmc_buf, n) == KW_OK && mmc_holds(area, 64, n, i + 50u) && mmc_sound());
            CHECK(transfers() == 2u && mmc_card.commands[0] == 0u);
        }
    CHECK(mmc_start('A') == KW_DEV_READY);                      /* the whole path once: status, stop, status, repeat */
    mmc_card.fault.rd_crc_block = 1;
    CHECK(kw_emmc_read(HOST, USER, 8, mmc_back, 4) == KW_OK);
    CHECK(mmc_logged("23:4 18:8 13:10000 12:0 13:10000 23:4 18:8 13:10000"));
}

static void test_command_fault(void)
{
    static const uint8_t reads[] = { 23, 18, 13 }, writes[] = { 23, 25, 13 };
    uint32_t i, kind;

    for (kind = FAULT_CRC; kind <= FAULT_SILENT; kind++)
        for (i = 0; i < 3u; i++) {
            CHECK(mmc_start('A') == KW_DEV_READY);
            mmc_put(USER, 5, 3, 1);
            mmc_fault_on(reads[i], (int)kind, 0, 1);
            CHECK(kw_emmc_read(HOST, USER, 5, mmc_back, 3) == KW_OK && mmc_same(mmc_back, 3, 1) && mmc_sound());
            mmc_fill(mmc_buf, 3, 2);
            mmc_fault_on(writes[i], (int)kind, 0, 1);
            CHECK(kw_emmc_write(HOST, USER, 5, mmc_buf, 3) == KW_OK && mmc_holds(USER, 5, 3, 2) && mmc_sound());
            CHECK(mmc_card.commands[0] == 0u);
        }
    /* Around a boot area. select: its CMD6 or CMD13; back: the same behind the transfer. */
    for (kind = FAULT_CRC; kind <= FAULT_SILENT; kind++)
        for (i = 0; i < 4u; i++) {
            static const uint8_t at[4][2] = { { 6, 0 }, { 13, 0 }, { 6, 1 }, { 13, 2 } };

            CHECK(mmc_start('A') == KW_DEV_READY);
            mmc_put(BOOT2, 7, 2, 3);
            mmc_fault_on(at[i][0], (int)kind, at[i][1], 1);
            CHECK(kw_emmc_read(HOST, BOOT2, 7, mmc_back, 2) == KW_OK && mmc_same(mmc_back, 2, 3) && mmc_sound());
            CHECK(mmc_card.commands[0] == 1u && transfers() == 1u && mmc_count(6, 0x01B30200u) == (i < 2u ? 2u : 1u));
        }
}

static uint32_t rnd_state = 1;
static uint32_t rnd(uint32_t n)
{
    rnd_state ^= rnd_state << 13;
    rnd_state ^= rnd_state >> 17;
    rnd_state ^= rnd_state << 5;
    return rnd_state % n;
}

/* Calls of every kind with one random fault each, against a copy of what the device must hold: no call may fail, but for a sync
 * whose status was the disturbed command. Whether that flush was good is not known: the caller has to ask again. */
#if MMC_STAND_IN
#define CALLS 6000u
#else
#define CALLS 500u
#endif
#define SPAN 24u
static void test_campaign(void)
{
    static uint32_t seeds[3][SPAN];
    uint32_t i, k, failed = 0, wrong = 0, unsound = 0, hit = 0, unknown = 0;

    mmc_power_on('A');
#if KW_CFG_EMMC_CACHE
    mmc_card.cfg.has_cache = 1;
    mmc_card.ext_csd[250] = 1;
#endif
    CHECK(mmc_probe() == 0);
    for (i = 0; i < 3u; i++)
        for (k = 0; k < SPAN; k++)
            mmc_put(i, k, 1, seeds[i][k] = rnd(1000000u));
    for (i = 0; i < CALLS; i++) {
        uint32_t area = rnd(3), n = 1u + rnd(5), block = rnd(SPAN - n), what = rnd(4), at = rnd(8);
        struct emmc_card_fault *f = &mmc_card.fault;

        *(what == 0u ? &f->rsp_crc_cmd : what == 1u ? &f->silent_cmd : what == 2u ? &f->rd_crc_block : &f->wr_crc_block) = (int32_t)at;
        if (rnd(2)) {
            for (k = 0; k < n; k++)
                mmc_fill(mmc_buf + k * 512u, 1, seeds[area][block + k] = rnd(1000000u));
            failed += kw_emmc_write(HOST, area, block, mmc_buf, n) != KW_OK;
        } else {
            failed += kw_emmc_read(HOST, area, block, mmc_back, n) != KW_OK;
            for (k = 0; k < n; k++)
                wrong += !mmc_same(mmc_back + k * 512u, 1, seeds[area][block + k]);
        }
        if (rnd(16) == 0u) {
            const int armed = f->rsp_crc_cmd >= 0 || f->silent_cmd >= 0;

            if (kw_emmc_sync(HOST) != KW_OK) {
                unknown++;
                failed += !armed || f->rsp_crc_cmd >= 0 || f->silent_cmd >= 0 || kw_emmc_sync(HOST) != KW_OK;
            }
        }
        hit += f->rsp_crc_cmd < 0 && f->silent_cmd < 0 && f->rd_crc_block < 0 && f->wr_crc_block < 0;
        f->rsp_crc_cmd = f->silent_cmd = f->rd_crc_block = f->wr_crc_block = -1;
        unsound += H->card.state != KW_EMMC_ST_READY || mmc_card.busy || mmc_card.state != EMMC_TRAN || (mmc_card.ext_csd[179] & 7u);
    }
    CHECK(kw_emmc_sync(HOST) == KW_OK && mmc_card.ncached == 0u);
    for (i = 0; i < 3u; i++)
        for (k = 0; k < SPAN; k++)
            wrong += !mmc_holds(i, k, 1, seeds[i][k]);
    CHECK(KW_CFG_EMMC_CACHE ? unknown < CALLS / 100u : unknown == 0u);
    CHECK(failed == 0u && wrong == 0u && unsound == 0u && hit > CALLS / 4u && mmc_sound());
}

/* ---- the same fault in every attempt ---- */
static void test_ladder(void)
{
    static const uint32_t f_max[] = { 52000000, 20000000, 12000000 };
    uint32_t i;

    for (i = 0; i < 3u; i++) {
        CHECK(mmc_start('A') == KW_DEV_READY);
        H->f_max = f_max[i];
        CHECK(mmc_reattach() == KW_DEV_READY && H->actual_hz == mmc_hw_hz(f_max[i]));
        emmc_card_log_clear(&mmc_card);
        mmc_fault_on(17, FAULT_SILENT, 0, 1000);
        CHECK(kw_emmc_read(HOST, USER, 3, mmc_back, 1) == KW_ETIMEOUT && H->card.state == KW_EMMC_ST_STALE);
        CHECK(mmc_card.commands[17] == TRIES + 1u && mmc_card.commands[0] == 1u && mmc_card.commands[8] == 0u);
        CHECK(mmc_card.hz == mmc_hw_hz(f_max[i]) && H->actual_hz == mmc_card.hz && mmc_card.width == 8u && mmc_card.hs == 1u);
        mmc_fault_on(17, 0, 0, 0);
        CHECK(kw_emmc_read(HOST, USER, 3, mmc_back, 1) == KW_OK && mmc_card.commands[0] == 2u && mmc_sound());
        mmc_fault_on(25, FAULT_CRC, 0, TRIES);                  /* the attempt behind the re-initialisation is good */
        mmc_fill(mmc_buf, 2, 9);
        CHECK(kw_emmc_write(HOST, BOOT1, 3, mmc_buf, 2) == KW_OK && mmc_holds(BOOT1, 3, 2, 9) && mmc_sound());
        CHECK(mmc_card.commands[0] == 3u && mmc_count(6, 0x01B30100u) == 2u);
    }
}

/* A block that a power cut has left unreadable: the device takes the read, says CARD_ECC_FAILED and sends nothing. That is KW_EIO for
 * this block and no time-out of the device: the updater repairs such a slot, but does nothing on a device that is in trouble. */
static void test_lost_block(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_put(USER, 1, 4, 4);
    mmc_card.fault.lost_block = 4;
    emmc_card_log_clear(&mmc_card);
    CHECK(kw_emmc_read(HOST, USER, 3, mmc_back, 1) == KW_EIO && mmc_card.commands[17] == TRIES + 1u && mmc_card.commands[0] == 1u);
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 4) == KW_EIO);
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 2) == KW_OK && kw_emmc_read(HOST, USER, 4, mmc_back, 1) == KW_OK);
    mmc_fill(mmc_buf, 1, 9);
    CHECK(kw_emmc_write(HOST, USER, 3, mmc_buf, 1) == KW_OK && mmc_holds(USER, 3, 1, 9));
    CHECK(kw_emmc_read(HOST, USER, 3, mmc_back, 1) == KW_OK && mmc_sound());
}

/* The device is gone. Never "no device": it was there. Two failed set-ups in a row, and no command is wasted on it any more. */
static void test_dead_device(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_put(USER, 1, 1, 4);
    mmc_card.fault.absent = 1;
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_ETIMEOUT && H->card.state == KW_EMMC_ST_STALE && H->card.fails == 1u);
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_EIO && H->card.state == KW_EMMC_ST_FAILED);
    emmc_card_log_clear(&mmc_card);
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_EIO && kw_emmc_write(HOST, BOOT1, 1, mmc_buf, 1) == KW_EIO);
    CHECK(kw_emmc_sync(HOST) == KW_EIO && mmc_card.nlog == 0u && kw_dev_is_ready(HOST));
    CHECK(kw_emmc_restart(HOST) == KW_EIO && H->card.state == KW_EMMC_ST_STALE);
    mmc_card.fault.absent = 0;
    mmc_card.violations = 0;                                    /* whoever takes the device out changes no clock */
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_sound());
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_OK && mmc_same(mmc_back, 1, 4));

    mmc_card.fault.absent = 1;                                  /* the same from a boot area */
    CHECK(kw_emmc_write(HOST, BOOT2, 1, mmc_buf, 1) == KW_ETIMEOUT && kw_emmc_write(HOST, BOOT2, 1, mmc_buf, 1) == KW_EIO);
    CHECK(H->card.state == KW_EMMC_ST_FAILED);
    mmc_card.fault.absent = 0;
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && mmc_sound());

    emmc_card_log_clear(&mmc_card);
    H->card.state = KW_EMMC_ST_STALE;                           /* one that counts its addresses in another unit */
    mmc_card.cfg.byte_addressed = 1;
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_EIO && transfers() == 0u);
    mmc_card.cfg.byte_addressed = 0;
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_OK && mmc_sound());

    H->card.state = KW_EMMC_ST_STALE;                           /* another device answers: its size is not known */
    mmc_card.cid[1] ^= 0x100u;
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_EIO && kw_dev_is_ready(HOST));
    mmc_card.cid[1] ^= 0x100u;
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_OK && mmc_sound());

    mmc_hw_dead(1);                                             /* the controller does not finish its commands */
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_ETIMEOUT && kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_ETIMEOUT);
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_EIO);
    mmc_hw_dead(0);
    CHECK(kw_emmc_restart(HOST) == KW_OK && kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_OK && mmc_sound());
}

/* ---- a device that stays busy ---- */
/* A CMD6 whose response got lost keeps the device busy for its whole time: the clock may not change before it ends. */
static void test_busy_switch(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_card.fault.busy_us = 400000;
    mmc_fault_on(6, FAULT_CRC, 0, 1);
    CHECK(kw_emmc_read(HOST, BOOT1, 0, mmc_back, 1) == KW_OK && mmc_card.commands[0] == 1u && mmc_clean());
}

#if MMC_STAND_IN
#define LATE    (4u * TICK_MS)

/* A device that needs nearly as long as it states, which is more than the limits have as a minimum. */
static void test_stated_times(void)
{
    uint64_t start;

    mmc_power_on('A');
    mmc_card.ext_csd[248] = 70;                                 /* GENERIC_CMD6_TIME: 700 ms */
    mmc_card.fault.busy_us = 690000;
    CHECK(mmc_probe() == 0 && mmc_card.commands[0] == 1u && mmc_sound());
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_card.commands[0] == 2u && mmc_sound());
    CHECK(kw_emmc_read(HOST, BOOT1, 0, mmc_back, 1) != KW_OK);  /* it states less for the change of the area */

    mmc_power_on('A');
    mmc_card.ext_csd[199] = 90;                                 /* PARTITION_SWITCH_TIME: 900 ms */
    CHECK(mmc_probe() == 0);
    emmc_card_log_clear(&mmc_card);
    mmc_card.fault.busy_us = 890000;
    mmc_fill(mmc_buf, 1, 4);
    CHECK(kw_emmc_write(HOST, BOOT2, 9, mmc_buf, 1) == KW_OK && mmc_holds(BOOT2, 9, 1, 4) && mmc_card.commands[0] == 0u && mmc_sound());

    /* A large write, whose blocks need more than the fixed part of its limit between them. */
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_card.fault.busy_us = 5000000u / H->max_blocks;
    mmc_fill(mmc_buf, H->max_blocks, 5);
    start = mmc_now_ms();
    CHECK(kw_emmc_write(HOST, USER, 0, mmc_buf, H->max_blocks) == KW_OK && mmc_now_ms() - start >= 4900u);
    CHECK(transfers() == 1u && mmc_card.commands[0] == 0u && mmc_holds(USER, 0, H->max_blocks, 5) && mmc_sound());
}

static void test_stuck(void)
{
    uint64_t start;

    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_fill(mmc_buf, 1, 1);
    mmc_card.fault.stuck_prg = 1;                               /* CMD0 frees it, with the clock changed while it is busy */
    start = mmc_now_ms();
    CHECK(kw_emmc_write(HOST, USER, 9, mmc_buf, 1) == KW_OK && mmc_holds(USER, 9, 1, 1) && mmc_sound());
    start = mmc_now_ms() - start;
    CHECK(start >= 2500u + 60000u + 500u && start <= 63000u + 3u * LATE + 4000u);       /* some hosts wait in the request, too */
    CHECK(mmc_card.commands[0] == 1u && transfers() == 2u);

    CHECK(mmc_start('A') == KW_DEV_READY);                      /* a device that obeys RST_n ends the phase before */
    mmc_card.ext_csd[162] = 1;
    CHECK(mmc_reattach() == KW_DEV_READY && (H->card.flags & KW_EMMC_F_RST_N) && mmc_count(EMMC_EV_RST_N, 0) == 1u);
    emmc_card_log_clear(&mmc_card);
    mmc_card.fault.stuck_prg = 1;
    CHECK(kw_emmc_write(HOST, USER, 9, mmc_buf, 2) == KW_OK && mmc_sound());
    CHECK(mmc_logged("23:2 25:9 13:10000 R B400000/1/0 0:0 1:40FF8080 2:0 3:10000 9:10000 B26000000/1/0 7:10000 13:10000 "
                     "6:3B90100 B26000000/1/1 13:10000 B52000000/1/1 6:3B70200 B52000000/8/1 13:10000"
#if KW_CFG_EMMC_ERASE
                     " 6:3AF0100 13:10000"
#endif
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
                     " 6:3220100 13:10000"
#endif
                     " 23:2 25:9 13:10000"));

    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_card.fault.stuck_prg = 0xFF;                            /* every time */
    CHECK(kw_emmc_write(HOST, USER, 9, mmc_buf, 1) == KW_ETIMEOUT && H->card.state == KW_EMMC_ST_STALE);
    CHECK(kw_emmc_write(HOST, USER, 9, mmc_buf, 1) == KW_ETIMEOUT && H->card.state == KW_EMMC_ST_FAILED);
    mmc_card.fault.stuck_prg = 0;
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_sound());
}

static void test_limit(void)
{
    static const uint32_t limits[] = { 100, 500, 1000, 60000 };
    uint32_t i;

    CHECK(mmc_start('A') == KW_DEV_READY);
    for (i = 0; i < 4u; i++) {
        uint64_t start = mmc_now_ms(), took;

        mmc_card.busy = mmc_card.stuck = 1;
        CHECK(kw_mmc_host_lock(HOST) == KW_OK && kw_emmc_wait_busy(HOST, limits[i]) == KW_ETIMEOUT);
        kw_mmc_host_unlock(HOST);
        took = mmc_now_ms() - start;
        CHECK(took >= limits[i] && took <= limits[i] + LATE);
    }
    mmc_card.busy = mmc_card.stuck = 0;
}
#endif

/* ---- loss of power, write protection ---- */
/* What a write of 4 blocks leaves behind when the power goes at block k. */
static void cut(uint32_t k, int reliable)
{
    uint8_t one[512], garbage[512];
    uint32_t i, was, now, spoilt = 0;

    memset(garbage, 0xA5, sizeof garbage);
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_put(USER, 40, 4, 1);
    mmc_fill(mmc_buf, 4, 2);
    mmc_card.fault.power_cut_block = (int32_t)k;
#if KW_CFG_EMMC_RELIABLE
    CHECK((reliable ? kw_emmc_write_reliable(HOST, USER, 40, mmc_buf, 4) : kw_emmc_write(HOST, USER, 40, mmc_buf, 4)) != KW_OK);
#else
    CHECK(kw_emmc_write(HOST, USER, 40, mmc_buf, 4) != KW_OK);
#endif
    CHECK(H->card.state == KW_EMMC_ST_STALE);
    mmc_power_cycle();
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_sound());
    for (i = 0; i < 4u; i++) {
        CHECK(kw_emmc_read(HOST, USER, 40u + i, one, 1) == KW_OK);
        now = memcmp(one, mmc_buf + i * 512u, 512) == 0;
        mmc_fill(mmc_back, 4, 1);
        was = memcmp(one, mmc_back + i * 512u, 512) == 0;
        spoilt += memcmp(one, garbage, 512) == 0;
        CHECK(i < k ? now : i > k || reliable ? was : !now && !was);
    }
    CHECK(spoilt == !reliable);
}

static void test_power_cut(void)
{
    uint32_t k;

    for (k = 0; k < 4u; k++) {
        cut(k, 0);
#if KW_CFG_EMMC_RELIABLE
        cut(k, 1);
#endif
    }
}

static void test_write_protect(void)
{
    uint32_t n;

    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_card.cfg.boot_wp = 1;
    mmc_put(BOOT1, 0, 3, 6);
    mmc_fill(mmc_buf, 3, 7);
    for (n = 1; n <= 3u; n += 2u) {
        emmc_card_log_clear(&mmc_card);
        CHECK(kw_emmc_write(HOST, BOOT1, 0, mmc_buf, n) == KW_EPERM && transfers() == 1u && mmc_card.commands[0] == 0u && mmc_sound());
    }
    CHECK(mmc_holds(BOOT1, 0, 3, 6) && kw_emmc_read(HOST, BOOT1, 0, mmc_back, 3) == KW_OK && mmc_same(mmc_back, 3, 6));
    CHECK(kw_emmc_write(HOST, BOOT2, 0, mmc_buf, 3) == KW_OK && mmc_holds(BOOT2, 0, 3, 7));
}

MMC_SUITE_BEGIN(emmc_errors)
    KW_TEST(test_attach_one_fault)
    KW_TEST(test_attach_every_time)
    KW_TEST(test_switch_error)
    KW_TEST(test_restart_one_fault)
    KW_TEST(test_short_loss)
    KW_TEST(test_status_bits)
    KW_TEST(test_not_ready)
    KW_TEST(test_data_crc)
    KW_TEST(test_command_fault)
    KW_TEST(test_campaign)
    KW_TEST(test_ladder)
    KW_TEST(test_lost_block)
    KW_TEST(test_dead_device)
    KW_TEST(test_busy_switch)
#if MMC_STAND_IN
    KW_TEST(test_stated_times)
    KW_TEST(test_stuck)
    KW_TEST(test_limit)
#endif
    KW_TEST(test_power_cut)
    KW_TEST(test_write_protect)
MMC_SUITE_END(emmc_errors)

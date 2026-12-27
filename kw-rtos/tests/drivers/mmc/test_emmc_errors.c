/* eMMC subsystem: disturbed commands and blocks, devices that refuse, hang, die or lose their power.
 * eMMC 서브시스템에서 명령과 블록의 오류, 거부하거나 멈추거나 동작하지 않거나 전원이 끊긴 장치를 시험한다. */
#include "../../../subsys/emmc/kw_emmc_priv.h"
#include "mmc_fixture.h"

#define TRIES   (KW_CFG_EMMC_RETRIES + 1u)

static uint32_t transfers(void)
{
    return mmc_card.commands[17] + mmc_card.commands[18] + mmc_card.commands[24] + mmc_card.commands[25];
}

/* ---- attach ----
 * 연결 */
/* One disturbance at any command of an attach, at power-on and after a suspend: the device is ready all the same, and the
 * sequence has started again once at most. A device that is still busy with the CMD6 behind a lost response keeps its clock.
 * 전원을 켤 때와 중단 뒤에 연결 명령 중 어느 하나에서 오류를 한 번 일으킨다. 그래도 장치는 준비되고 처음부터 다시 시작한
 * 횟수는 최대 한 번이다. 응답이 사라진 뒤에도 장치가 CMD6을 처리 중이면 클록을 유지한다. */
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
                uint32_t twice = kind == 1u || order[k] > 1u;       /* neither CMD0 nor CMD1 has a CRC to be wrong
                     * CMD0과 CMD1 모두 CRC가 없어 CRC 오류가 날 수 없다. */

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
                    twice = 0;                                      /* after power-on the device is idle without it
                         * 전원을 켠 뒤에는 이것 없이도 장치가 유휴 상태다. */
                CHECK(mmc_card.commands[0] == 1u + twice);
            }
    }
}

/* The same disturbance in every attempt.
 * 시도할 때마다 같은 오류를 일으킨다. */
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
    mmc_fault_on(1, FAULT_SILENT, 0, 1000);                     /* no answer at all: nothing is fitted
                                                                 * 전혀 응답하지 않으면 장착된 것이 없다. */
    CHECK(mmc_probe() == 0 && kw_dev_error(HOST) == KW_ENODEV);
    mmc_power_on('A');
    mmc_card.fault.cmd1_busy_polls = 3;
    mmc_fault_on(1, FAULT_SILENT, 2, 1000);                     /* it was there and fell silent, but once more it is not there
                                                                 * 있다가 응답이 끊겼고 다시 확인해도 없다. */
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
    mmc_card.fault.switch_error_index = 179;                    /* the select fails, is repeated once, and fails again
                                                                 * 선택이 실패해 한 번 반복하고 다시 실패한다. */
    CHECK(kw_emmc_read(HOST, BOOT1, 0, mmc_back, 1) == KW_EIO && mmc_count(6, 0x01B30100u) == 2u && transfers() == 0u);
    CHECK(mmc_card.commands[8] == 0u && mmc_sound());
    CHECK(kw_emmc_read(HOST, USER, 0, mmc_back, 1) == KW_OK);
    mmc_card.fault.switch_error_index = 0;
    CHECK(kw_emmc_read(HOST, BOOT1, 0, mmc_back, 1) == KW_OK && mmc_sound());
}

/* The set-up of a card that was in use, with one disturbance at any of its commands: the device is healthy, and that is what the
 * caller hears. The sequence starts again once.
 * 사용 중이던 카드의 설정 명령 하나에 오류를 한 번 일으킨다. 장치는 정상이며 호출자도 정상이라는 결과를 받는다. 설정 순서를 한
 * 번 다시 시작한다. */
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
    CHECK(mmc_start('A') == KW_DEV_READY);                      /* a fault that stays / 계속되는 오류 */
    mmc_fault_on(9, FAULT_CRC, 0, 1000);
    CHECK(kw_emmc_restart(HOST) == KW_EIO && mmc_card.commands[0] == 2u && H->card.fails == 1u);
    mmc_fault_on(9, 0, 0, 0);
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_sound());
}

/* ---- one fault in a transfer ----
 * 전송 중 오류 한 번 */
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

/* The power of the device goes for a moment, at any command of a call: it is set up again, once, and the call succeeds.
 * 호출의 어느 명령에서든 장치 전원이 잠시 끊긴다. 한 번 다시 설정하고 호출은 성공한다. */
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

/* What the status behind a transfer says: every bit that names an error counts, once.
 * 전송 뒤의 상태에서 오류를 나타내는 각 비트를 한 번씩 반영한다. */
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
                continue;                                       /* the state, and "ready" / 상태와 "준비됨" */
            emmc_card_log_clear(&mmc_card);
            mmc_guard_forget();                                 /* a refused address stops all writes
                                                                 * 주소가 거부되면 모든 쓰기를 중단한다. */
            told = mask;
            r = dir ? kw_emmc_write(HOST, USER, 5, mmc_buf, 1) : kw_emmc_read(HOST, USER, 5, mmc_back, 1);
            CHECK(r == (mask & refuse ? KW_EINVAL : mask & protect ? KW_EPERM : KW_OK));
            CHECK(transfers() == (mask & again ? 2u : 1u) && mmc_card.commands[0] == 0u && mmc_sound());
        }
}

/* A device in the transfer state that is not ready for data yet: no transfer is sent before it says so.
 * 전송 상태지만 아직 데이터를 받을 준비가 안 된 장치다. 준비되었다고 알릴 때까지 전송을 보내지 않는다. */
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
    static const uint8_t cases[][2] = { { 1, 0 }, { 2, 1 }, { 9, 0 }, { 9, 4 }, { 9, 8 } };     /* blocks, the bad one
         * 블록 수와 잘못된 블록 */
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
    CHECK(mmc_start('A') == KW_DEV_READY);                      /* the whole path once: status, stop, status, repeat
                                                                 * 전체 경로를 한 번 거친다. 상태, 정지, 상태, 재시도 순이다. */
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
    /* Around a boot area. select: its CMD6 or CMD13; back: the same behind the transfer.
     * 부팅 영역 관련 명령이다. select는 영역 선택 때의 CMD6 또는 CMD13, back은 전송 뒤의 같은 명령이다. */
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
 * whose status was the disturbed command. Whether that flush was good is not known: the caller has to ask again.
 * 모든 종류의 호출마다 무작위 오류를 하나씩 넣고 장치에 있어야 하는 내용의 복사본과 대조한다. 상태 명령에 오류가 난 동기화
 * 외에는 어떤 호출도 실패하면 안 된다. 이때 플러시 성공 여부를 알 수 없으므로 호출자가 다시 요청해야 한다. */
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

/* ---- the same fault in every attempt ----
 * 매번 같은 오류 */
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
        mmc_fault_on(25, FAULT_CRC, 0, TRIES);                  /* the attempt behind the re-initialisation is good
                                                                 * 재초기화 뒤의 시도는 성공한다. */
        mmc_fill(mmc_buf, 2, 9);
        CHECK(kw_emmc_write(HOST, BOOT1, 3, mmc_buf, 2) == KW_OK && mmc_holds(BOOT1, 3, 2, 9) && mmc_sound());
        CHECK(mmc_card.commands[0] == 3u && mmc_count(6, 0x01B30100u) == 2u);
    }
}

/* A block that a power cut has left unreadable: the device takes the read, says CARD_ECC_FAILED and sends nothing. That is KW_EIO for
 * this block and no time-out of the device: the updater repairs such a slot, but does nothing on a device that is in trouble.
 * 정전으로 읽을 수 없게 된 블록이다. 장치는 읽기 요청을 받고 CARD_ECC_FAILED를 알리며 데이터를 보내지 않는다. 해당 블록의
 * KW_EIO이며 장치 타임아웃은 아니다. 업데이터는 이런 slot을 복구하지만 장치에 문제가 있으면 아무 작업도 하지 않는다. */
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

/* The device is gone. Never "no device": it was there. Two failed set-ups in a row, and no command is wasted on it any more.
 * 장치가 사라졌다. 원래 있었으므로 "장치 없음"으로 보고하지 않는다. 설정이 두 번 연속 실패하면 더는 명령을 낭비하지 않는다. */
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
    mmc_card.violations = 0;                                    /* whoever takes the device out changes no clock
                                                                 * 장치를 빼는 쪽은 클록을 바꾸지 않는다. */
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_sound());
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_OK && mmc_same(mmc_back, 1, 4));

    mmc_card.fault.absent = 1;                                  /* the same from a boot area
                                                                 * 부팅 영역에서도 같은 경우를 시험한다. */
    CHECK(kw_emmc_write(HOST, BOOT2, 1, mmc_buf, 1) == KW_ETIMEOUT && kw_emmc_write(HOST, BOOT2, 1, mmc_buf, 1) == KW_EIO);
    CHECK(H->card.state == KW_EMMC_ST_FAILED);
    mmc_card.fault.absent = 0;
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && mmc_sound());

    emmc_card_log_clear(&mmc_card);
    H->card.state = KW_EMMC_ST_STALE;                           /* one that counts its addresses in another unit
                                                                 * 주소를 다른 단위로 세는 장치 */
    mmc_card.cfg.byte_addressed = 1;
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_EIO && transfers() == 0u);
    mmc_card.cfg.byte_addressed = 0;
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_OK && mmc_sound());

    H->card.state = KW_EMMC_ST_STALE;                           /* another device answers: its size is not known
                                                                 * 다른 장치가 응답해 크기를 알 수 없다. */
    mmc_card.cid[1] ^= 0x100u;
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_EIO && kw_dev_is_ready(HOST));
    mmc_card.cid[1] ^= 0x100u;
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_OK && mmc_sound());

    mmc_hw_dead(1);                                             /* the controller does not finish its commands
                                                                 * 컨트롤러가 명령을 끝내지 않는다. */
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_ETIMEOUT && kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_ETIMEOUT);
    CHECK(kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_EIO);
    mmc_hw_dead(0);
    CHECK(kw_emmc_restart(HOST) == KW_OK && kw_emmc_read(HOST, USER, 1, mmc_back, 1) == KW_OK && mmc_sound());
}

/* ---- a device that stays busy ----
 * 계속 사용 중인 장치 */
/* A CMD6 whose response got lost keeps the device busy for its whole time: the clock may not change before it ends.
 * CMD6 응답이 사라져도 장치는 명령 시간 내내 사용 중이다. 끝나기 전에 클록을 바꾸면 안 된다. */
static void test_busy_switch(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_card.fault.busy_us = 400000;
    mmc_fault_on(6, FAULT_CRC, 0, 1);
    CHECK(kw_emmc_read(HOST, BOOT1, 0, mmc_back, 1) == KW_OK && mmc_card.commands[0] == 1u && mmc_clean());
}

#if MMC_STAND_IN
#define LATE    (4u * TICK_MS)

/* A device that needs nearly as long as it states, which is more than the limits have as a minimum.
 * 장치가 알린 시간만큼 거의 다 써야 하는 경우다. 시간 한도의 최솟값보다 길다. */
static void test_stated_times(void)
{
    uint64_t start;

    mmc_power_on('A');
    mmc_card.ext_csd[248] = 70;                                 /* GENERIC_CMD6_TIME: 700 ms / GENERIC_CMD6_TIME은 700 ms다. */
    mmc_card.fault.busy_us = 690000;
    CHECK(mmc_probe() == 0 && mmc_card.commands[0] == 1u && mmc_sound());
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_card.commands[0] == 2u && mmc_sound());
    CHECK(kw_emmc_read(HOST, BOOT1, 0, mmc_back, 1) != KW_OK);  /* it states less for the change of the area
                                                                 * 영역을 바꿀 때는 더 짧은 시간을 알린다. */

    mmc_power_on('A');
    mmc_card.ext_csd[199] = 90;                                 /* PARTITION_SWITCH_TIME: 900 ms
                                                                 * PARTITION_SWITCH_TIME은 900 ms다. */
    CHECK(mmc_probe() == 0);
    emmc_card_log_clear(&mmc_card);
    mmc_card.fault.busy_us = 890000;
    mmc_fill(mmc_buf, 1, 4);
    CHECK(kw_emmc_write(HOST, BOOT2, 9, mmc_buf, 1) == KW_OK && mmc_holds(BOOT2, 9, 1, 4) && mmc_card.commands[0] == 0u && mmc_sound());

    /* A large write, whose blocks need more than the fixed part of its limit between them.
     * 블록 사이에 필요한 시간이 한도의 고정 부분보다 긴 대용량 쓰기 */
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
    mmc_card.fault.stuck_prg = 1;                               /* CMD0 frees it, with the clock changed while it is busy
                                                                 * 사용 중 클록이 바뀌며 CMD0이 장치를 해제한다. */
    start = mmc_now_ms();
    CHECK(kw_emmc_write(HOST, USER, 9, mmc_buf, 1) == KW_OK && mmc_holds(USER, 9, 1, 1) && mmc_sound());
    start = mmc_now_ms() - start;
    CHECK(start >= 2500u + 60000u + 500u && start <= 63000u + 3u * LATE + 4000u);       /* some hosts wait in the request, too
         * 일부 호스트는 요청 안에서도 기다린다. */
    CHECK(mmc_card.commands[0] == 1u && transfers() == 2u);

    CHECK(mmc_start('A') == KW_DEV_READY);                      /* a device that obeys RST_n ends the phase before
                                                                 * RST_n에 따르는 장치는 그 전에 단계를 끝낸다. */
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
    mmc_card.fault.stuck_prg = 0xFF;                            /* every time / 매번 */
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

/* ---- loss of power, write protection ----
 * 전원 차단과 쓰기 보호 */
/* What a write of 4 blocks leaves behind when the power goes at block k.
 * 4블록을 쓰는 중 블록 k에서 전원이 끊겼을 때 남은 내용 */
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

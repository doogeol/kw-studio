/* eMMC subsystem: suspend and resume, the hand-over before a reset, and the options that act at these places.
 * eMMC 서브시스템의 중단과 재개, 리셋 전 인계, 이때 적용되는 옵션을 확인한다. */
#include <kw/storage.h>
#include "mmc_fixture.h"
#include "tblk.h"

#define BLOCKS_SYNCED (((const struct tblk_data *)kw_dev_blk0.data)->syncs)

#if KW_CFG_EMMC_POWER_OFF_NOTIFY
/* The last command in the log.
 * 로그의 마지막 명령 */
static int last_is(uint8_t command, uint32_t arg)
{
    const struct emmc_card_event *e = &mmc_card.log[mmc_card.nlog - 1u];

    return mmc_card.nlog != 0u && mmc_card.nlog <= EMMC_LOG_MAX && e->what == command && e->arg == arg;
}
#endif

/* A device that is out of step, as after a fault that no repeat has cured.
 * 재시도로 복구하지 못한 오류 뒤처럼 동기화가 어긋난 장치 */
static void make_stale(void)
{
    mmc_fault_on(17, FAULT_SILENT, 0, 1000);
    CHECK(kw_emmc_read(HOST, USER, 0, mmc_back, 1) == KW_ETIMEOUT && H->card.state == KW_EMMC_ST_STALE);
    mmc_fault_on(17, 0, 0, 0);
    emmc_card_log_clear(&mmc_card);
}

/* ---- suspend and resume ----
 * 중단과 재개 */
static void test_suspend(void)
{
    uint32_t status;

    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_fill(mmc_buf, 2, 1);
    CHECK(kw_emmc_write(HOST, USER, 77, mmc_buf, 2) == KW_OK);
    CHECK(kw_pm_suspend() == KW_OK && mmc_card.hz == 0u && H->actual_hz == 0u && H->card.state == KW_EMMC_ST_NONE);
    CHECK(kw_emmc_read(HOST, USER, 77, mmc_back, 2) == KW_ENODEV && kw_emmc_write(HOST, USER, 77, mmc_buf, 2) == KW_ENODEV);
    CHECK(kw_emmc_sync(HOST) == KW_ENODEV && kw_emmc_quiesce(HOST) == KW_ENODEV && kw_emmc_restart(HOST) == KW_ENODEV);
    CHECK(kw_emmc_get_ext_csd(HOST, mmc_back) == KW_ENODEV && kw_emmc_get_info(HOST, (void *)mmc_back) == KW_ENODEV);
    CHECK(kw_pm_resume() == 0 && mmc_sound());
    CHECK(kw_emmc_read(HOST, USER, 77, mmc_back, 2) == KW_OK && mmc_same(mmc_back, 2, 1));

    make_stale();                                               /* no command for a device that is out of step
                                                                 * 동기화가 어긋난 장치에는 명령을 보내지 않는다. */
    CHECK(kw_pm_suspend() == KW_OK && mmc_logged("B0") && mmc_card.hz == 0u);
    CHECK(kw_pm_resume() == 0 && mmc_sound());

    H->f_max = 1000000;                                         /* 8 clocks are 8 us here: they pass before the clock stops
                                                                 * 여기서 클록 8회는 8 us다. 이 시간이 지난 뒤 클록을 멈춘다. */
    CHECK(mmc_reattach() == KW_DEV_READY && kw_emmc_get_status(HOST, &status) == KW_OK && kw_pm_suspend() == KW_OK && mmc_clean());
    CHECK(kw_pm_resume() == 0);
    H->f_max = 52000000;

    CHECK(kw_pm_suspend() == KW_OK);                            /* it does not come back, and then it does
                                                                 * 복귀하지 않다가 이후에 복귀한다. */
    mmc_card.fault.absent = 1;
    CHECK(kw_pm_resume() == 1 && kw_dev_state(HOST) == KW_DEV_FAILED && kw_dev_error(HOST) == KW_ENODEV && mmc_card.hz == 0u);
    CHECK(kw_emmc_read(HOST, USER, 77, mmc_back, 1) == KW_ENODEV && kw_emmc_quiesce(HOST) == KW_ENODEV);
    CHECK(H->lock.owner == NULL && H->card.state == KW_EMMC_ST_NONE);
}

/* What remove() of a host does.
 * 호스트의 remove()가 하는 일 */
static void test_give_up(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    HOST->state->state = KW_DEV_STOPPING;                       /* as the driver core has it around remove()
                                                                 * 드라이버 코어가 remove() 전후에 설정하는 상태와 같다. */
    CHECK(kw_mmc_host_lock(HOST) == KW_OK && kw_emmc_detach(HOST, 0) == KW_OK && kw_emmc_detach(HOST, 0) == KW_OK);
    HOST->state->state = KW_DEV_READY;
    kw_mmc_host_unlock(HOST);
    CHECK(mmc_card.nlog == 0u && H->card.state == KW_EMMC_ST_NONE);
    CHECK(kw_emmc_read(HOST, USER, 0, mmc_back, 1) == KW_ENODEV && kw_emmc_restart(HOST) == KW_ENODEV && mmc_card.nlog == 0u);
    mmc_card.fault.absent = 1;                                  /* an attach that fails leaves the clock stopped by itself
                                                                 * 연결이 실패하면 자체적으로 클록을 멈춘다. */
    HOST->state->state = KW_DEV_STARTING;                       /* and around resume() / resume() 전후에도 같다. */
    CHECK(kw_emmc_attach(HOST) == KW_ENODEV && mmc_card.hz == 0u && H->actual_hz == 0u && H->card.state == KW_EMMC_ST_NONE);
    mmc_card.fault.absent = 0;
    CHECK(kw_emmc_attach(HOST) == KW_OK && mmc_sound());
    HOST->state->state = KW_DEV_READY;
}

/* ---- before a reset ----
 * 리셋 전 */
static void test_quiesce(void)
{
    uint32_t status;

    mmc_power_on('A');                                          /* nothing is probed: there is no lock to take
                                                                 * probe된 장치가 없어 잡을 잠금이 없다. */
    CHECK(kw_emmc_quiesce(HOST) == KW_ENODEV && kw_emmc_restart(HOST) == KW_ENODEV && H->lock.owner == NULL && mmc_card.nlog == 0u);

    CHECK(mmc_start('A') == KW_DEV_READY);
    CHECK(kw_emmc_write(HOST, BOOT1, 0, mmc_buf, 1) == KW_OK);
    emmc_card_log_clear(&mmc_card);
    CHECK(kw_emmc_quiesce(HOST) == KW_OK && mmc_card.state == EMMC_TRAN && !mmc_card.busy && !(mmc_card.ext_csd[179] & 7u));
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
    CHECK(last_is(6, 0x03220200u) && mmc_card.ext_csd[34] == 2u);
#endif
    CHECK(mmc_card.nlog == (KW_CFG_EMMC_POWER_OFF_NOTIFY != 0) && mmc_card.hz == mmc_hw_hz(52000000));
    emmc_card_log_clear(&mmc_card);
    CHECK(kw_emmc_read(HOST, USER, 0, mmc_back, 1) == KW_ENODEV && kw_emmc_write(HOST, USER, 0, mmc_buf, 1) == KW_ENODEV);
    CHECK(kw_emmc_sync(HOST) == KW_ENODEV && kw_emmc_get_status(HOST, &status) == KW_ENODEV && kw_emmc_quiesce(HOST) == KW_OK);
    CHECK(mmc_card.nlog == 0u);
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_sound() && kw_emmc_read(HOST, USER, 0, mmc_back, 1) == KW_OK);
    CHECK(kw_emmc_quiesce(HOST) == KW_OK && kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && mmc_sound());

    make_stale();
    CHECK(kw_emmc_quiesce(HOST) == KW_OK && mmc_card.nlog == 0u && H->card.state == KW_EMMC_ST_QUIET);
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_sound());
}

static void test_sync_all(void)
{
    uint32_t before = BLOCKS_SYNCED;

    CHECK(mmc_start('A') == KW_DEV_READY && kw_dev_is_ready(&kw_dev_ramdisk0) && !kw_dev_is_ready(NO_CARD));
    CHECK(kw_storage_sync_all() == KW_OK && BLOCKS_SYNCED == before + 1u && H->card.state == KW_EMMC_ST_QUIET);
    CHECK(mmc_card.commands[6] == (KW_CFG_EMMC_POWER_OFF_NOTIFY != 0));
    CHECK(kw_storage_sync_all() == KW_OK && kw_emmc_restart(HOST) == KW_OK && mmc_sound());
    mmc_power_on('A');                                          /* before anything is probed / 어떤 장치도 probe하기 전 */
    CHECK(kw_storage_sync_all() == KW_OK && mmc_card.nlog == 0u);
}

/* ---- options ----
 * 옵션 */
#if KW_CFG_EMMC_CACHE
#define FLUSH 0x03200100u

static void start_cached(void)
{
    mmc_power_on('A');
    mmc_card.cfg.has_cache = 1;
    mmc_card.ext_csd[250] = 1;                                  /* CACHE_SIZE 256 kbit / CACHE_SIZE는 256 kbit다. */
    CHECK(mmc_probe() == 0 && (H->card.flags & KW_EMMC_F_CACHE) && mmc_card.ext_csd[33] == 1u && mmc_count(6, 0x03210100u) == 1u);
    emmc_card_log_clear(&mmc_card);
}

static void write_cached(uint32_t seed)
{
    mmc_fill(mmc_buf, 2, seed);
    CHECK(kw_emmc_write(HOST, USER, 30, mmc_buf, 2) == KW_OK && mmc_card.ncached == 2u && (H->card.flags & KW_EMMC_F_DIRTY));
    emmc_card_log_clear(&mmc_card);
}

static void test_cache(void)
{
    start_cached();
    CHECK(kw_emmc_sync(HOST) == KW_OK && mmc_card.nlog == 0u);
    write_cached(1);
    CHECK(kw_emmc_sync(HOST) == KW_OK && mmc_logged("6:3200100 13:10000") && mmc_card.ncached == 0u);
    CHECK(kw_emmc_sync(HOST) == KW_OK && mmc_card.nlog == 0u);
    write_cached(2);
    CHECK(kw_part_sync(kw_part_find(9)) == KW_OK && mmc_card.ncached == 0u);
    write_cached(3);
    CHECK(kw_pm_suspend() == KW_OK && mmc_card.log[0].what == 6u && mmc_card.log[0].arg == FLUSH && mmc_card.ncached == 0u);
    CHECK(kw_pm_resume() == 0 && mmc_sound() && mmc_holds(USER, 30, 2, 3) && mmc_card.ext_csd[33] == 1u);
    write_cached(4);
    CHECK(kw_emmc_quiesce(HOST) == KW_OK && mmc_count(6, FLUSH) == 1u && mmc_card.ncached == 0u && kw_emmc_restart(HOST) == KW_OK);
    write_cached(5);                                            /* a disturbed flush is repeated
                                                                 * 오류가 생긴 플러시를 반복한다. */
    mmc_fault_on(6, FAULT_CRC, 0, 1);
    CHECK(kw_emmc_sync(HOST) == KW_OK && mmc_count(6, FLUSH) == 2u && mmc_card.ncached == 0u && mmc_sound());
    mmc_fill(mmc_buf, 1, 6);                                    /* this one goes past the cache
                                                                 * 이 작업은 캐시를 거치지 않는다. */
    CHECK(kw_emmc_write_reliable(HOST, USER, 30, mmc_buf, 1) == KW_OK && !(H->card.flags & KW_EMMC_F_DIRTY) && mmc_card.ncached == 0u);

    CHECK(mmc_start('A') == KW_DEV_READY && !(H->card.flags & KW_EMMC_F_CACHE));    /* a part without a cache / 캐시 없는 부품 */
    CHECK(kw_emmc_write(HOST, USER, 30, mmc_buf, 2) == KW_OK && !(H->card.flags & KW_EMMC_F_DIRTY));
}

static void test_cache_flush_error(void)
{
    uint32_t before = BLOCKS_SYNCED;

    start_cached();
    write_cached(1);
    mmc_card.fault.flush_fails = 1;
    CHECK(kw_emmc_sync(HOST) == KW_EIO && mmc_sound());         /* the card stays usable, and suspend is refused
                                                                 * 카드는 계속 사용할 수 있고 중단은 거부된다. */
    CHECK(kw_pm_suspend() == KW_EIO && kw_dev_is_ready(HOST) && mmc_sound() && mmc_card.ncached == 2u);
    CHECK(kw_emmc_read(HOST, USER, 30, mmc_back, 2) == KW_OK && mmc_same(mmc_back, 2, 1));
    mmc_card.fault.flush_fails = 0;
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && mmc_holds(USER, 30, 2, 1) && mmc_sound());

    write_cached(2);
    mmc_card.fault.flush_fails = 1;
    before = BLOCKS_SYNCED;
    CHECK(kw_storage_sync_all() == KW_EIO && BLOCKS_SYNCED == before + 1u && H->card.state == KW_EMMC_ST_QUIET);
    mmc_card.fault.flush_fails = 0;
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_count(6, FLUSH) != 0u && mmc_card.ncached == 0u && kw_emmc_sync(HOST) == KW_OK);
}

/* The ways to ask whether everything is stored.
 * 모든 내용이 저장되었는지 확인하는 방법들 */
#define WAYS 4u
static int ask(uint32_t way)
{
    return way == 0u ? kw_emmc_sync(HOST) : way == 1u ? kw_pm_suspend() : way == 2u ? kw_emmc_quiesce(HOST) : kw_storage_sync_all();
}

/* The device tells once that a flush has failed, and what it could not store is gone: another flush would have nothing to do and
 * end well. Whoever has asked hears of it, also when the response to the CMD6 or to the CMD13 behind it does not arrive.
 * 장치는 플러시 실패를 한 번 알리고 저장하지 못한 내용은 사라진다. 다시 플러시하면 할 일이 없어 성공할 것이다. CMD6 또는 그
 * 뒤의 CMD13 응답이 오지 않아도 요청한 쪽에 실패를 알려야 한다. */
static void test_cache_flush_loss(void)
{
    uint32_t way, bad;

    for (way = 0; way < WAYS; way++)
        for (bad = 0; bad < 5u; bad++) {
            start_cached();
            mmc_put(USER, 30, 2, 9);
            write_cached(1);
            mmc_card.fault.flush_loses = 1;
            if (bad != 0u)
                mmc_fault_on(bad <= 2u ? 13 : 6, bad & 1u ? FAULT_CRC : FAULT_SILENT, 0, 1);
            CHECK(ask(way) != KW_OK && mmc_card.fault.flush_loses == 0u && mmc_holds(USER, 30, 2, 9));
            if (way < 2u)                                       /* the card stays usable / 카드는 계속 쓸 수 있다. */
                CHECK(mmc_sound() && kw_emmc_sync(HOST) == KW_OK && kw_emmc_sync(HOST) == KW_OK && mmc_sound());
        }
    for (bad = 0; bad < 2u; bad++) {                            /* a healthy flush whose CMD6 is disturbed, and nothing is lost
                                                                 * CMD6에서 오류가 생겼지만 플러시 자체는 정상이고 손실이 없다. */
        start_cached();
        write_cached(2);
        mmc_fault_on(6, bad ? FAULT_CRC : FAULT_SILENT, 0, 1);
        CHECK(kw_emmc_sync(HOST) == KW_OK && mmc_count(6, FLUSH) == 2u && mmc_card.ncached == 0u && mmc_sound());
        write_cached(3);
        mmc_fault_on(6, bad ? FAULT_CRC : FAULT_SILENT, 0, 2);
        CHECK(kw_emmc_sync(HOST) != KW_OK && mmc_count(6, FLUSH) == 2u && mmc_sound());
        CHECK(kw_emmc_sync(HOST) == KW_OK && mmc_card.ncached == 0u && mmc_holds(USER, 30, 2, 3) && mmc_sound());
    }
}

/* What was written behind a loss is stored before the loss is told: in most of these ways there is no later flush.
 * 이 방법들은 대부분 나중에 플러시할 기회가 없으므로 손실을 알리기 전에 손실 이후에 쓴 내용을 저장한다. */
static void test_cache_behind_loss(void)
{
    uint32_t way;

    for (way = 0; way < WAYS; way++) {
        start_cached();
        write_cached(1);
        mmc_power_cycle();
        mmc_fill(mmc_buf, 2, 2);
        CHECK(kw_emmc_write(HOST, USER, 50, mmc_buf, 2) == KW_OK && H->card.lost == 1u && (H->card.flags & KW_EMMC_F_DIRTY));
        mmc_forgive();
        emmc_card_log_clear(&mmc_card);
        CHECK(ask(way) == KW_EIO && mmc_count(6, FLUSH) == 1u && mmc_card.ncached == 0u && H->card.lost == 0u);
        if (way < 2u)
            CHECK(ask(way) == KW_OK);
        mmc_power_cycle();
        CHECK(mmc_holds(USER, 50, 2, 2));
        if (way == 1u)
            CHECK(kw_pm_resume() == 0);
        else
            CHECK(kw_emmc_restart(HOST) == KW_OK);
        mmc_forgive();
        CHECK(kw_emmc_sync(HOST) == KW_OK && mmc_sound());
    }
    start_cached();                                             /* the loss and the flush both: one error for both
                                                                 * 손실과 플러시 실패가 함께 있으면 오류 하나로 둘 다 알린다. */
    write_cached(1);
    H->card.lost = 1;
    mmc_card.fault.flush_loses = 1;
    CHECK(kw_emmc_sync(HOST) == KW_EIO && kw_emmc_sync(HOST) == KW_OK && mmc_sound());
}

/* CMD0 empties the cache of the device.
 * CMD0이 장치 캐시를 비운다. */
static void test_cache_and_reset(void)
{
    uint32_t i;

    start_cached();
    write_cached(1);
    make_stale();
    CHECK(mmc_card.ncached == 0u && mmc_holds(USER, 30, 2, 1) && kw_emmc_sync(HOST) == KW_OK && mmc_sound());

    for (i = 0; i < 2u; i++) {                                  /* the flush before it fails: said once
                                                                 * 그 전의 플러시가 실패하면 한 번만 알린다. */
        start_cached();
        mmc_put(USER, 30, 2, 9);
        write_cached(2);
        mmc_card.fault.flush_fails = 1;
        make_stale();
        mmc_card.fault.flush_fails = 0;
        CHECK(mmc_holds(USER, 30, 2, 9) && H->card.lost == 1u);
        if (i == 0u)
            CHECK(kw_emmc_sync(HOST) == KW_EIO && kw_emmc_sync(HOST) == KW_OK && mmc_sound());
        else                                                    /* by the end of the use / 사용이 끝날 때까지 */
            CHECK(kw_emmc_quiesce(HOST) == KW_EIO && mmc_card.nlog == 0u && kw_emmc_restart(HOST) == KW_OK &&
                  kw_emmc_sync(HOST) == KW_OK);
    }
    start_cached();                                             /* a stale card takes no flush: data may be lost
                                                                 * 상태가 오래되어 유효하지 않은 카드는 플러시할 수 없어
                                                                 * 데이터가 사라질 수 있다. */
    write_cached(3);
    H->card.state = KW_EMMC_ST_STALE;
    CHECK(kw_pm_suspend() == KW_EIO && mmc_card.nlog == 0u && kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && mmc_sound());
}

#if MMC_STAND_IN
/* A device that hangs while it programs gets no CMD6: it would not be allowed.
 * 프로그램 도중 멈춘 장치에는 CMD6이 허용되지 않아 보내지 않는다. */
static void test_cache_stuck(void)
{
    start_cached();
    write_cached(1);
    mmc_card.fault.stuck_prg = 1;
    mmc_fill(mmc_buf, 2, 2);
    CHECK(kw_emmc_write(HOST, USER, 60, mmc_buf, 2) == KW_OK && mmc_count(6, FLUSH) == 0u && mmc_sound());
    CHECK(kw_emmc_sync(HOST) == KW_EIO && kw_emmc_sync(HOST) == KW_OK && mmc_holds(USER, 60, 2, 2));
}
#endif
#endif

#if KW_CFG_EMMC_SLEEP
static void test_sleep(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    CHECK(kw_pm_suspend() == KW_OK && mmc_card.state == EMMC_SLP);
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
    CHECK(mmc_card.ext_csd[34] == 4u && mmc_logged("6:3220400 7:0 5:18000 B0"));
#else
    CHECK(mmc_logged("7:0 5:18000 B0"));
#endif
    CHECK(kw_pm_resume() == 0 && mmc_sound());                  /* CMD0 wakes it / CMD0이 깨운다. */
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
    emmc_card_log_clear(&mmc_card);
    mmc_card.fault.busy_us = 400000;                            /* longer than it had said: nothing is sent to a busy device
                                                                 * 장치가 알린 시간보다 길다. 사용 중인 장치에는 아무것도
                                                                 * 보내지 않는다. */
    CHECK(kw_pm_suspend() == KW_OK && mmc_logged("6:3220400 B0"));
    mmc_card.fault.busy_us = 300;
    CHECK(kw_pm_resume() == 0 && mmc_sound());
    mmc_card.ext_csd[216] = 17;                                 /* it states 2^17 units of 10 us and needs nearly all of them
                                                                 * 10 us 단위로 2^17을 알리고 거의 전부 사용한다. */
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0);
    emmc_card_log_clear(&mmc_card);
    mmc_card.fault.busy_us = 1300000;
    CHECK(kw_pm_suspend() == KW_OK && mmc_logged("6:3220400 7:0 5:18000 B0"));
    mmc_card.fault.busy_us = 300;
    kw_drv_sleep(1500000u);
    CHECK(kw_pm_resume() == 0 && mmc_sound());
#endif
    CHECK(mmc_start('B') == KW_DEV_READY && kw_pm_suspend() == KW_OK && mmc_logged("7:0 5:18000 B0"));  /* it knows no more
         * 그 이상은 알지 못한다. */
    CHECK(kw_pm_resume() == 0 && mmc_sound());
}
#endif

#if KW_CFG_EMMC_RELIABLE
static void test_reliable(void)
{
    const struct kw_partition *data = kw_part_find(9), *b = kw_part_find(4);

    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_fill(mmc_buf, 3, 1);
    CHECK(kw_part_write(data, 1, mmc_buf, 1) == KW_OK && mmc_logged("23:80000001 25:1001 13:10000") && mmc_holds(USER, 0x1001, 1, 1));
    CHECK(kw_part_write(b, 0, mmc_buf, 1) == KW_OK);
    CHECK(mmc_logged("6:1B30200 13:10000 23:80000001 25:80 13:10000 6:2B30700 13:10000"));
    CHECK(kw_emmc_write(HOST, USER, 9, mmc_buf, 2) == KW_OK && mmc_logged("23:2 25:9 13:10000"));
    CHECK(kw_emmc_write_reliable(HOST, USER, 9, mmc_buf, 3) == KW_OK && mmc_logged("23:80000003 25:9 13:10000"));
    CHECK(mmc_start('B') == KW_DEV_READY);                      /* the part has no such writes / 이 부품에는 그런 쓰기가 없다. */
    CHECK(kw_emmc_write(HOST, USER, 9, mmc_buf, 1) == KW_OK && mmc_logged("24:1200 13:10000"));
    CHECK(kw_emmc_write_reliable(HOST, USER, 9, mmc_buf, 1) == KW_ENOTSUP && mmc_card.nlog == 0u && mmc_sound());
}
#endif

#if KW_CFG_EMMC_ERASE
/* What a device with protected blocks inside the range says behind an erase: they are as they were.
 * 지우기 범위에 보호된 블록이 있으면 장치는 해당 블록이 그대로라고 알린다. */
static void skip_protected(void *arg, struct emmc_card *c, uint8_t index, uint32_t cmd_arg)
{
    (void)arg; (void)cmd_arg;
    if (index == 13u && c->nlog > 1u && c->log[c->nlog - 2u].what == 38u)
        c->latched |= 0x8000u;
}

#if MMC_STAND_IN
/* The device hangs in the erase, not in the CMD6 before it.
 * 장치가 지우기 전에 보내는 CMD6이 아니라 지우기 도중에 멈춘다. */
static void stick(void *arg, struct emmc_card *c, uint8_t index, uint32_t cmd_arg)
{
    (void)arg; (void)cmd_arg;
    c->fault.stuck_prg = index == 38u;
}
#endif

static void test_erase(void)
{
    static const uint32_t no_modes[] = { 0u, 2u, 4u, 0x80000000u, 0x80000001u };
    uint32_t i;

    CHECK(mmc_start('A') == KW_DEV_READY && mmc_card.ext_csd[175] == 1u);
    mmc_put(USER, 100, 6, 1);
    CHECK(kw_emmc_erase(HOST, USER, 101, 4, KW_EMMC_ERASE_TRIM) == KW_OK && mmc_logged("35:65 36:68 38:1 13:10000"));
    mmc_fill(mmc_buf, 6, 1);
    memset(mmc_buf + 512, 0, 4u * 512u);                        /* its neighbours stay / 이웃 블록은 유지된다. */
    CHECK(kw_emmc_read(HOST, USER, 100, mmc_back, 6) == KW_OK && memcmp(mmc_back, mmc_buf, 6u * 512u) == 0 && mmc_sound());
    emmc_card_log_clear(&mmc_card);
    CHECK(kw_emmc_erase(HOST, USER, 0x20000, 1, KW_EMMC_ERASE_DISCARD) == KW_OK && mmc_logged("35:20000 36:20000 38:3 13:10000"));
    CHECK(kw_emmc_erase(HOST, USER, A_BLOCKS - 2049u, 2049, KW_EMMC_ERASE_TRIM) == KW_OK);
    CHECK(mmc_logged("35:1D1E7FF 36:1D1EBFE 38:1 13:10000 35:1D1EBFF 36:1D1EFFE 38:1 13:10000 35:1D1EFFF 36:1D1EFFF 38:1 13:10000"));

    mmc_put(BOOT2, 9, 2, 2);                                    /* the same blocks of the other areas stay
                                                                 * 다른 영역의 같은 블록들도 유지된다. */
    mmc_put(BOOT1, 9, 2, 3);
    mmc_put(USER, 9, 2, 4);
    CHECK(kw_emmc_erase(HOST, BOOT2, 9, 1, KW_EMMC_ERASE_TRIM) == KW_OK);
    CHECK(mmc_logged("6:1B30200 13:10000 35:9 36:9 38:1 13:10000 6:2B30700 13:10000") && mmc_sound());
    CHECK(kw_emmc_read(HOST, BOOT2, 9, mmc_back, 1) == KW_OK && mmc_back[0] == 0u && memcmp(mmc_back, mmc_back + 1, 511) == 0);
    CHECK(mmc_holds(BOOT1, 9, 2, 3) && mmc_holds(USER, 9, 2, 4) && mmc_sound());

    emmc_card_log_clear(&mmc_card);                             /* nothing of this reaches the device
                                                                 * 이 중 어느 것도 장치에 도달하지 않는다. */
    for (i = 0; i < sizeof no_modes / sizeof no_modes[0]; i++)
        CHECK(kw_emmc_erase(HOST, USER, 0, 1, no_modes[i]) == KW_EINVAL);
    CHECK(kw_emmc_erase(HOST, USER, 0xFFFFFFF0u, 0x20, KW_EMMC_ERASE_TRIM) == KW_EINVAL);
    CHECK(kw_emmc_erase(HOST, USER, A_BLOCKS - 1u, 2, KW_EMMC_ERASE_TRIM) == KW_EINVAL);
    CHECK(kw_emmc_erase(HOST, BOOT1, A_BOOT, 1, KW_EMMC_ERASE_TRIM) == KW_EINVAL);
    CHECK(kw_emmc_erase(HOST, 3, 0, 1, KW_EMMC_ERASE_TRIM) == KW_EINVAL);
    CHECK(kw_emmc_erase(HOST, BOOT1, A_BOOT, 0, KW_EMMC_ERASE_TRIM) == KW_OK);
    CHECK(kw_emmc_erase(NO_CARD, USER, 0, 1, KW_EMMC_ERASE_TRIM) == KW_ENODEV && mmc_card.nlog == 0u && mmc_sound());

    mmc_power_on('A');                                          /* a part without trim / trim이 없는 부품 */
    mmc_card.ext_csd[231] = 0;
    CHECK(mmc_probe() == 0);
    emmc_card_log_clear(&mmc_card);
    CHECK(kw_emmc_erase(HOST, USER, 0, 1, KW_EMMC_ERASE_TRIM) == KW_ENOTSUP && mmc_card.nlog == 0u);
    CHECK(kw_emmc_erase(HOST, BOOT1, 0, 1, KW_EMMC_ERASE_TRIM) == KW_ENOTSUP && mmc_card.nlog == 0u);
    CHECK(kw_emmc_erase(HOST, USER, 0, 1, KW_EMMC_ERASE_DISCARD) == KW_OK && mmc_sound());

    CHECK(mmc_start('B') == KW_DEV_READY);                      /* byte addresses, and no discard
                                                                 * 바이트 주소를 쓰며 discard가 없다. */
    mmc_put(USER, 0x1000, 3, 5);
    CHECK(kw_emmc_erase(HOST, USER, 0x1000, 1, KW_EMMC_ERASE_DISCARD) == KW_ENOTSUP && mmc_card.nlog == 0u);
    CHECK(kw_emmc_erase(HOST, USER, 0x1000, 2, KW_EMMC_ERASE_TRIM) == KW_OK && mmc_logged("35:200000 36:200200 38:1 13:10000"));
    mmc_fill(mmc_buf, 3, 5);
    CHECK(kw_emmc_read(HOST, USER, 0x1002, mmc_back, 1) == KW_OK && memcmp(mmc_back, mmc_buf + 1024, 512) == 0);
    CHECK(kw_emmc_erase(HOST, USER, B_BLOCKS - 1u, 1, KW_EMMC_ERASE_TRIM) == KW_OK && mmc_sound());
}

/* One disturbed command: an error, once, and a card that works on.
 * 명령 하나에서 오류가 생기면 한 번만 오류를 알리고 카드는 계속 동작한다. */
static void test_erase_errors(void)
{
    static const uint8_t commands[] = { 35, 36, 38, 13 };
    uint32_t i, k, area;

    for (i = 0; i < 4u; i++)
        for (k = 0; k < 2u; k++)
            for (area = 0; area < 2u; area++) {
                CHECK(mmc_start('A') == KW_DEV_READY);
                /* In a boot area the first CMD13 belongs to the CMD6 that selects it.
                 * 부팅 영역에서 첫 CMD13은 그 영역을 선택하는 CMD6에 속한다. */
                mmc_fault_on(commands[i], k == 0u ? FAULT_CRC : FAULT_SILENT, commands[i] == 13u && area != 0u, 1);
                CHECK(kw_emmc_erase(HOST, area, 40, 900, KW_EMMC_ERASE_TRIM) == (k == 0u ? KW_EIO : KW_ETIMEOUT) && mmc_sound());
                CHECK(mmc_card.commands[35] == 1u && mmc_card.commands[0] == 0u);
                CHECK(kw_emmc_erase(HOST, area, 40, 1, KW_EMMC_ERASE_TRIM) == KW_OK && mmc_sound());
            }

    CHECK(mmc_start('A') == KW_DEV_READY);                      /* protected as a whole, and in part / 전체 보호와 부분 보호 */
    mmc_card.cfg.boot_wp = 1;
    mmc_put(BOOT1, 9, 2, 3);
    CHECK(kw_emmc_erase(HOST, BOOT1, 9, 2, KW_EMMC_ERASE_TRIM) == KW_EPERM && mmc_holds(BOOT1, 9, 2, 3) && mmc_sound());
    CHECK(kw_emmc_erase(HOST, BOOT2, 9, 2, KW_EMMC_ERASE_TRIM) == KW_OK);
    mmc_card.hook = skip_protected;
    CHECK(kw_emmc_erase(HOST, USER, 0, 4096, KW_EMMC_ERASE_TRIM) == KW_EPERM && mmc_sound());
    emmc_card_log_clear(&mmc_card);

    CHECK(mmc_start('A') == KW_DEV_READY && kw_emmc_quiesce(HOST) == KW_OK);
    emmc_card_log_clear(&mmc_card);
    CHECK(kw_emmc_erase(HOST, USER, 0, 1, KW_EMMC_ERASE_TRIM) == KW_ENODEV && mmc_card.nlog == 0u);
}

/* The device states how long it takes.
 * 장치가 소요 시간을 알린다. */
static void test_erase_limit(void)
{
    uint64_t start;

    mmc_power_on('A');
    mmc_card.ext_csd[232] = 5;                                  /* TRIM_MULT: 1.5 s for a group, and a range touches two
                                                                 * TRIM_MULT는 그룹당 1.5 s이고 한 범위가 두 그룹에 걸친다. */
    CHECK(mmc_probe() == 0);
    mmc_card.fault.busy_us = 2900000;
    start = mmc_now_ms();
    CHECK(kw_emmc_erase(HOST, USER, 1000, 100, KW_EMMC_ERASE_TRIM) == KW_OK && mmc_now_ms() - start >= 2900u && mmc_sound());
#if MMC_STAND_IN
    mmc_card.fault.busy_us = 300;
    mmc_card.fault.stuck_prg = 1;
    CHECK(kw_emmc_erase(HOST, USER, 1000, 100, KW_EMMC_ERASE_TRIM) == KW_ETIMEOUT && H->card.state == KW_EMMC_ST_STALE);
    CHECK(kw_emmc_erase(HOST, USER, 1000, 100, KW_EMMC_ERASE_TRIM) == KW_OK && mmc_sound());
    mmc_card.hook = stick;                                      /* in a boot area the card comes back in the same call
                                                                 * 부팅 영역에서는 같은 호출 안에서 카드가 복귀한다. */
    CHECK(kw_emmc_erase(HOST, BOOT1, 0, 100, KW_EMMC_ERASE_TRIM) == KW_ETIMEOUT && mmc_sound());
#endif
}
#endif

MMC_SUITE_BEGIN(emmc_pm)
    KW_TEST(test_suspend)
    KW_TEST(test_give_up)
    KW_TEST(test_quiesce)
    KW_TEST(test_sync_all)
#if KW_CFG_EMMC_CACHE
    KW_TEST(test_cache)
    KW_TEST(test_cache_flush_error)
    KW_TEST(test_cache_flush_loss)
    KW_TEST(test_cache_behind_loss)
    KW_TEST(test_cache_and_reset)
#if MMC_STAND_IN
    KW_TEST(test_cache_stuck)
#endif
#endif
#if KW_CFG_EMMC_SLEEP
    KW_TEST(test_sleep)
#endif
#if KW_CFG_EMMC_RELIABLE
    KW_TEST(test_reliable)
#endif
#if KW_CFG_EMMC_ERASE
    KW_TEST(test_erase)
    KW_TEST(test_erase_errors)
    KW_TEST(test_erase_limit)
#endif
MMC_SUITE_END(emmc_pm)

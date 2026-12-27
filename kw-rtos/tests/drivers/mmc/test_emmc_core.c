/* eMMC subsystem: identification, modes, transfers in all three areas, what a caller may ask, partitions, several threads.
 * eMMC 서브시스템의 식별, 모드, 세 영역의 전송, 호출자가 요청할 수 있는 것, 파티션과 여러 스레드를 시험한다. */
#include <kw/storage.h>
#include "mmc_fixture.h"

/* What the options add behind the last mode switch, for a part of revision 6 or later without a cache, and for an older one.
 * 캐시 없는 리비전 6 이상 부품과 구형 부품에서 마지막 모드 전환 뒤 옵션에 따라 추가되는 것 */
#if KW_CFG_EMMC_ERASE
#define ON_ERASE " 6:3AF0100 13:10000"
#else
#define ON_ERASE ""
#endif
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
#define ON_NOTIFY " 6:3220100 13:10000"
#else
#define ON_NOTIFY ""
#endif

#define IDENTIFY "B400000/1/0 0:0 1:40FF8080 2:0 3:10000 9:10000 "

static uint8_t *const ext = mmc_card.ext_csd;

/* ---- attach ----
 * 연결 */
static void test_order(void)
{
    struct kw_emmc_info i;

    mmc_power_on('A');
    CHECK(mmc_probe() == 0 && kw_dev_is_ready(HOST) && kw_dev_state(NO_CARD) == KW_DEV_FAILED && kw_dev_error(NO_CARD) == KW_ENODEV);
    CHECK(mmc_logged(IDENTIFY "B26000000/1/0 7:10000 13:10000 8:0 6:3B90100 B26000000/1/1 13:10000 B52000000/1/1 6:3B70200 "
                     "B52000000/8/1 13:10000" ON_ERASE ON_NOTIFY " 8:0"));
    CHECK(kw_emmc_get_info(HOST, &i) == KW_OK && mmc_card.nlog == 0u);
    CHECK(i.sec_count == A_BLOCKS && i.boot_blocks == A_BOOT && i.clock_hz == mmc_hw_hz(52000000) && i.ext_csd_rev == 8u);
    CHECK(i.bus_width == 8u && i.timing == KW_MMC_TIMING_HS && (i.flags & KW_EMMC_F_SECTOR) && (i.flags & KW_EMMC_F_REL_WR));
    CHECK((i.flags & KW_EMMC_F_TRIM) && (i.flags & KW_EMMC_F_DISCARD) && !(i.flags & (KW_EMMC_F_RST_N | KW_EMMC_F_CACHE)));
    CHECK(i.cid[3] == mmc_card.cid[3] && i.cid[2] == mmc_card.cid[2] && i.cid[1] == mmc_card.cid[1] &&
          i.cid[0] == (mmc_card.cid[0] & 0xFFFFFF00u));

    mmc_power_on('B');
    CHECK(mmc_probe() == 0 && kw_dev_is_ready(HOST));
    CHECK(mmc_logged(IDENTIFY "B26000000/1/0 7:10000 13:10000 8:0 6:3B90100 B26000000/1/1 13:10000 6:3B70200 "
                     "B26000000/8/1 13:10000" ON_ERASE " 8:0"));
    CHECK(kw_emmc_get_info(HOST, &i) == KW_OK && i.sec_count == B_BLOCKS && i.boot_blocks == 0u && i.clock_hz == mmc_hw_hz(26000000));
    CHECK(!(i.flags & (KW_EMMC_F_SECTOR | KW_EMMC_F_REL_WR | KW_EMMC_F_DISCARD | KW_EMMC_F_NOTIFY)) && i.ext_csd_rev == 5u);
    mmc_put(USER, 0x1234, 1, 7);
    CHECK(kw_emmc_read(HOST, USER, 0x1234, mmc_back, 1) == KW_OK && mmc_same(mmc_back, 1, 7));
    CHECK(mmc_logged("17:246800 13:10000"));                    /* a byte address / 바이트 주소 */
    CHECK(kw_emmc_write(HOST, USER, B_BLOCKS - 2u, mmc_back, 2) == KW_OK && mmc_logged("23:2 25:3FFFFC00 13:10000"));
}

static void test_capacity(void)
{
    struct kw_emmc_info i;

    mmc_power_on('B');
    memset(&ext[212], 0, 4);                                    /* small parts may state their size in the CSD only
                                                                 * 작은 부품은 CSD에만 크기를 표시할 수 있다. */
    CHECK(mmc_probe() == 0 && kw_emmc_get_info(HOST, &i) == KW_OK && i.sec_count == B_BLOCKS);
    mmc_fill(mmc_buf, 1, 3);
    CHECK(kw_emmc_write(HOST, USER, B_BLOCKS - 1u, mmc_buf, 1) == KW_OK && mmc_holds(USER, B_BLOCKS - 1u, 1, 3));
    CHECK(kw_emmc_read(HOST, USER, B_BLOCKS - 1u, mmc_back, 1) == KW_OK && mmc_same(mmc_back, 1, 3));
    CHECK(kw_emmc_read(HOST, USER, B_BLOCKS, mmc_back, 1) == KW_EINVAL && mmc_sound());

    mmc_power_on('B');
    ext[215] = 1u;                        /* byte addresses would wrap before the last block
                                           * 바이트 주소가 마지막 블록 전에 넘쳐 돌아간다. */
    CHECK(mmc_probe() == 1 && kw_dev_error(HOST) == KW_ENOTSUP);
    mmc_power_on('A');
    memset(&ext[212], 0, 4);
    CHECK(mmc_probe() == 1 && kw_dev_error(HOST) == KW_ENOTSUP);
    mmc_power_on('A');
    mmc_card.csd[3] = (mmc_card.csd[3] & ~(15u << 26)) | 3u << 26;
    CHECK(mmc_probe() == 1 && kw_dev_error(HOST) == KW_ENOTSUP && mmc_card.commands[8] == 0u);
    mmc_power_on('A');                                          /* revision 2 has no boot areas, whatever stands there
                                                                 * 리비전 2에서는 그곳의 값과 관계없이 부팅 영역이 없다. */
    ext[192] = 2;
    CHECK(mmc_probe() == 0 && ext[226] != 0u && kw_emmc_get_info(HOST, &i) == KW_OK && i.boot_blocks == 0u && i.ext_csd_rev == 2u);
    CHECK(kw_emmc_read(HOST, BOOT1, 0, mmc_back, 1) == KW_EINVAL && mmc_sound());
    mmc_power_on('A');
    ext[61] = 1;
    CHECK(mmc_probe() == 1 && kw_dev_error(HOST) == KW_ENOTSUP && mmc_card.commands[0] == 1u && mmc_card.hz == 0u);
}

/* The device needs time after power-on, or never comes.
 * 장치가 전원을 켠 뒤 시간이 필요하거나 끝내 응답하지 않는다. */
static void test_supply(void)
{
    mmc_power_on('A');
    mmc_card.fault.cmd1_busy_polls = 5;
    CHECK(mmc_probe() == 0 && kw_dev_is_ready(HOST) && mmc_card.commands[1] == 6u && mmc_card.commands[0] == 1u);
    mmc_power_on('A');
    mmc_card.fault.silent_us = 30000;
    CHECK(mmc_probe() == 0 && kw_dev_is_ready(HOST) && mmc_card.commands[1] > 1u);
    mmc_power_on('A');
    mmc_card.fault.absent = 1;
    CHECK(mmc_probe() == 0 && kw_dev_state(HOST) == KW_DEV_FAILED && kw_dev_error(HOST) == KW_ENODEV && mmc_card.hz == 0u);
    CHECK(kw_emmc_read(HOST, USER, 0, mmc_back, 1) == KW_ENODEV && kw_emmc_get_info(HOST, (void *)mmc_back) == KW_ENODEV);
    mmc_power_on('A');
    mmc_hw_dead(1);
    CHECK(mmc_probe() == 1 && kw_dev_error(HOST) == KW_ETIMEOUT);       /* a fault of the controller is no missing device
         * 컨트롤러 고장을 장치 미장착으로 보면 안 된다. */
}

#if MMC_STAND_IN
/* Limits: never earlier than stated, and not later than one poll (10 ms in whole ticks) and four ticks more.
 * 시간 한도보다 일찍 끝나면 안 된다. 늦어도 폴링 한 번(10 ms를 틱 단위로 환산)과 4틱을 더한 시간 안에 끝나야 한다. */
#define CMD1_LATE   (10u + 2u * TICK_MS + 4u * TICK_MS)

static uint64_t probe_ms(int failures, int error)
{
    uint64_t start = mmc_now_ms();

    CHECK(mmc_probe() == failures && kw_dev_error(HOST) == error);
    return mmc_now_ms() - start;
}

static void test_supply_limits(void)
{
    uint64_t t, other;
    uint32_t tries = KW_CFG_EMMC_RETRIES + 1u, starts, silent, i;

    mmc_power_on('A');                                          /* the other host has nothing behind it: its share
                                                                 * 다른 호스트에는 장치가 없다. 그 호스트의 몫이다. */
    mmc_card.fault.absent = 1;
    t = probe_ms(0, KW_ENODEV);
    other = t / 2u;
    CHECK(other >= 50u && other <= 50u + CMD1_LATE);
    mmc_power_on('A');
    mmc_card.fault.cmd1_busy_polls = 0xFFFFFFFFu;
    t = probe_ms(1, KW_ETIMEOUT) - other;
    CHECK(t >= tries * 1000u && t <= tries * (1000u + CMD1_LATE + 6u * TICK_MS) && mmc_card.commands[0] == tries);
    mmc_power_on('A');
    mmc_card.fault.cmd1_busy_polls = 1000;                      /* 150 polls of 10 ms and more are too many, too
                                                                 * 10 ms 폴링을 150번 이상 하는 것도 너무 많다. */
    CHECK(probe_ms(1, KW_ETIMEOUT) >= 1000u);
    /* A device that comes within 50 ms has its second, also when the last look of the short limit was the one that found it.
     * 50 ms 안에 응답한 장치는 짧은 한도의 마지막 확인에서 발견되었어도 1초를 보장받는다. */
    for (starts = 0, silent = 30; silent <= 50u; silent++) {
        mmc_power_on('A');
        mmc_card.fault.silent_us = silent * 1000u;
        mmc_card.fault.cmd1_busy_polls = 3;
        CHECK(mmc_probe() == 0 && kw_dev_is_ready(HOST));
        for (i = 0; i < mmc_card.nlog; i++)
            starts += mmc_card.log[i].hz == mmc_hw_hz(400000) &&
                      (i != 0u ? mmc_card.log[i - 1u].hz : mmc_card.before.hz) != mmc_hw_hz(400000);
    }
    CHECK(starts == 21u);
}
#endif

/* ---- modes ----
 * 모드 */
static void board(uint32_t width, uint32_t hs, uint32_t f_max)
{
    H->caps = (uint8_t)((width >= 4u ? KW_MMC_CAP_4BIT : 0u) | (width == 8u ? KW_MMC_CAP_8BIT : 0u) | (hs ? KW_MMC_CAP_HS : 0u) |
                        KW_MMC_CAP_HW_RESET);
    H->f_max = f_max;
}

static void test_modes(void)
{
    static const struct { char part; uint8_t width, hs; uint32_t f_max, hz, timing, power; } t[] = {
        { 'A', 8, 1, 52000000, 52000000, 1, 0 }, { 'A', 4, 1, 52000000, 52000000, 1, 0 }, { 'A', 1, 1, 52000000, 52000000, 1, 0 },
        { 'A', 8, 0, 52000000, 26000000, 0, 0 }, { 'A', 1, 0, 52000000, 26000000, 0, 0 }, { 'A', 8, 1, 20000000, 20000000, 1, 0 },
        { 'A', 4, 0, 12000000, 12000000, 0, 0 }, { 'B', 8, 1, 52000000, 26000000, 1, 0 }, { 'B', 4, 1, 12000000, 12000000, 1, 0 },
        { 'C', 8, 1, 52000000, 52000000, 1, 1 }, { 'C', 4, 1, 52000000, 52000000, 1, 3 }, { 'C', 8, 1, 26000000, 26000000, 1, 2 },
        { 'C', 4, 0, 52000000, 26000000, 0, 2 }, { 'C', 1, 1, 52000000, 52000000, 1, 0 },
    };
    uint32_t i;

    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        struct kw_emmc_info n;
        uint32_t width = t[i].width, switches = t[i].timing + (t[i].power != 0u) + (width != 1u);

        CHECK(mmc_start(t[i].part) == KW_DEV_READY);
        board(width, t[i].hs, t[i].f_max);
        CHECK(mmc_reattach() == KW_DEV_READY && mmc_sound());
        CHECK(mmc_card.commands[8] == 2u);                      /* the size is read twice, on one line, too
                                                                 * 크기는 두 번 읽으며 한 선으로도 읽는다. */
        CHECK(kw_emmc_get_info(HOST, &n) == KW_OK && n.clock_hz == mmc_hw_hz(t[i].hz) && n.bus_width == width && n.timing == t[i].timing);
        CHECK(mmc_count(6, 0x03B90100u) == t[i].timing && mmc_count(6, 0x03B70000u | (width / 4u) << 8) == (width != 1u) &&
              mmc_count(6, 0x03BB0000u | t[i].power << 8) == (t[i].power != 0u));
        CHECK(mmc_card.commands[6] == switches + (KW_CFG_EMMC_ERASE != 0) +
                                      (KW_CFG_EMMC_POWER_OFF_NOTIFY != 0 && t[i].part != 'B') && ext[187] == t[i].power);
        mmc_fill(mmc_buf, 3, i);
        CHECK(kw_emmc_write(HOST, USER, 100, mmc_buf, 3) == KW_OK && kw_emmc_read(HOST, USER, 100, mmc_back, 3) == KW_OK &&
              mmc_same(mmc_back, 3, i) && mmc_sound());
    }
    CHECK(mmc_start('C') == KW_DEV_READY);                      /* the class comes before the width that needs it
                                                                 * 필요한 폭으로 바꾸기 전에 클래스를 설정한다. */
    CHECK(kw_emmc_restart(HOST) == KW_OK);
    CHECK(mmc_logged(IDENTIFY "B26000000/1/0 7:10000 13:10000 6:3B90100 B26000000/1/1 13:10000 B52000000/1/1 6:3BB0100 13:10000 6:3B70200 "
                     "B52000000/8/1 13:10000" ON_ERASE ON_NOTIFY));

    mmc_power_on('A');                                          /* CSD of 20 MHz / 20 MHz의 CSD */
    mmc_card.csd[3] = (mmc_card.csd[3] & ~0xFFu) | 0x2Au;
    CHECK(mmc_probe() == 0 && H->actual_hz == mmc_hw_hz(52000000));
    for (i = 0; i < mmc_card.nlog && mmc_card.log[i].what != 7u; i++)
        ;
    CHECK(i < mmc_card.nlog && mmc_card.log[i].hz == mmc_hw_hz(20000000));
}

/* A line that does not work on a board that names it: no silent way back to fewer lines.
 * 보드가 지정한 선이 동작하지 않아도 알림 없이 선 수를 줄이지 않는다. */
static void test_broken_line(void)
{
    mmc_power_on('A');
    mmc_card.fault.broken_line_mask = 0x10;
    CHECK(mmc_probe() == 1 && kw_dev_error(HOST) == KW_EIO && mmc_card.commands[0] == KW_CFG_EMMC_RETRIES + 1u && mmc_card.hz == 0u);
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_card.fault.broken_line_mask = 0x10;
    board(4, 1, 52000000);
    CHECK(mmc_reattach() == KW_DEV_READY && mmc_sound());
}

/* ---- transfers ----
 * 전송 */
static void test_ranges(void)
{
    static const uint16_t sizes[] = { 1, 2, 255, 256, 257, 1000 };
    uint32_t i, area, last, most;

    for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++)
        for (area = USER; area <= BOOT2; area++) {
            uint32_t n = sizes[i], commands;

            CHECK(mmc_start('A') == KW_DEV_READY);
            most = H->max_blocks;
            last = (area == USER ? A_BLOCKS : A_BOOT) - n;
            mmc_put(area, 0, n, i + 1u);
            mmc_fill(mmc_buf, n, i + 77u);
            CHECK(kw_emmc_write(HOST, area, last, mmc_buf, n) == KW_OK && mmc_holds(area, last, n, i + 77u));
            commands = mmc_card.commands[24] + mmc_card.commands[25];
            CHECK(commands == (n + most - 1u) / most && mmc_card.commands[12] == 0u);
            if (last >= n)
                CHECK(kw_emmc_read(HOST, area, 0, mmc_back, n) == KW_OK && mmc_same(mmc_back, n, i + 1u));
            CHECK(kw_emmc_read(HOST, area, last, mmc_back, n) == KW_OK && mmc_same(mmc_back, n, i + 77u));
            CHECK(mmc_card.commands[23] == mmc_card.commands[18] + mmc_card.commands[25] && mmc_card.commands[12] == 0u);
            CHECK(mmc_sound());
        }
    /* A 4 GiB buffer cannot exist on the target. Fail the first command if the driver tries it anyway.
     * 대상에는 4 GiB 버퍼가 존재할 수 없다. 그래도 드라이버가 시도하면 첫 명령을 실패시킨다. */
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_card.fault.absent = 1;
    CHECK(kw_emmc_read(HOST, USER, 0, mmc_back, 1u << 23) == KW_EINVAL && mmc_card.nlog == 0u);
    mmc_card.fault.absent = 0;
    /* A host that takes less at once, and buffers that are not aligned.
     * 한 번에 받는 양이 더 적은 호스트와 정렬되지 않은 버퍼 */
    CHECK(mmc_start('A') == KW_DEV_READY);
    H->max_blocks = 64;
    mmc_fill(mmc_buf + 1, 129, 5);
    CHECK(kw_emmc_write(HOST, USER, 0x100000, mmc_buf + 1, 129) == KW_OK);
    CHECK(mmc_logged("23:40 25:100000 13:10000 23:40 25:100040 13:10000 24:100080 13:10000"));
    memset(mmc_back, 0xEE, 129u * 512u + 8u);
    CHECK(kw_emmc_read(HOST, USER, 0x100000, mmc_back + 3, 129) == KW_OK && mmc_same(mmc_back + 3, 129, 5));
    CHECK(mmc_logged("23:40 18:100000 13:10000 23:40 18:100040 13:10000 17:100080 13:10000"));
    CHECK(mmc_back[2] == 0xEE && mmc_back[3u + 129u * 512u] == 0xEE && mmc_sound());
}

static void test_address_error(void)
{
    uint32_t i;

    CHECK(mmc_start('A') == KW_DEV_READY);
    for (i = 0; i < 4u; i++) {                                  /* the device refuses what EXT_CSD says it has
                                                                 * EXT_CSD에 있다고 표시한 것을 장치가 거부한다. */
        uint32_t n = 1u + (i & 1u) * 3u;

        CHECK(mmc_start('A') == KW_DEV_READY);                  /* the record of the guard is gone: a write is sent again
                                                                 * 보호 기록이 사라져 다시 쓰기를 보낸다. */
        mmc_card.fault.range_err_cmd = 0;
        if (i < 2u)
            CHECK(kw_emmc_read(HOST, USER, 5, mmc_back, n) == KW_EINVAL);
        else
            CHECK(kw_emmc_write(HOST, i & 1u ? BOOT1 : USER, 5, mmc_buf, n) == KW_EINVAL);
        CHECK(mmc_card.commands[17] + mmc_card.commands[18] + mmc_card.commands[24] + mmc_card.commands[25] == 1u &&
              mmc_card.commands[0] == 0u && mmc_card.commands[12] == 0u && mmc_sound());
        emmc_card_log_clear(&mmc_card);
    }
    CHECK(kw_emmc_read(HOST, USER, 5, mmc_back, 4) == KW_OK);
}

static void test_boot_areas(void)
{
    mmc_power_on('A');
    ext[179] = 0x48;                                            /* somebody has chosen a boot source
                                                                 * 누군가 부팅 소스를 선택했다. */
    CHECK(mmc_probe() == 0);
    emmc_card_log_clear(&mmc_card);
    mmc_put(USER, 16, 4, 1);
    mmc_fill(mmc_buf, 4, 2);
    CHECK(kw_emmc_write(HOST, BOOT1, 16, mmc_buf, 4) == KW_OK);
    CHECK(mmc_logged("6:1B30100 13:10000 23:4 25:10 13:10000 6:2B30700 13:10000"));
    mmc_fill(mmc_buf, 4, 3);
    CHECK(kw_emmc_write(HOST, BOOT2, 16, mmc_buf, 4) == KW_OK && ext[179] == 0x48u);
    emmc_card_log_clear(&mmc_card);
    CHECK(kw_emmc_read(HOST, BOOT2, 16, mmc_back, 4) == KW_OK && mmc_same(mmc_back, 4, 3));
    CHECK(mmc_logged("6:1B30200 13:10000 23:4 18:10 13:10000 6:2B30700 13:10000"));
    CHECK(kw_emmc_read(HOST, BOOT1, 16, mmc_back, 4) == KW_OK && mmc_same(mmc_back, 4, 2));
    CHECK(kw_emmc_read(HOST, USER, 16, mmc_back, 4) == KW_OK && mmc_same(mmc_back, 4, 1));
    CHECK(mmc_holds(USER, 16, 4, 1) && mmc_holds(BOOT1, 16, 4, 2) && mmc_holds(BOOT2, 16, 4, 3) && ext[179] == 0x48u);
}

/* ---- arguments and contexts ----
 * 인수와 실행 문맥 */
static void test_arguments(void)
{
    static const struct { uint32_t area, block, count; int r; } t[] = {
        { USER, A_BLOCKS, 1, KW_EINVAL }, { USER, A_BLOCKS - 1u, 2, KW_EINVAL }, { USER, A_BLOCKS, 0, KW_OK }, { USER, 0, 0, KW_OK },
        { USER, A_BLOCKS + 1u, 0, KW_EINVAL }, { USER, 0xFFFFFFF0u, 0x20, KW_EINVAL }, { USER, 1, 0xFFFFFFFFu, KW_EINVAL },
        { BOOT1, A_BOOT, 1, KW_EINVAL }, { BOOT2, A_BOOT - 1u, 2, KW_EINVAL }, { BOOT2, A_BOOT, 0, KW_OK }, { 3, 0, 1, KW_EINVAL },
        { 0xFFFFFFFFu, 0, 0, KW_EINVAL },
    };
    uint32_t i, key, status;

    CHECK(mmc_start('A') == KW_DEV_READY);
    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        CHECK(kw_emmc_read(HOST, t[i].area, t[i].block, mmc_back, t[i].count) == t[i].r);
        CHECK(kw_emmc_write(HOST, t[i].area, t[i].block, mmc_buf, t[i].count) == t[i].r);
#if KW_CFG_EMMC_RELIABLE
        CHECK(kw_emmc_write_reliable(HOST, t[i].area, t[i].block, mmc_buf, t[i].count) == t[i].r);
#endif
    }
    CHECK(kw_emmc_read(HOST, USER, 0, NULL, 1) == KW_EINVAL && kw_emmc_write(HOST, USER, 0, NULL, 1) == KW_EINVAL);
    CHECK(kw_emmc_get_info(HOST, NULL) == KW_EINVAL && kw_emmc_get_ext_csd(HOST, NULL) == KW_EINVAL);
    CHECK(kw_emmc_get_status(HOST, NULL) == KW_EINVAL);
    key = kw_irq_lock();                                        /* a caller that may not block / 블록될 수 없는 호출자 */
    CHECK(kw_emmc_read(HOST, USER, 0, mmc_back, 1) == KW_EISR && kw_emmc_write(HOST, USER, 0, mmc_buf, 1) == KW_EISR);
    CHECK(kw_emmc_sync(HOST) == KW_EISR && kw_emmc_quiesce(HOST) == KW_EISR && kw_emmc_restart(HOST) == KW_EISR);
    CHECK(life_start(HOST, kw_emmc_attach) == KW_EISR && kw_emmc_get_status(HOST, &status) == KW_EISR);
    kw_irq_unlock(key);
    CHECK(kw_emmc_read(NO_CARD, USER, 0, mmc_back, 1) == KW_ENODEV && kw_emmc_write(NO_CARD, USER, 0, mmc_buf, 1) == KW_ENODEV);
    CHECK(kw_emmc_sync(NO_CARD) == KW_ENODEV && kw_emmc_get_status(NO_CARD, &status) == KW_ENODEV);
    CHECK(mmc_card.nlog == 0u && mmc_sound());                  /* none of them has reached the device
                                                                 * 어느 것도 장치에 도달하지 않았다. */

    CHECK(mmc_start('B') == KW_DEV_READY);                      /* it has no boot areas, not even an empty range in one
                                                                 * 부팅 영역이 없으므로 그 안의 빈 범위조차 없다. */
    CHECK(kw_emmc_read(HOST, BOOT1, 0, mmc_back, 1) == KW_EINVAL && kw_emmc_read(HOST, BOOT2, 0, mmc_back, 0) == KW_EINVAL);
    CHECK(mmc_card.nlog == 0u);
}

static void test_facts(void)
{
    uint32_t status = 0, i;
    uint8_t want[512];

    CHECK(mmc_start('A') == KW_DEV_READY);
    memcpy(want, ext, sizeof want);
    want[183] = 0;                                              /* cannot be read back / 다시 읽을 수 없다. */
    for (i = 0; i < 2u; i++) {
        memset(mmc_back, 0xEE, 520);
        CHECK(kw_emmc_get_ext_csd(HOST, mmc_back + i) == KW_OK && memcmp(mmc_back + i, want, 512) == 0 && mmc_back[512u + i] == 0xEE);
    }
    CHECK(mmc_logged("8:0 13:10000 8:0 13:10000"));
    CHECK(kw_emmc_get_status(HOST, &status) == KW_OK && status == 0x900u && mmc_logged("13:10000") && kw_emmc_sync(HOST) == KW_OK);
    CHECK(mmc_card.nlog == 0u);                                 /* nothing to flush / 플러시할 것이 없다. */
    mmc_card.fault.rd_crc_block = 0;                            /* one disturbance each / 각각 한 번씩 오류를 일으킨다. */
    CHECK(kw_emmc_get_ext_csd(HOST, mmc_back) == KW_OK && memcmp(mmc_back, want, 512) == 0 && mmc_sound());
    mmc_fault_on(8, FAULT_CRC, 0, 1);                           /* the device sends its block to nobody
                                                                 * 장치가 블록을 보내지만 받는 곳이 없다. */
    CHECK(kw_emmc_get_ext_csd(HOST, mmc_back) == KW_OK && mmc_card.commands[12] == 1u && mmc_sound());
    mmc_fault_on(13, FAULT_SILENT, 0, 1);
    status = 0;
    CHECK(kw_emmc_get_status(HOST, &status) == KW_OK && (status & 0x1F00u) == 0x900u && mmc_sound());
    mmc_card.fault.absent = 1;
    CHECK(kw_emmc_get_status(HOST, &status) == KW_ETIMEOUT && H->card.state == KW_EMMC_ST_STALE);
    mmc_card.fault.absent = 0;
    CHECK(kw_emmc_get_status(HOST, &status) == KW_OK && mmc_sound());
    mmc_card.fault.absent = 1;
    CHECK(kw_emmc_get_ext_csd(HOST, mmc_back) == KW_ETIMEOUT && H->card.state == KW_EMMC_ST_STALE);
}

/* ---- the partition layer ----
 * 파티션 계층 */
static void test_partitions(void)
{
    const struct kw_partition *data = kw_part_find(9), *facts = kw_part_find(10), *a = kw_part_find(3), *b = kw_part_find(4);
    struct kw_storage_geometry g;

    CHECK(mmc_start('A') == KW_DEV_READY);
    CHECK(data == &kw_partitions[KW_PART_DATA] && facts == &kw_partitions[KW_PART_FACTS] && a != NULL && b != NULL);
    CHECK(kw_part_geometry(data, &g) == KW_OK && g.unit == 512u && g.count == 32u && g.erase_units == 0u && g.flags == 0u);
    CHECK(kw_part_geometry(facts, &g) == KW_OK && g.count == 8u && g.flags == KW_STORAGE_F_READ_ONLY);
    CHECK(kw_part_geometry(b, &g) == KW_OK && g.count == 0x380u);
    mmc_fill(mmc_buf, 32, 9);
    CHECK(kw_part_write(data, 0, mmc_buf, 32) == KW_OK && mmc_holds(USER, 0x1000, 32, 9));
    CHECK(kw_part_read(data, 0, mmc_back, 32) == KW_OK && mmc_same(mmc_back, 32, 9));
    mmc_fill(mmc_buf, 2, 10);
    CHECK(kw_part_write(a, 0x37E, mmc_buf, 2) == KW_OK && mmc_holds(BOOT1, 0x80u + 0x37Eu, 2, 10));
    mmc_fill(mmc_buf, 2, 11);
    CHECK(kw_part_write(b, 0, mmc_buf, 2) == KW_OK && mmc_holds(BOOT2, 0x80, 2, 11) && mmc_holds(USER, 0x1000, 32, 9));
    mmc_put(USER, 0x1020, 8, 12);
    emmc_card_log_clear(&mmc_card);
    CHECK(kw_part_read(facts, 0, mmc_back, 8) == KW_OK && mmc_same(mmc_back, 8, 12) && mmc_card.commands[18] == 1u);
    emmc_card_log_clear(&mmc_card);
    CHECK(kw_part_write(facts, 0, mmc_buf, 1) == KW_EPERM && kw_part_write(data, 31, mmc_buf, 2) == KW_EINVAL);
    CHECK(kw_part_read(data, 0xFFFFFFFFu, mmc_back, 2) == KW_EINVAL && kw_part_erase(data, 0, 32) == KW_OK);
    CHECK(kw_part_sync(data) == KW_OK && mmc_card.nlog == 0u);
}

/* ---- several threads ----
 * 여러 스레드 */
#if !MMC_STAND_IN
#include "kw_test_pool.h"

#define USERS   4u
#define ROUNDS  60u
static uint32_t wrong;

/* A user has blocks of its own in one of the areas.
 * 사용자는 영역 하나에 자신만의 블록들을 갖는다. */
static void user(void *arg)
{
    uint32_t me = (uint32_t)(uintptr_t)arg, area = me % 3u, base = 200u + me * 8u, i, bad = 0;
    uint8_t out[1024], in[1024];

    for (i = 0; i < ROUNDS; i++) {
        uint32_t n = 1u + i % 2u;

        mmc_fill(out, n, me * 1000u + i);
        bad += kw_emmc_write(HOST, area, base, out, n) != KW_OK;
        bad += kw_emmc_read(HOST, area, base, in, n) != KW_OK || memcmp(in, out, n * 512u) != 0;
    }
    (void)__atomic_add_fetch(&wrong, bad, __ATOMIC_SEQ_CST);
    (void)kw_sem_give(&done);
}

/* While a boot area is selected every command belongs to the call that has selected it: a transfer of another user would go to
 * the wrong area and its data would not come back. And no command comes between CMD23 and the transfer: the device counts.
 * 부팅 영역이 선택된 동안에는 선택한 호출의 명령만 보낸다. 다른 사용자의 전송이 끼면 잘못된 영역으로 가서 데이터를 돌려받지
 * 못한다. 장치가 개수를 세므로 CMD23과 전송 사이에도 다른 명령이 오면 안 된다. */
static void test_threads(void)
{
    uint32_t i;

    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_hw_between(kw_thread_yield);
    for (i = 0; i < USERS; i++)
        spawn("user", user, (void *)(uintptr_t)i, 12, KW_CORE(i % NCORES));
    wait_done((int)USERS);
    CHECK(wrong == 0u && mmc_sound());
}
#endif

MMC_SUITE_BEGIN(emmc_core)
    KW_TEST(test_order)
    KW_TEST(test_capacity)
    KW_TEST(test_supply)
#if MMC_STAND_IN
    KW_TEST(test_supply_limits)
#endif
    KW_TEST(test_modes)
    KW_TEST(test_broken_line)
    KW_TEST(test_ranges)
    KW_TEST(test_address_error)
    KW_TEST(test_boot_areas)
    KW_TEST(test_arguments)
    KW_TEST(test_facts)
    KW_TEST(test_partitions)
#if !MMC_STAND_IN
    KW_TEST(test_threads)
#endif
MMC_SUITE_END(emmc_core)

/* The door through which every command of the eMMC subsystem leaves, and the check in the host driver behind it
 * (drivers/mmc/mmc_owner.h): with every controller, and with a device of sector and one of byte addresses.
 *
 * The judges do not know the door. While a command has to be refused, whatever reaches the controller is a violation
 * (mmc_hw_quiet()), and the device model has a list of its own of what nobody may do to it. What is allowed stands here a second
 * time, written from the needs of the subsystem and not from the tables of mmc_core.c. On the one-thread stand-in.
 * 모든 컨트롤러에서 섹터 주소 방식과 바이트 주소 방식의 장치로 eMMC 서브시스템의 모든 명령이 통과하는 진입점과 그 뒤 호스트
 * 드라이버의 검사(drivers/mmc/mmc_owner.h)를 시험한다. 판정 코드는 진입점과 독립적이다. 거부해야 하는 명령의 경우 컨트롤러에
 * 무엇이든 도달하면 위반이다(mmc_hw_quiet()). 장치 모델에도 누구에게도 허용되지 않는 동작의 자체 목록이 있다. 허용 목록은
 * mmc_core.c의 표 대신 서브시스템의 요구를 바탕으로 여기서 별도로 작성했다. 단일 스레드 대역에서 실행한다. */
#include <kw/guard.h>
#include <kw/storage.h>
#include "kw_stub_kernel.h"
#include "kw_sweep.h"
#include "mmc_fixture.h"

KW_SWEEP_MAIN

#define RCA     0x00010000u
#define R1      KW_MMC_RSP_R1
#define RD      KW_MMC_DATA_READ
#define WR      KW_MMC_DATA_WRITE
#define OPS     ((const struct kw_mmc_ops *)HOST->api)

/* ---- helpers -----------------------------------------------------------------------------------------------------------
 * 보조 함수 */
static struct kw_mmc_req q;
static struct kw_mmc_req *request(uint32_t opcode, uint32_t arg, uint32_t flags, uint32_t blocks)
{
    q = (struct kw_mmc_req){ .arg = arg, .resp = { 0x55 }, .buf = flags & RD ? mmc_back : mmc_buf, .blocks = (uint16_t)blocks,
                             .timeout_ms = 1000, .opcode = (uint8_t)opcode, .flags = (uint8_t)flags };
    return &q;
}

/* A command through the door; with data from or to the buffers of the suites. Waits for the end of busy.
 * 테스트 모음의 버퍼에서 데이터를 주고받는 명령을 진입점으로 보낸다. 사용 중 상태가 끝나기를 기다린다. */
static int door(uint32_t opcode, uint32_t arg, uint32_t flags, uint32_t blocks)
{
    int r = kw_mmc_owner_request(HOST, request(opcode, arg, flags, blocks));
    uint32_t i;

    for (i = 0; r == KW_OK && i < 100000u && kw_mmc_owner_busy(HOST); i++)
        kw_drv_udelay(100u);
    return r;
}
static int select_area(uint32_t area)               /* as the subsystem does it, with its record
                                                     * 서브시스템과 마찬가지로 기록을 사용한다. */
{
    int r = door(6, area == 0u ? 0x02B30700u : 0x01B30000u | area << 8, KW_MMC_RSP_R1B, 0);

    H->card.area = (uint8_t)area;
    return r;
}
static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}

/* What has reached the controller or the device against the rules is counted for the controls (kw_sweep.h), and the test goes on.
 * 규칙을 어기고 컨트롤러나 장치에 도달한 것은 대조군용으로 센 뒤(kw_sweep.h) 테스트를 계속한다. */
static int clean(void)
{
    int ok = kw_sim_violations == 0u && mmc_card.violations == 0u;

    if (!ok) {
        if (kw_sweep_harm++ < 5u)
            printf("  got through: %s\n", kw_sim_last_violation());
        mmc_forgive();
    }
    return ok;
}

/* The device is in transfer state behind its attach, nobody has tripped, and the caller has the lock of the host.
 * 장치는 연결 뒤 전송 상태다. 보호 기능이 작동한 적이 없고 호출자가 호스트 잠금을 잡고 있다. */
static void start(char part)
{
    mmc_hw_quiet(0);
    if (H->lock.nest != 0u)
        kw_mmc_host_unlock(HOST);
    mmc_forgive();
    CHECK(mmc_start(part) == KW_DEV_READY && clean());
    CHECK(kw_mmc_host_lock(HOST) == KW_OK);
}
static void stop(void)
{
    mmc_hw_quiet(0);
    if (H->lock.nest != 0u)
        kw_mmc_host_unlock(HOST);
    (void)clean();
}

/* The call r = f was refused with `want`: nothing came to the controller, and the record says `site` (0: no trip).
 * r = f 호출이 `want`로 거부되었다. 컨트롤러에 아무것도 오지 않았고 기록에는 `site`가 있다. 0이면 보호 기능이 작동하지 않았다. */
static int refused_with(int r, int want, uint32_t site, uint32_t start_, uint32_t count, uint32_t before)
{
    const struct kw_guard_trip t = trip();
    int record = KW_CFG_STORAGE_GUARD < 2 ? 1 : site == 0u ? t.trips == 0u : t.trips == 1u && t.site == site && t.start == start_ && t.count == count;
    int silent = mmc_card.nlog == before;

    mmc_hw_quiet(0);
    if (r != want || !record || !silent)
        printf("  %d, not %d; trips %u, site %u, 0x%x, 0x%x; %s\n", r, want, t.trips, t.site, t.start, t.count, silent ? "silent" : "sent");
    return clean() && silent && r == want && record && q.err == KW_MMC_ERR_HOST && q.resp[0] == 0u;
}
/* This command is refused at the door: a trip, or `want` without one.
 * 진입점에서 이 명령을 거부한다. 보호 기능이 작동하거나 작동 없이 `want`를 반환한다. */
static int not_sent(int want, uint32_t opcode, uint32_t arg, uint32_t flags, uint32_t blocks)
{
    const uint32_t before = mmc_card.nlog;
    int r;

    mmc_guard_forget();
    mmc_hw_quiet(1);
    r = kw_mmc_owner_request(HOST, request(opcode, arg, flags, blocks));
    r = refused_with(r, want, want == KW_EGUARD ? KW_GUARD_SITE_MMC_CMD : 0u, opcode, arg, before);
    mmc_guard_forget();                             /* writes are allowed again / 쓰기가 다시 허용된다. */
    return r;
}
#define TRIPS(...) not_sent(KW_EGUARD, __VA_ARGS__)

/* ---- past the door ------------------------------------------------------------------------------------------------------
 * 진입점을 지난 뒤 */
enum { REQUEST, IOS, IOS_OFF, RESET, WAYS };
static int jump(uint32_t way)
{
    const struct kw_mmc_ios on = { .clock_hz = 400000, .bus_width = 1, .power = KW_MMC_POWER_ON }, off = { .bus_width = 1, .power = KW_MMC_POWER_OFF };

    switch (way) {
    case REQUEST: return OPS->request(HOST, request(24, 5, R1 | WR, 1));
    case IOS:     return OPS->set_ios(HOST, &on);
    case IOS_OFF: return OPS->set_ios(HOST, &off);
    default:      return OPS->hw_reset(HOST);
    }
}
static int jump_is_refused(uint32_t way)
{
    static const uint32_t what[WAYS] = { 24, 0x100, 0x100, 0x101 };
    const uint32_t before = mmc_card.nlog;
    int r;

    mmc_guard_forget();
    q.err = KW_MMC_ERR_HOST;                        /* only request() has it / request()에만 있다. */
    q.resp[0] = 0;
    mmc_hw_quiet(1);
    r = jump(way);
    return refused_with(r, KW_EGUARD, KW_GUARD_SITE_MMC_PASS, (uint32_t)(uintptr_t)HOST, what[way], before);
}

static void test_jump(void)
{
    uint32_t way, held;

    for (way = 0; way < WAYS; way++)
        for (held = 0; held < 2u; held++) {
            start('A');
            if (held == 0u)
                kw_mmc_host_unlock(HOST);
            CHECK(jump_is_refused(way) && H->lock.nest == held);
            CHECK(kw_guard_latched() == (KW_CFG_STORAGE_GUARD > 1 && KW_CFG_STORAGE_GUARD_LATCH));
            stop();
            CHECK(kw_emmc_read(HOST, USER, 5, mmc_back, 1) == KW_OK);          /* it works as before; writes wait for the reset
                 * 이전처럼 동작한다. 쓰기는 리셋까지 기다린다. */
            CHECK(kw_emmc_write(HOST, USER, 5, mmc_buf, 1) == (kw_guard_latched() ? KW_EGUARD : KW_OK) && clean());
        }
}

/* Behind every way out of the door it is closed again.
 * 어떤 경로로 진입점을 빠져나가든 다시 닫힌다. */
static void test_pass_ends(void)
{
    const struct kw_mmc_ios wide = { .clock_hz = 400000, .bus_width = 16, .power = KW_MMC_POWER_ON };
    const struct kw_mmc_ios slow = { .clock_hz = 26000000, .bus_width = 1, .power = KW_MMC_POWER_ON };
    uint32_t how, way;

    for (way = 0; way < WAYS; way++)
        for (how = 0; how < 7u; how++) {
            int r = 0;

            start('A');
            switch (how) {
            case 0:
                r = door(13, RCA, R1, 0) == KW_OK;
                break;
            case 1:                                 /* the device does not answer / 장치가 응답하지 않는다. */
                mmc_card.fault.silent_cmd = 0;
                r = door(13, RCA, R1, 0) == KW_ETIMEOUT;
                break;
            case 2:                                 /* the host refuses the request / 호스트가 요청을 거부한다. */
                r = door(23, 1000, R1, 0) == KW_OK && door(18, 0, R1 | RD, 1000) == KW_EINVAL;
                emmc_card_no_transfer(&mmc_card);
                break;
            case 3:                                 /* the door does / 진입점이 거부한다. */
                r = TRIPS(28, 0, KW_MMC_RSP_R1B, 0);
                break;
            case 4:
                r = kw_mmc_owner_set_ios(HOST, &slow) == KW_OK;
                break;
            case 5:
                r = kw_mmc_owner_set_ios(HOST, &wide) == KW_EINVAL;
                break;
            case 6:
                r = kw_mmc_owner_hw_reset(HOST) == KW_OK;
                break;
            }
            CHECK(r && jump_is_refused(way));
            stop();
        }
}

/* Somebody else in the middle of a command, before the host asks for the pass and behind that: another thread, a handler that has
 * interrupted the one that has the pass, or code that the operation itself calls in that thread, such as a clock driver or a hook: the
 * pass is used up when the host has asked for it.
 * 명령 도중 호스트가 허가를 확인하기 전후에 다른 코드가 개입한다. 다른 스레드, 허가받은 스레드를 중단한 핸들러, 같은
 * 스레드에서 연산이 직접 호출한 클록 드라이버나 훅 등이 해당한다. 호스트가 허가를 확인하면 허가는 소진된다. */
static struct { uint32_t isr, way, calls; kw_thread_t *who; int result; } guest;
static struct kw_mmc_req guest_req;
static void guest_comes(void)
{
    const struct kw_mmc_ios off = { .bus_width = 1, .power = KW_MMC_POWER_OFF };

    if (guest.calls++ != 0u)
        return;
    kw_stub_pretend(guest.who, guest.isr);
    guest_req = (struct kw_mmc_req){ .arg = 5, .buf = mmc_buf, .blocks = 1, .timeout_ms = 1000, .opcode = 24, .flags = R1 | WR };
    guest.result = guest.way == REQUEST ? OPS->request(HOST, &guest_req) : guest.way == RESET ? OPS->hw_reset(HOST) : OPS->set_ios(HOST, &off);
    kw_stub_pretend(NULL, 0u);
}
static void guest_at_access(void *arg) { (void)arg; guest_comes(); }
static void test_pass_is_personal(void)
{
    static kw_thread_t other;
    uint32_t way, k;

    for (way = 0; way < WAYS; way++)
        for (k = 0; k < 5u; k++) {
            const int early = k > 2u;               /* and that thread itself is the one that the pass is for
                                                     * 그 스레드 자체가 허가를 받은 대상이다. */

            start('A');
            mmc_put(USER, 9, 1, 3);
            memset(&guest, 0, sizeof guest);
            guest.way = way;
            guest.who = k % 3u == 0u ? &other : NULL;
            guest.isr = k % 3u == 1u;
            if (early) {
                if (!mmc_hw_entry(guest_comes))
                    break;
            } else {
                mmc_hw_between(guest_comes);        /* a host without registers; and the others: at an access behind the check
                                                     * 레지스터 없는 호스트와 나머지 호스트를 시험한다. 나머지는 검사 뒤
                                                     * 레지스터 접근 시점에 시험한다. */
                kw_sim_at_access(3u, guest_at_access, NULL);
            }
            CHECK(door(17, 9, R1 | RD, 1) == KW_OK && mmc_same(mmc_back, 1, 3));
            CHECK(guest.calls == 1u + (early && way == REQUEST) && guest.result == KW_EGUARD && (KW_CFG_STORAGE_GUARD < 2 || trip().site == KW_GUARD_SITE_MMC_PASS));
            CHECK(mmc_card.commands[24] == 0u && mmc_count(EMMC_EV_RST_N, 0) == 0u && mmc_card.hz != 0u);
            kw_sim_at_access(1u << 30, guest_at_access, NULL);
            stop();
        }
}

/* ---- the life cycle, past the driver core ------------------------------------------------------------------------------
 * 드라이버 코어를 거치지 않는 수명 주기 호출 */
/* The device has a block in its cache that was acknowledged, and obeys RST_n: a start that is not one would lose the block.
 * 장치 캐시에 이미 성공 응답을 보낸 블록이 있고 장치는 RST_n을 따른다. 실제 시작이 아닌데 시작 절차를 실행하면 이 블록을
 * 잃는다. */
static void start_with_cache(void)
{
    mmc_hw_quiet(0);
    if (H->lock.nest != 0u)
        kw_mmc_host_unlock(HOST);
    mmc_forgive();
    mmc_power_on('A');
    mmc_card.cfg.has_cache = mmc_card.cfg.rst_n_function = mmc_card.ext_csd[162] = mmc_card.ext_csd[249] = 1;
    CHECK(mmc_probe() == 0 && kw_dev_is_ready(HOST) && clean());
    mmc_fill(mmc_buf, 2, 77);
    CHECK(kw_emmc_write(HOST, USER, 5, mmc_buf, 2) == KW_OK);
}
enum { PROBE, RESUME, SUSPEND, REMOVE, ATTACH, DETACH, PARK, COPY, LIVES };
static int life(uint32_t way)
{
    struct kw_devstate starting = { .state = KW_DEV_STARTING };
    struct kw_device copy = *HOST;

    copy.state = &starting;
    switch (way) {
    case PROBE:   return HOST->drv->probe(HOST);
    case RESUME:  return HOST->drv->resume(HOST);
    case SUSPEND: return HOST->drv->suspend(HOST);
    case REMOVE:  HOST->drv->remove(HOST); return KW_EGUARD;
    case ATTACH:  return kw_emmc_attach(HOST);
    case DETACH:  return kw_emmc_detach(HOST, 0);
    case PARK:    return kw_emmc_detach(HOST, 1);
    default:      return copy.drv->probe(&copy);    /* its registers are those of HOST, and its state is what somebody has written
                                                     * 레지스터는 HOST의 것이며 상태는 누군가 써 둔 값이다. */
    }
}
static void test_life(void)
{
    static const uint32_t what[LIVES] = { 0x102, 0x102, 0x103, 0x103, 0x102, 0x103, 0x103, 0x102 };
    static const uint8_t states[] = { KW_DEV_READY, KW_DEV_UNBOUND, KW_DEV_SUSPENDED, KW_DEV_FAILED, KW_DEV_STOPPING };
    uint32_t way, k;

    for (way = 0; way < LIVES; way++)
        for (k = 0; k < sizeof states; k++) {
            const int stops = way == SUSPEND || way == REMOVE || way == DETACH || way == PARK;
            uint32_t before;
            int r;

            if (states[k] == KW_DEV_STOPPING && stops)
                continue;                           /* that is what the driver core does / 드라이버 코어가 하는 일과 같다. */
            start_with_cache();
            before = mmc_card.nlog;
            HOST->state->state = states[k];
            q.err = KW_MMC_ERR_HOST;
            q.resp[0] = 0;
            mmc_hw_quiet(1);
            r = life(way);
            CHECK(refused_with(r, KW_EGUARD, KW_GUARD_SITE_MMC_PASS, trip().start, what[way], before));
            CHECK(KW_CFG_STORAGE_GUARD < 2 || (trip().start == (uint32_t)(uintptr_t)HOST) == (way != COPY));
            HOST->state->state = KW_DEV_READY;
            /* It works as before, nobody has the lock, and what was acknowledged is still to be had.
             * 이전처럼 동작하고 아무도 잠금을 잡고 있지 않으며 성공 응답을 받은 내용은 여전히 읽을 수 있다. */
            CHECK(H->lock.nest == 0u && kw_emmc_read(HOST, USER, 5, mmc_back, 2) == KW_OK && mmc_same(mmc_back, 2, 77));
            CHECK(kw_emmc_sync(HOST) == KW_OK);
            emmc_card_power_cycle(&mmc_card, mmc_card.now);
            CHECK(mmc_holds(USER, 5, 2, 77));
            mmc_forgive();
            HOST->state->state = KW_DEV_FAILED;     /* the device has lost its power: a driver core would take the host out of use
                                                     * 장치 전원이 끊겼다. 드라이버 코어라면 호스트를 사용하지 못하게 할
                                                     * 것이다. */
        }
    /* The driver core does all of it.
     * 드라이버 코어가 모두 처리한다. */
    start_with_cache();
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && trip().trips == 0u);
    CHECK(kw_emmc_read(HOST, USER, 5, mmc_back, 2) == KW_OK && mmc_same(mmc_back, 2, 77) && clean());
}

/* ---- who may send -------------------------------------------------------------------------------------------------------
 * 명령을 보낼 수 있는 호출자 */
static void test_owner(void)
{
    static kw_thread_t other;
    const struct kw_mmc_ios off = { .bus_width = 1, .power = KW_MMC_POWER_OFF };
    uint32_t k;

    for (k = 0; k < 3u; k++) {
        uint32_t before;

        start('A');
        CHECK(door(23, 4, R1, 0) == KW_OK);
        if (k == 0u)
            kw_mmc_host_unlock(HOST);
        else if (k == 1u)
            kw_stub_pretend(&other, 0u);            /* a thread, and the lock belongs to another one
                                                     * 스레드에서 호출하지만 다른 스레드가 잠금을 잡고 있다. */
        else
            kw_stub_pretend(NULL, 1u);              /* a handler, and the lock belongs to the thread that it has interrupted
                                                     * 핸들러에서 호출하며 이 핸들러가 중단한 스레드가 잠금을 잡고 있다. */
        CHECK(not_sent(KW_EPERM, 13, RCA, R1, 0));
        CHECK(not_sent(KW_EPERM, 24, 5, R1 | WR, 1));
        before = mmc_card.nlog;
        mmc_hw_quiet(1);
        CHECK(refused_with(kw_mmc_owner_set_ios(HOST, &off), KW_EPERM, 0, 0, 0, before));
        mmc_hw_quiet(1);
        CHECK(refused_with(kw_mmc_owner_hw_reset(HOST), KW_EPERM, 0, 0, 0, before));
        kw_stub_pretend(NULL, 0u);
        if (k != 0u)                                /* and the sequence of the owner goes on
                                                     * 소유자의 명령 열은 계속 진행된다. */
            CHECK(door(25, 5, R1 | WR, 4) == KW_OK && clean());
        stop();
    }
}

/* ---- which commands -----------------------------------------------------------------------------------------------------
 * 허용되는 명령 */
/* Opcode, data flags, an argument that is good. In this order they are the commands that need others in front of them.
 * opcode, 데이터 플래그, 유효한 인수다. 앞에 다른 명령이 필요한 명령들은 이 순서로 둔다. */
static const struct { uint8_t opcode, data; uint32_t arg; } sent[] = {
    { 0, 0, 0 }, { 1, 0, 0x40FF8080u }, { 2, 0, 0 }, { 3, 0, RCA }, { 6, 0, 0x03B70200u }, { 7, 0, RCA }, { 8, RD, 0 }, { 9, 0, RCA },
    { 12, 0, 0 }, { 13, 0, RCA }, { 17, RD, 100 }, { 18, RD, 100 }, { 23, 0, 4 }, { 24, WR, 100 }, { 25, WR, 100 },
#if KW_CFG_EMMC_SLEEP
    { 5, 0, RCA | 0x8000u },
#endif
#if KW_CFG_EMMC_ERASE
    { 35, 0, 100 }, { 36, 0, 100 }, { 38, 0, 1 },
#endif
};
static uint32_t good_arg(uint32_t opcode, uint32_t data, int *good)
{
    uint32_t i;

    *good = 0;
    for (i = 0; i < sizeof sent / sizeof sent[0]; i++)
        if (sent[i].opcode == opcode) {
            *good = sent[i].data == data;
            return sent[i].arg;
        }
    return opcode == 35u || opcode == 36u ? 100u : opcode == 38u ? 1u : RCA;
}
/* What has to go in front of a command, so that nothing but the command itself can be the reason of a refusal.
 * 명령 자체만 거부 사유가 될 수 있도록 그전에 보내야 하는 것 */
static void prelude(uint32_t opcode)
{
    if (opcode == 18u || opcode == 25u)
        CHECK(door(23, 4, R1, 0) == KW_OK);
#if KW_CFG_EMMC_ERASE
    if (opcode == 36u || opcode == 38u)
        CHECK(door(35, 100, R1, 0) == KW_OK);
    if (opcode == 38u)
        CHECK(door(36, 100, R1, 0) == KW_OK);
#endif
}

static void test_opcodes(void)
{
    static const uint8_t flags[4] = { 0, RD, WR, RD | WR };
    uint32_t opcode, k, passed = 0;

    for (opcode = 0; opcode < 256u; opcode++)
        for (k = 0; k < 4u; k++) {
            int good;
            const uint32_t arg = good_arg(opcode, flags[k], &good);

            if (opcode > 63u && (opcode & 63u) > 25u)
                continue;                           /* no opcode at all: a few of them / opcode로 쓰이지 않는 값 몇 개 */
            start('A');
            prelude(opcode);
            if (!good) {
                CHECK(TRIPS(opcode, arg, R1 | flags[k], flags[k] == 0u ? 0u : opcode == 18u || opcode == 25u ? 4u : 1u));
                emmc_card_no_transfer(&mmc_card);
            } else {
                const uint32_t before = mmc_card.nlog;
                /* The answer of a device in transfer state does not matter: CMD1 has none there.
                 * 전송 상태에서 장치가 어떻게 응답하는지는 중요하지 않다. 이 상태에서 CMD1에는 응답이 없다. */
                const int r = kw_mmc_owner_request(HOST, request(opcode, arg, (opcode == 2u || opcode == 9u ? KW_MMC_RSP_R2 : R1) | flags[k],
                                                                 opcode == 18u || opcode == 25u ? 4u : 1u));

                CHECK(r != KW_EGUARD && r != KW_EPERM && mmc_card.nlog == before + 1u && mmc_card.log[before].what == opcode);
                CHECK(mmc_card.log[before].arg == arg && trip().trips == 0u);
                passed++;
            }
            CHECK(clean());
            stop();
        }
    CHECK(passed == sizeof sent / sizeof sent[0]);
}

/* The number of blocks in a data phase of a single block, and none without a data phase.
 * 단일 블록 데이터 단계의 블록 수를 확인한다. 데이터 단계가 없으면 블록도 없다. */
static void test_blocks(void)
{
    start('A');
    CHECK(TRIPS(17, 5, R1 | RD, 2) && TRIPS(17, 5, R1 | RD, 0) && TRIPS(24, 5, R1 | WR, 2) && TRIPS(8, 0, R1 | RD, 2));
    CHECK(TRIPS(18, 5, R1 | RD, 2) && TRIPS(25, 5, R1 | WR, 2));               /* no open-ended transfer: CMD23 is missing
         * CMD23이 빠져 있다. 종료 조건 없는 전송은 허용하지 않는다. */
    CHECK(TRIPS(18, 5, R1 | RD, 0) && TRIPS(25, 5, R1 | WR, 0));
    CHECK(door(23, 4, R1, 0) == KW_OK && TRIPS(25, 5, R1 | WR, 5) && door(23, 4, R1, 0) == KW_OK && TRIPS(25, 5, R1 | WR, 3));
    CHECK(TRIPS(25, 5, R1 | WR, 4));                                           /* what was refused has given up the count
         * 거부된 명령으로 블록 수가 무효가 되었다. */
    CHECK(door(23, 4, R1, 0) == KW_OK);
    emmc_card_no_transfer(&mmc_card);
    CHECK(TRIPS(24, 5, R1 | WR, 1) && door(23, 4, R1, 0) == KW_OK);
    CHECK(door(25, 5, R1 | WR, 4) == KW_OK && TRIPS(25, 9, R1 | WR, 4));       /* a count holds once
         * 블록 수는 한 번만 유효하다. */
    CHECK(door(23, 4, R1, 0) == KW_OK);
    emmc_card_no_transfer(&mmc_card);
    CHECK(door(13, RCA, R1, 0) == KW_OK && TRIPS(25, 5, R1 | WR, 4));          /* and only for the next command
         * 바로 다음 명령에만 적용된다. */
    mmc_card.fault.silent_cmd = 0;
    CHECK(door(23, 4, R1, 0) == KW_ETIMEOUT && TRIPS(25, 5, R1 | WR, 4) && clean());
    stop();
}

/* ---- arguments ----------------------------------------------------------------------------------------------------------
 * 인수 */
/* Every CMD6 that the subsystem has a use for, as it stands on the wire. 0x03BB0100 to 0x03BB0F00 are in the test.
 * 서브시스템이 쓰는 모든 CMD6을 실제 전송 형태로 시험한다. 0x03BB0100~0x03BB0F00도 테스트에 포함된다. */
static const uint32_t switches[] = {
#if KW_CFG_EMMC_CACHE
    0x03200100u, 0x03210100u,                       /* flush, cache on / 플러시, 캐시 켜기 */
#endif
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
    0x03220100u, 0x03220200u, 0x03220400u,          /* powered on, off short, sleep / 전원 켜짐, 짧은 전원 끄기, 절전 */
#endif
#if KW_CFG_EMMC_BOOT_WP
    0x01AD0100u,                                    /* the boot areas protected until power-off
                                                     * 전원을 끌 때까지 부팅 영역을 보호한다. */
#endif
#if KW_CFG_EMMC_ERASE
    0x03AF0100u,                                    /* large erase groups / 큰 지우기 그룹 */
#endif
    0x01B30100u, 0x01B30200u, 0x02B30700u,          /* boot area 1, 2, user area / 부팅 영역 1, 2와 사용자 영역 */
    0x03B70100u, 0x03B70200u, 0x03B90100u,          /* 4 lines, 8 lines, high speed / 선 4개, 선 8개, 고속 모드 */
};
static int is_switch(uint32_t arg)
{
    uint32_t i;

    for (i = 0; i < sizeof switches / sizeof switches[0]; i++)
        if (switches[i] == arg)
            return 1;
    return (arg & 0xFFFF00FFu) == 0x03BB0000u && (arg >> 8 & 0xFFu) - 1u < 15u;
}

/* The whole of CMD6. A mistake is counted, not printed 200,000 times.
 * CMD6 전체를 검사한다. 오류는 200,000번 출력하지 않고 횟수를 센다. */
static void test_switch(void)
{
    uint32_t i, bit, bad = 0, passed = 0, seen;

    start('A');
    mmc_hw_quiet(1);
    seen = mmc_card.nlog;
    for (i = 0; i < 1u << 18; i++) {
        const uint32_t arg = i << 8;

        if (is_switch(arg)) {
            passed++;
            continue;
        }
        bad += kw_mmc_owner_request(HOST, request(6, arg, KW_MMC_RSP_R1B, 0)) != KW_EGUARD;
    }
    for (i = 0; i < 1u << 18; i++)                  /* the good ones with one of the bits that have to be 0
                                                     * 정상 값에 0이어야 하는 비트 하나를 켠 경우 */
        for (bit = 0; is_switch(i << 8) && bit < 14u; bit++)
            bad += kw_mmc_owner_request(HOST, request(6, i << 8 | 1u << (bit < 8u ? bit : bit + 18u), KW_MMC_RSP_R1B, 0)) != KW_EGUARD;
    CHECK(bad == 0u && mmc_card.nlog == seen && clean());
    CHECK(passed == sizeof switches / sizeof switches[0] + 15u);
    for (i = 0; i < 1u << 18; i++)
        if (is_switch(i << 8)) {
            start('A');
            seen = mmc_card.nlog;
            CHECK(kw_mmc_owner_request(HOST, request(6, i << 8, KW_MMC_RSP_R1B, 0)) == KW_OK && mmc_card.nlog == seen + 1u && trip().trips == 0u);
            CHECK(clean());
        }
    /* Two selections add up to the RPMB.
     * 두 선택값이 합쳐지면 RPMB가 된다. */
    start('A');
    CHECK(select_area(BOOT1) == KW_OK && TRIPS(6, 0x01B30200u, KW_MMC_RSP_R1B, 0) && TRIPS(6, 0x01B30100u, KW_MMC_RSP_R1B, 0));
    CHECK(select_area(USER) == KW_OK && select_area(BOOT2) == KW_OK && TRIPS(6, 0x01B30100u, KW_MMC_RSP_R1B, 0));
    CHECK(select_area(USER) == KW_OK && clean());
    stop();
}

static void test_arguments(void)
{
    struct kw_sweep_set set;
    uint32_t i, k, n;

    kw_sweep_edges(&set, 0xFFFFu, 8);
    for (i = 0; i < 32u; i++)
        kw_sweep_add(&set, 1ull << i);
    for (i = 0; i < set.n; i++) {
        const uint32_t arg = set.v[i];

        start('A');
        CHECK(arg == 0u || TRIPS(0, arg, KW_MMC_RSP_NONE, 0));                 /* 0xF0F0F0F0 and 0xFFFFFFFA: pre-idle, boot
             * 0xF0F0F0F0과 0xFFFFFFFA는 각각 유휴 진입 전 상태와 부팅이다. */
        n = arg & 0xFFFFu;
        if (n != 0u && (arg >> 16 == 0u || (arg >> 16 == 0x8000u && KW_CFG_EMMC_RELIABLE)))
            CHECK(kw_mmc_owner_request(HOST, request(23, arg, R1, 0)) == KW_OK && trip().trips == 0u);
        else
            CHECK(TRIPS(23, arg, R1, 0));
        CHECK(clean());
#if KW_CFG_EMMC_ERASE
        start('A');
        prelude(38);
        if (arg != 1u && arg != 3u)
            CHECK(TRIPS(38, arg, KW_MMC_RSP_R1B, 0));                          /* 0: whole groups; bit 31: secure; 0x8000: the second step
                 * 0은 그룹 전체, 비트 31은 보안 작업, 0x8000은 두 번째 단계다. */
        else
            CHECK(door(38, arg, KW_MMC_RSP_R1B, 0) == KW_OK && trip().trips == 0u);
        CHECK(clean());
#endif
    }
    start('A');
    for (k = 0; k < 2u; k++)
        CHECK(TRIPS(0, k == 0u ? 0xF0F0F0F0u : 0xFFFFFFFAu, KW_MMC_RSP_NONE, 0));
    stop();
}

/* ---- where to -----------------------------------------------------------------------------------------------------------
 * 전송할 위치 */
#if KW_CFG_EMMC_ERASE
#define ENDS_TRIP(arg) (TRIPS(35, (arg), R1, 0) && door(35, 0, R1, 0) == KW_OK && TRIPS(36, (arg), R1, 0))
#else
#define ENDS_TRIP(arg) 1
#endif

/* Behind the end of each area, also where the address wraps around.
 * 각 영역의 끝을 넘은 경우와 주소가 넘쳐 돌아간 경우 */
static void test_limits(void)
{
    static const uint32_t ends[3] = { A_BLOCKS, A_BOOT, A_BOOT };
    uint32_t area, i;

    for (area = USER; area <= BOOT2; area++) {
        const uint32_t end = ends[area], bad[] = { end, end + 1u, end * 2u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu };

        start('A');
        if (area != USER)
            CHECK(select_area(area) == KW_OK);
        CHECK(door(24, end - 1u, R1 | WR, 1) == KW_OK && door(23, 4, R1, 0) == KW_OK && door(25, end - 4u, R1 | WR, 4) == KW_OK);
        CHECK(clean() && trip().trips == 0u);
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            CHECK(TRIPS(24, bad[i], R1 | WR, 1) && TRIPS(17, bad[i], R1 | RD, 1) && ENDS_TRIP(bad[i]));
            CHECK(door(23, 4, R1, 0) == KW_OK && TRIPS(25, bad[i], R1 | WR, 4) && clean());
        }
        CHECK(door(23, 4, R1, 0) == KW_OK && TRIPS(25, end - 3u, R1 | WR, 4) && door(23, 4, R1, 0) == KW_OK && TRIPS(25, end - 1u, R1 | WR, 4));
        H->card.sec_count = H->card.boot_blocks = 0xFFFFFFFFu;                 /* the plain copies do not count
             * 일반 복사본은 고려하지 않는다. */
        CHECK(TRIPS(24, end, R1 | WR, 1));
        (area == USER ? &H->card.top_user : &H->card.top_boot)->v += 1u;       /* a seal that is broken: no limit is known
             * 봉인이 깨져 한도를 알 수 없다. */
        CHECK(KW_CFG_STORAGE_GUARD < 2 || (TRIPS(24, end, R1 | WR, 1) && TRIPS(24, 5, R1 | WR, 1) && TRIPS(17, 5, R1 | RD, 1)));
        CHECK(clean());
    }
    stop();
}

/* Byte addresses: only multiples of 512, and the last block of 2^32 bytes at most.
 * 바이트 주소는 512의 배수여야 하며 최대 2^32바이트의 마지막 블록까지만 허용한다. */
static void test_bytes(void)
{
    uint32_t i;

    start('B');
    CHECK(door(24, 5u * 512u, R1 | WR, 1) == KW_OK && door(17, 5u * 512u, R1 | RD, 1) == KW_OK && door(24, (B_BLOCKS - 1u) * 512u, R1 | WR, 1) == KW_OK);
    for (i = 1; i < 512u; i = 2u * i + 1u)
        CHECK(TRIPS(24, 5u * 512u + i, R1 | WR, 1) && TRIPS(17, 5u * 512u + i, R1 | RD, 1) && ENDS_TRIP(5u * 512u + i));
    CHECK(TRIPS(24, B_BLOCKS * 512u, R1 | WR, 1) && TRIPS(24, 0xFFFFFE00u, R1 | WR, 1) && TRIPS(24, 5, R1 | WR, 1));
    CHECK(select_area(BOOT1) != KW_OK || TRIPS(24, 0, R1 | WR, 1));            /* the part has no boot areas
         * 이 부품에는 부팅 영역이 없다. */
    (void)clean();
    stop();
}

#if KW_CFG_EMMC_ERASE
static void test_erase_order(void)
{
    start('A');
    mmc_put(USER, 1000, 8, 3);
    CHECK(TRIPS(36, 1000, R1, 0) && TRIPS(38, 1, KW_MMC_RSP_R1B, 0));
    CHECK(door(35, 1000, R1, 0) == KW_OK && TRIPS(38, 1, KW_MMC_RSP_R1B, 0));
    CHECK(TRIPS(36, 999, R1, 0) && TRIPS(36, 0, R1, 0));                       /* the end lies before the start
         * 끝이 시작보다 앞에 있다. */
    CHECK(door(35, 1000, R1, 0) == KW_OK && door(17, 5, R1 | RD, 1) == KW_OK && TRIPS(36, 1003, R1, 0));
    CHECK(door(13, RCA, R1, 0) == KW_OK && clean());                           /* drops what the device has latched
         * 장치가 래치한 값을 버린다. */
    mmc_guard_forget();
    CHECK(door(35, 1000, R1, 0) == KW_OK && door(13, RCA, R1, 0) == KW_OK && door(36, 1003, R1, 0) == KW_OK &&
          door(13, RCA, R1, 0) == KW_OK && mmc_holds(USER, 1000, 1, 3) && door(38, 1, KW_MMC_RSP_R1B, 0) == KW_OK);
    CHECK(!mmc_holds(USER, 1003, 1, 6) && mmc_card.commands[38] == 1u && trip().trips == 0u);
    CHECK(TRIPS(38, 1, KW_MMC_RSP_R1B, 0));                                    /* once / 한 번 */
    mmc_card.fault.silent_cmd = 1;
    mmc_guard_forget();
    CHECK(door(35, 1000, R1, 0) == KW_OK && door(36, 1003, R1, 0) == KW_ETIMEOUT && TRIPS(38, 1, KW_MMC_RSP_R1B, 0) && clean());
    stop();
}
#endif

/* The area: what the device has confirmed, and what has gone out. One of the two alone does not open anything.
 * 영역은 장치가 확인한 값과 실제 전송한 값으로 검사한다. 한쪽만으로는 아무것도 열 수 없다. */
static void test_area(void)
{
    const struct kw_mmc_ios off = { .bus_width = 1, .power = KW_MMC_POWER_OFF };
    uint32_t k;

    /* Boot area 1 is selected and the record of the subsystem says that it is not.
     * 부팅 영역 1을 선택했지만 서브시스템의 기록은 다르다. */
    start('A');
    CHECK(select_area(BOOT1) == KW_OK);
    H->card.area = USER;
    emmc_card_forbid(&mmc_card, BOOT1, 0, A_BOOT);
    kw_mmc_host_unlock(HOST);
    CHECK(kw_emmc_write(HOST, USER, 5, mmc_buf, 1) == KW_EGUARD && (KW_CFG_STORAGE_GUARD < 2 || trip().site == KW_GUARD_SITE_MMC_CMD));
    CHECK(mmc_card.commands[24] == 0u && clean());
    mmc_guard_forget();
    CHECK(kw_emmc_write(HOST, USER, 5, mmc_buf, 3) == KW_EGUARD && mmc_card.commands[25] == 0u && clean());
    mmc_guard_forget();
    CHECK(kw_emmc_read(HOST, USER, 5, mmc_back, 1) == KW_EGUARD && clean());

    /* The reverse, and a value that is no area.
     * 반대 경우와 어떤 영역에도 해당하지 않는 값 */
    for (k = 1; k < 256u; k += k < 4u ? 1u : 63u) {
        start('A');
        emmc_card_forbid(&mmc_card, USER, 0, A_BOOT);
        H->card.area = (uint8_t)k;
        CHECK(TRIPS(24, 5, R1 | WR, 1) && TRIPS(17, 5, R1 | RD, 1) && (!KW_CFG_EMMC_ERASE || TRIPS(35, 5, R1, 0)));
    }

    /* Nobody knows the area: a selection that got lost, a reset, no power. CMD0 selects the user area.
     * 선택 명령 유실, 리셋, 전원 차단으로 영역을 알 수 없다. CMD0이 사용자 영역을 선택한다. */
    for (k = 0; k < 5u; k++) {
        struct kw_emmc_card card;

        start('A');
        card = H->card;
        CHECK(door(24, 5, R1 | WR, 1) == KW_OK);
        mmc_card.fault.silent_cmd = k == 0u || k == 4u ? 0 : -1;
        CHECK(k == 0u ? select_area(BOOT1) != KW_OK : k == 1u ? kw_mmc_owner_hw_reset(HOST) == KW_OK :
              k == 2u ? kw_mmc_owner_set_ios(HOST, &off) == KW_OK : k == 3u ? (kw_mmc_host_init(HOST), 1) : select_area(USER) != KW_OK);
        if (k == 3u) {                              /* it has made the lock anew. The size is known, or nobody would get that far
                                                     * 잠금을 새로 만들었다. 크기를 모르면 여기까지 오지 못하므로 크기는 알려진
                                                     * 상태다. */
            H->card = card;
            CHECK(kw_mmc_host_lock(HOST) == KW_OK);
            H->max_blocks = 256;
            H->f_max = 52000000u;                   /* the driver has probed it: the next start removes it first
                                                     * 드라이버가 probe했으므로 다음 시작 때 먼저 제거한다. */
        }
        H->card.area = k == 0u ? BOOT1 : USER;
        CHECK(TRIPS(24, 5, R1 | WR, 1));
        H->card.area = 0xFFu;
        CHECK(TRIPS(24, 5, R1 | WR, 1));
        if (k == 3u)
            continue;                               /* the next attach finds the host as after a reset of the chip
                                                     * 다음에 연결할 때 호스트는 칩 리셋 직후와 같은 상태다. */
        kw_mmc_host_unlock(HOST);
        CHECK(kw_emmc_restart(HOST) == KW_OK && kw_emmc_write(HOST, USER, 5, mmc_buf, 1) == (kw_guard_latched() ? KW_EGUARD : KW_OK));
        CHECK(clean());
    }
    stop();
}

/* ---- closed areas, and the time after a trip ----------------------------------------------------------------------------
 * 쓰기 금지 영역과 보호 기능 작동 뒤의 시간 */
static int open_area(uint32_t id) { return kw_guard_open(id, KW_GUARD_KEY(id)); }

/* A write and an erase of [block, block + 4) in the area that is selected are refused behind everything that goes in front.
 * 필요한 선행 명령을 모두 거친 뒤에도 선택된 영역의 [block, block + 4) 쓰기와 지우기는 거부된다. */
static int writes_end(int want, uint32_t block)
{
    int ok = not_sent(want, 24, block, R1 | WR, 1);

    mmc_guard_forget();
    ok &= door(23, 4, R1, 0) == KW_OK && not_sent(want, 25, block, R1 | WR, 4);
#if KW_CFG_EMMC_ERASE
    ok &= door(35, block, R1, 0) == KW_OK && door(36, block + 3u, R1, 0) == KW_OK && not_sent(want, 38, 1, KW_MMC_RSP_R1B, 0) &&
          not_sent(want, 38, 3, KW_MMC_RSP_R1B, 0);
#endif
    return ok;
}
static int writes_pass(uint32_t block)
{
    int ok = door(24, block, R1 | WR, 1) == KW_OK && door(23, 4, R1, 0) == KW_OK && door(25, block, R1 | WR, 4) == KW_OK;

#if KW_CFG_EMMC_ERASE
    ok &= door(35, block, R1, 0) == KW_OK && door(36, block + 3u, R1, 0) == KW_OK && door(38, 1, KW_MMC_RSP_R1B, 0) == KW_OK;
#endif
    return ok && clean() && trip().trips == 0u;
}

static void test_policy(void)
{
    start('A');
    kw_guard_all_open = 0;
    CHECK(writes_pass(0x1010) && writes_end(KW_EPERM, 0x1020));                /* a read-only partition / 읽기 전용 파티션 */
    CHECK(select_area(BOOT1) == KW_OK && writes_end(KW_EPERM, 0x80) && writes_end(KW_EPERM, 0));
    CHECK(open_area(KW_GUARD_ID_FW_A) == KW_OK && writes_pass(0x80) && writes_end(KW_EPERM, 0));
    CHECK(select_area(USER) == KW_OK && select_area(BOOT2) == KW_OK && writes_end(KW_EPERM, 0x80));     /* the same numbers in the other
         * 다른 쪽에서 같은 번호 */
    kw_guard_close(KW_GUARD_ID_FW_A);
    CHECK(select_area(USER) == KW_OK && select_area(BOOT1) == KW_OK && writes_end(KW_EPERM, 0x80) && select_area(USER) == KW_OK);
    /* It meets a closed area with its last block only.
     * 마지막 블록만 쓰기 금지 영역과 겹친다. */
    CHECK(door(23, 4, R1, 0) == KW_OK && not_sent(KW_EPERM, 25, 0x101D, R1 | WR, 4) && clean());
    kw_guard_all_open = 1;
    stop();
}

#if KW_CFG_STORAGE_GUARD_LATCH && KW_CFG_STORAGE_GUARD > 1
static int latched(uint32_t opcode, uint32_t arg, uint32_t flags, uint32_t blocks)
{
    const uint32_t before = mmc_card.nlog;
    int r;

    mmc_hw_quiet(1);
    r = kw_mmc_owner_request(HOST, request(opcode, arg, flags, blocks));
    return refused_with(r, KW_EGUARD, KW_GUARD_SITE_NOR, 1, 2, before);        /* the record is still that of the first trip
         * 기록에는 여전히 처음 보호 기능이 작동한 내용이 남는다. */
}
static void test_latch(void)
{
    start('A');
    CHECK(kw_guard_trip(KW_GUARD_SITE_NOR, 1, 2) == KW_EGUARD && latched(24, 5, R1 | WR, 1));
    CHECK(door(23, 4, R1, 0) == KW_OK && latched(25, 5, R1 | WR, 4));
#if KW_CFG_EMMC_ERASE
    CHECK(door(35, 5, R1, 0) == KW_OK && door(36, 9, R1, 0) == KW_OK && latched(38, 1, KW_MMC_RSP_R1B, 0));
#endif
    CHECK(door(17, 5, R1 | RD, 1) == KW_OK && trip().trips == 1u && clean());
    stop();
}
#endif

/* The area closes, or another driver trips, between the last question of the subsystem and the command.
 * 서브시스템이 마지막으로 확인한 시점과 명령 사이에 영역이 닫히거나 다른 드라이버에서 보호 기능이 작동한다. */
static void somebody_trips(void) { (void)kw_guard_trip(KW_GUARD_SITE_NOR, 1, 1); }
static void slot_closes(void) { kw_guard_close(KW_GUARD_ID_FW_A); }
static void (*happens)(void);
static uint32_t happens_at;
static void in_between(void *arg, struct emmc_card *c, uint8_t index, uint32_t cmd_arg)
{
    void (*f)(void) = happens;

    (void)arg; (void)c; (void)cmd_arg;
    if (index != happens_at || f == NULL)
        return;
    happens = NULL;
    f();
}
static void test_race(void)
{
    uint32_t k, op;

    for (k = 0; k < 2u; k++)
        for (op = 0; op < 1u + KW_CFG_EMMC_ERASE; op++) {
            const int want = k == 0u ? KW_EPERM : KW_EGUARD;
            int r;

            if (k == 1u && !(KW_CFG_STORAGE_GUARD_LATCH && KW_CFG_STORAGE_GUARD > 1))
                continue;
            start('A');
            stop();
            mmc_put(BOOT1, 0x80, 4, 9);
            kw_guard_all_open = 0;
            CHECK(open_area(KW_GUARD_ID_FW_A) == KW_OK);
            happens = k == 0u ? slot_closes : somebody_trips;
            happens_at = op == 0u ? 23 : 36;
            mmc_card.hook = in_between;
#if KW_CFG_EMMC_ERASE
            r = op != 0u ? kw_emmc_erase(HOST, BOOT1, 0x80, 4, KW_EMMC_ERASE_TRIM) : kw_emmc_write(HOST, BOOT1, 0x80, mmc_buf, 4);
#else
            r = kw_emmc_write(HOST, BOOT1, 0x80, mmc_buf, 4);
#endif
            CHECK(r == want && happens == NULL && mmc_card.commands[25] == 0u && mmc_card.commands[38] == 0u);
            CHECK(mmc_holds(BOOT1, 0x80, 4, 9) && clean() && mmc_sound());
            mmc_card.hook = NULL;
            if (k == 1u && op == 0u) {              /* the user area: no command follows the refusal, and the next one is no trip
                                                     * 사용자 영역에서는 거부 뒤에 명령이 이어지지 않고 다음 명령에서 보호
                                                     * 기능이 작동하지 않는다. */
                mmc_guard_forget();
                happens = somebody_trips;
                mmc_card.hook = in_between;
                CHECK(kw_emmc_write(HOST, USER, 0x80, mmc_buf, 4) == KW_EGUARD && happens == NULL && mmc_card.commands[25] == 0u);
                mmc_card.hook = NULL;
                CHECK(kw_emmc_read(HOST, USER, 0x80, mmc_back, 1) == KW_OK && trip().trips == 1u && trip().site == KW_GUARD_SITE_NOR);
                CHECK(clean() && mmc_sound());
            }
            kw_guard_close(KW_GUARD_ID_FW_A);
            kw_guard_all_open = 1;
        }
}

static void test_verdict(void) { kw_sweep_verdict(); }

MMC_SUITE_BEGIN(mmc_door)
    KW_TEST(test_jump)
    KW_TEST(test_pass_ends)
    KW_TEST(test_pass_is_personal)
    KW_TEST(test_life)
    KW_TEST(test_owner)
    KW_TEST(test_opcodes)
    KW_TEST(test_blocks)
    KW_TEST(test_switch)
    KW_TEST(test_arguments)
    KW_TEST(test_limits)
    KW_TEST(test_bytes)
#if KW_CFG_EMMC_ERASE
    KW_TEST(test_erase_order)
#endif
    KW_TEST(test_area)
    KW_TEST(test_policy)
#if KW_CFG_STORAGE_GUARD_LATCH && KW_CFG_STORAGE_GUARD > 1
    KW_TEST(test_latch)
#endif
    KW_TEST(test_race)
    KW_TEST(test_verdict)
MMC_SUITE_END(mmc_door)

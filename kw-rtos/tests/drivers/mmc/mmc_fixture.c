/* See mmc_fixture.h.
 * mmc_fixture.h 참조 */
#include "fake_mmc.h"
#include "mmc_fixture.h"
#include <kw/guard.h>

struct emmc_card mmc_card;
uint8_t mmc_buf[BUF_BLOCKS * 512u + 8u] __attribute__((aligned(64))), mmc_back[BUF_BLOCKS * 512u + 8u] __attribute__((aligned(64)));
static uint8_t pool[256u * EMMC_CHUNK_BYTES];
static uint32_t good_hz;

uint64_t mmc_now_ms(void) { return kw_sim_time_us() / 1000u; }

/* ---- faults ----
 * 오류 */
static struct { uint8_t index; int kind; uint32_t skip, times; } fault;
static uint32_t cycle_in;                               /* commands, the one with the loss of power included; 0: none
                                                         * 전원이 끊긴 명령을 포함한 명령 수다. 0이면 없다. */

static void hook(void *arg, struct emmc_card *c, uint8_t index, uint32_t cmd_arg)
{
    (void)arg; (void)cmd_arg;
    if (cycle_in != 0u && --cycle_in == 0u)
        emmc_card_power_cycle(c, c->now);
    if (fault.times == 0u || index != fault.index)
        return;
    if (fault.skip != 0u) {
        fault.skip--;
        return;
    }
    fault.times--;
    *(fault.kind == FAULT_CRC ? &c->fault.rsp_crc_cmd : &c->fault.silent_cmd) = 0;
}

void mmc_fault_on(uint8_t index, int kind, uint32_t skip, uint32_t times)
{
    fault.index = index;
    fault.kind = kind;
    fault.skip = skip;
    fault.times = times;
}

/* ---- the device and the chip ----
 * 장치와 칩 */
static void new_card(void *arg)
{
    emmc_card_fixture(&mmc_card, *(const char *)arg, pool, sizeof pool / EMMC_CHUNK_BYTES);
    mmc_card.env = &kw_sim_host_env;
    mmc_card.hook = hook;
}

static void cycle(void *arg)
{
    (void)arg;
    emmc_card_power_cycle(&mmc_card, kw_sim_host_env.now_us(kw_sim_host_env.host));
}

static void no_transfer(void *arg) { (void)arg; emmc_card_no_transfer(&mmc_card); }
static void refused(const struct kw_device *host, const struct kw_mmc_req *req)
{
    if (host == HOST && (req->opcode == 18u || req->opcode == 25u))
        kw_sim_bus_call(no_transfer, NULL);
}

void mmc_power_cycle(void) { kw_sim_bus_call(cycle, NULL); }
void mmc_power_cycle_at(uint32_t n) { cycle_in = n + 1u; }
int mmc_power_cycles_left(void) { return cycle_in != 0u; }

void mmc_forgive(void) { kw_sim_violations = mmc_card.violations = 0; }

void mmc_guard_forget(void)
{
#if KW_CFG_STORAGE_GUARD > 1
    extern struct kw_guard_trip kw_guard_record;        /* kw/guard.h declares it only for the latch
                                                         * kw/guard.h에서는 래치가 있을 때만 선언한다. */

    memset(&kw_guard_record, 0, sizeof kw_guard_record);
#endif
    memset(kw_guard_seen, 0, sizeof kw_guard_seen);
}

uint32_t mmc_host_irq(void)
{
#if KW_DT_NUM_IRQS > 0
    uint32_t line;

    for (line = 0; line < KW_DT_NUM_IRQS; line++)
        if (kw_irq_devs[line] == HOST)
            return line;
#endif
    return 0;
}

/* Every command of the subsystem has to be one that the door lets through: a refusal here is a rule or a row that is missing there,
 * whatever became of the call.
 * 서브시스템의 모든 명령은 진입점에서 통과해야 한다. 여기서 거부되면 호출 결과와 관계없이 진입점에 규칙이나 행이 빠진 것이다. */
static uint32_t door_refusals(void)
{
    return MMC_RANGES || MMC_DOOR ? 0u : kw_guard_seen[KW_GUARD_MMC_OWNER] + kw_guard_seen[KW_GUARD_MMC_CMD] +
                                         kw_guard_seen[KW_GUARD_MMC_WIRE] + kw_guard_seen[KW_GUARD_MMC_PASS];
}

int mmc_clean(void)
{
    int clean = door_refusals() == 0u && kw_sim_violations == 0u && kw_sim_dma_live() == mmc_hw_mapped() && emmc_card_violations(&mmc_card) == 0u;

    if (!clean)
        printf("  violation: %s | %s; %u refusals of the door\n", kw_sim_last_violation(),
               mmc_card.what != NULL ? mmc_card.what : "none of the device", door_refusals());
    return clean;
}

void mmc_power_on(char part)
{
    static const struct kw_device *const hosts[] = { HOST, NO_CARD };
    uint32_t i;

    CHECK(mmc_clean());
    kw_guard_all_open = 1;                              /* the boot areas are closed for writing: test_emmc_guard.c
                                                         * 부팅 영역은 쓰기 금지다. test_emmc_guard.c를 참조한다. */
    if (mmc_host_irq() != 0u)
        kw_arch_irq_disable(mmc_host_irq());
    if (H->f_max != 0u) {                               /* it was probed. A device that is still busy may not like its end
                                                         * probe를 거쳤다. 아직 사용 중인 장치에서는 종료가 문제가 될 수 있다. */
        life_remove(HOST);
        CHECK(!mmc_hw_running() && kw_sim_dma_live() == 0u && H->lock.owner == NULL);
    }
    kw_sim_violations = 0;
    mmc_guard_forget();                                 /* data RAM of the chip / 칩의 데이터 RAM */
    kw_mmc_door_plain = 0;
    kw_mmc_door_refused = refused;
    cycle_in = 0;
    mmc_fault_on(0, 0, 0, 0);
    for (i = 0; i < 2u; i++)
        memset(hosts[i]->state, 0, sizeof *hosts[i]->state);
    kw_sim_bus_call(new_card, &part);
    mmc_hw_power_on();
    memset(NO_CARD->data, 0, sizeof(struct fake_mmc_data));
}

void mmc_power_on_sized(char part, uint32_t blocks, uint32_t sec_count, uint32_t csd_blocks, uint32_t boot)
{
    uint8_t *e = mmc_card.ext_csd;
    uint32_t *csd = mmc_card.csd, c_size = csd_blocks != 0u ? csd_blocks / 1024u - 1u : 0xFFFu, i;

    mmc_power_on(part);
    mmc_card.cfg.sec_count = blocks;
    for (i = 0; i < 4u; i++)
        e[212u + i] = (uint8_t)(sec_count >> 8u * i);
    mmc_card.cfg.boot_mult = e[226] = (uint8_t)boot;
    csd[2] = (csd[2] & ~0xF03FFu) | (csd_blocks != 0u ? 10u : 9u) << 16 | c_size >> 2;
    csd[1] = (csd[1] & 0x3FFFFFFFu) | (c_size & 3u) << 30;
}

int mmc_probe(void)
{
    int failed = kw_dev_init(1);

    good_hz = H->actual_hz;
    return failed;
}

uint32_t mmc_start(char part)
{
    mmc_power_on(part);
    CHECK(mmc_probe() == 0);
    emmc_card_log_clear(&mmc_card);
    return kw_dev_state(HOST);
}

uint32_t mmc_reattach(void)
{
    CHECK(kw_pm_suspend() == KW_OK);
    emmc_card_log_clear(&mmc_card);
    (void)kw_pm_resume();
    good_hz = H->actual_hz;
    return kw_dev_state(HOST);
}

int mmc_sound(void)
{
    static const uint8_t lines[3] = { 1, 4, 8 };
    const struct kw_emmc_card *k = &H->card;
    int modes = k->width == lines[mmc_card.ext_csd[183] % 3u] && k->timing == (mmc_card.ext_csd[185] & 15u) &&
                mmc_card.width == k->width && mmc_card.hs == k->timing && k->power_class == mmc_card.ext_csd[187];
    int sound = k->state == KW_EMMC_ST_READY && k->fails == 0u && !mmc_card.busy && mmc_card.state == EMMC_TRAN &&
                !(mmc_card.ext_csd[179] & 7u) && modes && H->actual_hz == good_hz && mmc_card.hz == good_hz &&
                H->lock.owner == NULL && mmc_clean();

    if (!sound)
        printf("  card state %u, fails %u; device: state %u, busy %u, area %u, width %u, timing %u, %u Hz; host %u Hz\n", k->state,
               k->fails, mmc_card.state, mmc_card.busy, mmc_card.ext_csd[179] & 7u, mmc_card.width, mmc_card.hs, mmc_card.hz,
               H->actual_hz);
    return sound;
}

/* ---- log ----
 * 로그 */
#define TEXT (EMMC_LOG_MAX * 24u)

static size_t put_bus(char *at, uint32_t hz, uint32_t width, uint32_t hs)
{
    return (size_t)(hz == 0u ? snprintf(at, 24, "B0") : snprintf(at, 24, "B%u/%u/%u", hz, width, hs));
}

/* Leaves only real changes of the bus in a text of events.
 * 이벤트 텍스트에 실제 버스 변경만 남긴다. */
static void changes(char *text)
{
    char last[40], word[40];
    const char *from = text;
    int n;

    (void)put_bus(last, mmc_card.before.hz, mmc_card.before.width, mmc_card.before.hs);
    if (!mmc_hw_timing() && strchr(last, '/') != NULL)
        *strrchr(last, '/') = 0;
    for (*word = 0; sscanf(from, "%39s%n", word, &n) == 1; ) {
        from += n;
        if (*word == 'B') {
            if (!mmc_hw_timing() && strchr(word, '/') != NULL)
                *strrchr(word, '/') = 0;
            if (strcmp(word, last) == 0)
                continue;
            strcpy(last, word);
        }
        memmove(text, word, strlen(word));      /* never longer than what was read / 읽은 내용보다 길어지지 않는다. */
        text += strlen(word);
        *text++ = ' ';
    }
    *text = 0;
}

int mmc_logged(const char *want)
{
    static char text[TEXT], asked[TEXT];
    int resets = strchr(want, 'R') != NULL, same;
    size_t at = 0;
    uint32_t i, k;
    char *end;

    for (; *want != 0 && at < TEXT - 24u; ) {
        if (*want == 'B' && (at == 0u || asked[at - 1u] == ' ')) {
            uint32_t hz = (uint32_t)strtoul(want + 1, &end, 10);

            at += (size_t)snprintf(asked + at, TEXT - at, "B%u", hz != 0u ? mmc_hw_hz(hz) : 0u);
            want = end;
        } else {
            asked[at++] = *want++;
        }
    }
    strcpy(asked + at, " ");
    for (i = at = 0; i < mmc_card.nlog && i < EMMC_LOG_MAX; i++) {
        const struct emmc_card_event *e = &mmc_card.log[i];

        for (k = i + 1u; k < mmc_card.nlog && k < EMMC_LOG_MAX && mmc_card.log[k].what == EMMC_EV_RST_N && !resets; k++) { }
        if (e->what == EMMC_EV_RST_N && !resets)
            continue;
        if (e->what == EMMC_EV_BUS && k < mmc_card.nlog && k < EMMC_LOG_MAX && mmc_card.log[k].what == EMMC_EV_BUS)
            continue;                                   /* only what the next command meets / 다음 명령에 적용되는 것만 */
        if (e->what == EMMC_EV_BUS)
            at += put_bus(text + at, e->hz, e->width, e->hs);
        else if (e->what < 64u)
            at += (size_t)snprintf(text + at, TEXT - at, "%u:%X", e->what, e->arg);
        else
            text[at++] = e->what == EMMC_EV_RST_N ? 'R' : 'P';
        text[at++] = ' ';
    }
    text[at] = 0;
    changes(asked);
    changes(text);
    same = mmc_card.nlog <= EMMC_LOG_MAX && strcmp(text, asked) == 0;
    if (!same)
        printf("  want %s\n  got  %s\n", asked, text);
    emmc_card_log_clear(&mmc_card);
    return same;
}

uint32_t mmc_count(uint8_t command, uint32_t arg)
{
    uint32_t i, n = 0;

    for (i = 0; i < mmc_card.nlog && i < EMMC_LOG_MAX; i++)
        n += mmc_card.log[i].what == command && mmc_card.log[i].arg == arg;
    return n;
}

/* ---- data ----
 * 데이터 */
static uint8_t byte_of(uint32_t seed, uint32_t block, uint32_t i)
{
    uint32_t x = (seed + block) * 2654435761u ^ i * 40503u;

    return (uint8_t)(x >> 11 ^ x >> 3);
}

static void fill_one(uint8_t *p, uint32_t seed, uint32_t block)
{
    uint32_t i;

    for (i = 0; i < 512u; i++)
        p[i] = byte_of(seed, block, i);
}

void mmc_fill(uint8_t *buf, uint32_t blocks, uint32_t seed)
{
    uint32_t b;

    for (b = 0; b < blocks; b++)
        fill_one(buf + b * 512u, seed, b);
}

int mmc_same(const uint8_t *buf, uint32_t blocks, uint32_t seed)
{
    uint8_t one[512];
    uint32_t b;

    for (b = 0; b < blocks; b++) {
        fill_one(one, seed, b);
        if (memcmp(one, buf + b * 512u, sizeof one) != 0)
            return 0;
    }
    return 1;
}

void mmc_put(uint32_t area, uint32_t block, uint32_t blocks, uint32_t seed)
{
    uint8_t one[512];
    uint32_t b;

    for (b = 0; b < blocks; b++) {
        fill_one(one, seed, b);
        emmc_card_poke(&mmc_card, area, block + b, one);
    }
}

int mmc_holds(uint32_t area, uint32_t block, uint32_t blocks, uint32_t seed)
{
    uint8_t one[512], got[512];
    uint32_t b;

    for (b = 0; b < blocks; b++) {
        fill_one(one, seed, b);
        emmc_card_peek(&mmc_card, area, block + b, got);
        if (memcmp(one, got, sizeof one) != 0)
            return 0;
    }
    return 1;
}

/* ---- running ----
 * 실행 */
void mmc_run(const struct kw_test *tests, unsigned n)
{
    unsigned i;

    printf("\n");
    for (i = 0; i < n; i++) {
        int before = kw_test_failures;

        printf("  %-26s", tests[i].name);
        fflush(stdout);
        tests[i].fn();
        CHECK(mmc_clean());
        if (kw_test_failures == before)
            printf("ok\n");
        else
            printf("  %-26sFAILED\n", tests[i].name);
        fflush(stdout);
    }
    printf("%-28s", "");
}

KW_TESTS_BEGIN
#if MMC_SWEEP == 2
    KW_TEST(mmc_stuck)
#elif MMC_SWEEP
    KW_TEST(mmc_sweep)
#elif MMC_RANGES
    KW_TEST(emmc_ranges)
    KW_TEST(emmc_guard)
#elif MMC_BOOT_WP
    KW_TEST(emmc_boot_wp)
#elif MMC_DOOR
    KW_TEST(mmc_door)
#elif MMC_WITH_FS != 2
#if !MMC_BOARD_ONLY
    KW_TEST(emmc_core)
    KW_TEST(emmc_errors)
    KW_TEST(emmc_pm)
#endif
    KW_TEST(emmc_board)
#endif
#if MMC_WITH_FS && !MMC_SWEEP && !MMC_RANGES && !MMC_DOOR
    KW_TEST(emmc_fs)
#endif
KW_TESTS_END

#if MMC_STAND_IN
#include "kw_stub_kernel.h"

int kw_test_checks, kw_test_failures;

void kw_test_fail(const char *file, int line, const char *condition)
{
    kw_test_failures++;
    printf("  FAIL %s:%d: %s\n", file, line, condition);
    fflush(stdout);
}

int main(void)
{
    unsigned i;

    kw_sim_bus_reset();
    kw_stub_reset();
    mmc_hw_map();
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    for (i = 0; i < kw_ntests; i++) {
        printf("%s", kw_tests[i].name);
        kw_tests[i].fn();
    }
    CHECK(mmc_clean());
    printf("\n%d cores, %d checks, %d failures\n", NCORES, kw_test_checks, kw_test_failures);
    return kw_test_failures != 0;
}
#else
const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

void kw_test_boot(void)
{
    kw_sim_bus_reset();
    mmc_hw_map();
    CHECK(kw_dev_init(0) == 0);
}
#endif

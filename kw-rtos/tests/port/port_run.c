/* Runs the table of a conformance image and prints its lines. A run may go over several starts of the chip: what is finished
 * stands in RAM that a reset leaves alone.
 * 적합성 이미지의 테이블을 실행하고 결과를 한 줄씩 출력한다. 칩이 여러 번 기동하는 동안 한 실행을 이어 갈 수 있다. 완료한
 * 항목은 리셋해도 유지되는 RAM에 남는다. */
#include "port.h"
#include <kw/boot.h>
#include <kw/crc.h>
#include <kw/ident.h>
#include <kw/kw_fault.h>
#include <kw/mline.h>

#define ITEM_LIMIT  KW_MS(20000)        /* no item needs half of it, nor on the slowest simulator
                                         * 가장 느린 시뮬레이터에서도 이 시간의 절반이 필요한 항목은 없다. */
#define FAILED      0x8000u             /* in a result: a failed check, whose line is in the other bits. Else a skip code, 0 pass
                                         * 결과에서 검사 실패를 나타낸다. 나머지 비트에는 실패한 줄 번호가 있다. 실패가 아니면
                                         * 건너뛴 이유 코드이며 0은 통과다. */

/* Survives a reset without loss of power, if the chip keeps its RAM. Valid only for this image: `magic` contains the first word
 * of its build id.
 * 칩이 RAM을 유지하면 전원이 끊기지 않는 리셋 뒤에도 남는다. magic에 빌드 ID의 첫 워드가 들어 있어 이 이미지에서만 유효하다. */
struct resume {
    uint32_t magic;
    uint16_t item;                      /* the one that has asked for the reset / 리셋을 요청한 항목 */
    uint16_t rows;
    uint16_t result[PORT_MAX_TESTS];    /* of the items before it / 그 앞의 항목들에 대한 값 */
    uint32_t crc;                       /* of everything before / 앞의 모든 내용에 대한 값 */
};
#define RESUME_MAGIC (0x54524F50u ^ kw_build_word())

static KW_RETAINED struct resume resume;
static struct {
    uint32_t item, phase;
    uint32_t outcome;                   /* 0, or what the first port_fail() or port_skip() of the item said
                                         * 0 또는 항목에서 가장 먼저 호출한 port_fail()이나 port_skip()이 지정한 값 */
    uint32_t lost;                      /* 1: a reset has happened and took the record with it
                                         * 1이면 리셋으로 기록이 사라졌다. */
} run;
uint32_t port_faults_wanted, port_lines_lost;

static kw_thread_t item_thread, helper[PORT_HELPERS];
static uint32_t item_stack[PORT_STACK / 4], helper_stack[PORT_HELPERS][PORT_STACK / 4];
static uint8_t helper_used[PORT_HELPERS];

/* ---- lines -----------------------------------------------------------------------------------------
 * ---- 출력 줄 */
static void send(struct kw_mline *m)
{
    if (!port_write(m->buf, kw_mline_end(m)))
        port_lines_lost++;
}

static void print_result(const struct port_test *t, uint32_t result)
{
    struct kw_mline m;

    kw_mline_begin(&m, 'T');
    kw_mline_hex(&m, t->level);
    kw_mline_word(&m, (result & FAILED) != 0u ? "fail" : result != 0u ? "skip" : "pass");
    kw_mline_hex(&m, result & ~FAILED);
    kw_mline_str(&m, t->name, 40);
    send(&m);
}

static void print_begin(void)
{
    struct kw_mline m;

#if KW_CFG_IMAGE_INFO
    if (!port_write(m.buf, kw_ident_line(&m)))
        port_lines_lost++;
#endif
    kw_mline_begin(&m, 'T');
    kw_mline_word(&m, "board");
    kw_mline_hex(&m, KW_CFG_NUM_CORES);
    kw_mline_str(&m, PORT_BOARD, 40);
    send(&m);
}

/* The level in this line is what the chip can say by itself: the highest one up to which no item of the table has failed, 0 if
 * the first level has. Whether a skipped item was allowed to be skipped is for "kw port report" to judge.
 * 이 줄의 레벨은 칩이 스스로 판단할 수 있는 값이다. 그 레벨까지 테이블의 어떤 항목도 실패하지 않은 가장 높은 레벨이며 첫
 * 레벨에서 실패하면 0이다. 건너뛴 항목이 허용되는지는 "kw port report"가 판정한다. */
static void print_end(void)
{
    uint32_t count[3] = { 0, 0, 0 }, level = 0, bad = 0, i;     /* bad: level of the first failure
                                                                 * bad는 처음 실패한 레벨이다. */
    struct kw_mline m;

    for (i = 0; i < port_num_tests; i++) {
        uint32_t result = resume.result[i];

        count[(result & FAILED) != 0u ? 1 : result != 0u ? 2 : 0]++;
        if ((result & FAILED) != 0u && bad == 0u)
            bad = port_tests[i].level;
    }
    for (i = 0; i < port_num_tests; i++)
        if (bad == 0u || port_tests[i].level < bad)
            level = port_tests[i].level;
    kw_mline_begin(&m, 'T');
    kw_mline_word(&m, "end");
    kw_mline_hex(&m, level);
    for (i = 0; i < 3u; i++)
        kw_mline_hex(&m, count[i]);
    send(&m);
}

/* ---- the running item ------------------------------------------------------------------------------
 * ---- 실행 중인 항목 */
void port_fail(uint32_t line)
{
    uint32_t key = kw_irq_lock();       /* a second failure at the same moment may win: either is a failure
                                         * 동시에 일어난 다른 실패가 기록될 수도 있다. 어느 쪽이든 실패다. */

    if ((run.outcome & FAILED) == 0u)
        run.outcome = FAILED | (line < FAILED ? line : 0u);
    kw_irq_unlock(key);
}

void port_skip(uint32_t code)
{
    if (run.outcome == 0u)
        run.outcome = code;
}

/* Below level 4 a thread stays on the core of port_run() unless its item names another one. A second core that does not start or
 * cannot be reached then fails the items that are about it, and no others.
 * 레벨 4 미만에서는 항목이 다른 코어를 지정하지 않는 한 스레드가 port_run()의 코어에 머문다. 다른 코어가 시작되지 않거나
 * 접근할 수 없어도 그 코어에 관한 항목만 실패한다. */
static uint32_t home(uint32_t affinity)
{
    return port_tests[run.item].level < 4u && affinity == KW_AFFINITY_ANY ? KW_CORE(kw_core_id()) : affinity;
}

kw_thread_t *port_spawn(uint32_t n, void (*fn)(void *), void *arg, uint8_t prio, uint32_t affinity)
{
    if (kw_thread_create(&helper[n], "helper", fn, arg, helper_stack[n], sizeof helper_stack[n], prio, home(affinity)) != KW_OK)
        port_fail(0u);
    else
        helper_used[n] = 1;
    return &helper[n];
}

int port_join(uint32_t ticks)
{
    kw_tick_t end = kw_tick_get() + ticks;
    uint32_t n;

    for (n = 0; n < PORT_HELPERS; n++) {
        kw_tick_t now = kw_tick_get();

        if (helper_used[n] == 0u)
            continue;
        if (kw_thread_join(&helper[n], now < end ? (uint32_t)(end - now) : 0u) != KW_OK)
            return 0;
        helper_used[n] = 0;
    }
    return 1;
}

static void item_entry(void *arg)
{
    ((const struct port_test *)arg)->fn();
}

void port_stop(void)
{
    uint32_t n;

    (void)kw_thread_abort(&item_thread);
    (void)kw_thread_join(&item_thread, KW_FOREVER);
    for (n = 0; n < PORT_HELPERS; n++)
        if (helper_used[n] != 0u) {
            (void)kw_thread_abort(&helper[n]);
            (void)kw_thread_join(&helper[n], KW_FOREVER);
            helper_used[n] = 0;
        }
}

/* One item in a thread of its own: one that hangs or faults does not end the run.
 * 항목마다 전용 스레드에서 실행해 하나가 멈추거나 결함을 일으켜도 전체 실행은 계속된다. */
static uint32_t run_item(const struct port_test *t)
{
    uint32_t faults = kw_fault_count;

    run.outcome = 0;
    port_faults_wanted = 0;
    if (kw_thread_create(&item_thread, "item", item_entry, (void *)(uintptr_t)t, item_stack, sizeof item_stack, PORT_PRIO_ITEM,
                         home(KW_AFFINITY_ANY)) != KW_OK)
        return FAILED;
    if (kw_thread_join(&item_thread, ITEM_LIMIT) != KW_OK)
        port_fail(0u);                  /* code 0: no check, the item did not come to its end
                                         * 코드 0이면 검사 실패가 아니라 항목이 끝까지 실행되지 못한 경우다. */
    port_stop();
    if (kw_fault_count - faults != port_faults_wanted)
        port_fail(0u);
    return run.outcome;
}

/* ---- the record ------------------------------------------------------------------------------------
 * ---- 기록 */
static uint32_t resume_crc(void) { return kw_crc32(0u, &resume, offsetof(struct resume, crc)); }

static int resume_valid(void)
{
    return resume.magic == RESUME_MAGIC && resume.rows == port_num_tests && resume.item < port_num_tests &&
           resume.crc == resume_crc();
}

/* A reset that software or a watchdog has asked for.
 * 소프트웨어나 워치독이 요청한 리셋이다. */
static int was_reset(const struct kw_boot_info *info)
{
    return info->reset == KW_BOOT_RESET_SOFTWARE || info->reset == KW_BOOT_RESET_WATCHDOG;
}

uint32_t port_phase(void) { return run.phase; }

int port_before_reset(void)
{
    if (kw_boot_info() == NULL) {
        port_skip(PORT_SKIP_HARDWARE);
        return 0;
    }
    if (run.lost != 0u) {
        port_fail(0u);
        return 0;
    }
    resume.item = (uint16_t)run.item;
    resume.rows = (uint16_t)port_num_tests;
    resume.magic = RESUME_MAGIC;
    resume.crc = resume_crc();
#if KW_ARCH_CACHE_LINE > 0              /* a watchdog resets the chip without the clean-up of kw_arch_reset()
                                         * 워치독은 kw_arch_reset()의 정리 과정 없이 칩을 리셋한다. */
    {
        uintptr_t from = (uintptr_t)&resume & ~(uintptr_t)(KW_ARCH_CACHE_LINE - 1);
        uintptr_t to = ((uintptr_t)(&resume + 1) + KW_ARCH_CACHE_LINE - 1u) & ~(uintptr_t)(KW_ARCH_CACHE_LINE - 1);

        kw_arch_dcache_clean((const void *)from, (uint32_t)(to - from));
    }
#endif
    return 1;
}

void port_no_reset(void) { resume.magic = 0; }
#if KW_CFG_SIM_BUS
void port_lose_ram(void) { resume.item ^= 0xFFFFu; }
#endif

void port_run(void)
{
    const struct kw_boot_info *info = kw_boot_info();
    uint32_t i, first = 0;

    run.phase = 0;
    run.lost = 0;
    if (info != NULL && was_reset(info)) {
        if (resume_valid()) {
            first = resume.item;
            run.phase = 1;
        } else {                        /* starting such an item again would reset the chip for ever
                                         * 이런 항목을 다시 시작하면 칩이 계속 리셋된다. */
            run.lost = 1;
        }
    }
    resume.magic = 0;                   /* one start only / 한 번만 기동한다. */
    print_begin();
    for (i = 0; i < port_num_tests; i++) {
        if (i >= first) {
            run.item = i;
            resume.result[i] = (uint16_t)run_item(&port_tests[i]);
            run.phase = 0;
        }
        print_result(&port_tests[i], resume.result[i]);
    }
    print_end();
}

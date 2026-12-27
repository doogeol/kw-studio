/* The command status: every line against the calls that know the value, and against stand-ins for crash record, supervision
 * and boot information, whose sources are not linked.
 * status 명령의 각 줄을 실제 값을 알려 주는 함수와 비교한다. 크래시 기록, 감시, 부트 정보는 소스를 링크하지 않고 대체 구현과
 * 비교한다. */
#include <stdio.h>
#include <stdlib.h>
#include "devicetree_generated.h"
#include <kw/boot.h>
#include <kw/counters.h>
#include <kw/crash.h>
#include <kw/crc.h>
#include <kw/device.h>
#include <kw/diag.h>
#include <kw/ident.h>
#include <kw/kw_arch.h>
#include <kw/kw_module.h>
#include <kw/kw_shell.h>
#include <kw/supervise.h>
#include "../../../subsys/diag/diag.h"
#include "kw_test.h"

/* ---- stand-ins ---------------------------------------------------------------------------------------
 * 대체 구현 */
static struct { struct kw_crash_head head; uint8_t body[60]; struct kw_crash_tail tail; } area;
static int have_record;
const struct kw_crash_head *kw_crash_get(uint32_t *size)
{
    if (!have_record)
        return NULL;
    *size = (uint32_t)sizeof(area) - 4u;        /* up to the magic / 매직 값까지 */
    return &area.head;
}
int kw_crash_clear(void) { return KW_OK; }
uint32_t kw_crash_resets(void) { return 5; }
void kw_crash_healthy(void) { }
uint32_t kw_crash_boot(uint32_t abnormal_reset) { (void)abnormal_reset; return 0; }
void kw_diag_crash_init(void) { }
void kw_crash_capture_fault(const kw_fault_info_t *info) { (void)info; }
void kw_crash_capture(uint32_t cause, uint32_t code, const kw_thread_t *thread, const char *name, uint32_t aux0, uint32_t aux1)
{
    (void)cause; (void)code; (void)thread; (void)name; (void)aux0; (void)aux1;
}
int kw_diag_cmd_crash(kw_shell_t *sh, int argc, char **argv) { (void)sh; (void)argc; (void)argv; return KW_OK; }

uint32_t kw_sup_purge_range(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; return 0; }
const char *kw_diag_sup_client(uint32_t i, uint32_t *period, uint32_t *left)
{
    *period = 0x20;
    *left = 0x1F;
    CHECK(i < KW_CFG_SUP_CLIENTS);
    return i == 2 ? "pump" : NULL;
}

static struct kw_boot_info block;
static int have_block;
const struct kw_boot_info *kw_boot_info(void) { return have_block ? &block : NULL; }
void kw_boot_reset(void) { abort(); }
uint32_t kw_boot_request_bits(void) { return 0; }

/* The system heap: scripts/kwheap.py writes this table for an image.
 * 시스템 힙에 대해 scripts/kwheap.py가 이미지용으로 작성하는 표다. */
static uint8_t heap_ram[4096] __attribute__((aligned(8)));
const struct kw_heap_piece kw_heap_pieces[] = { { heap_ram, heap_ram + sizeof(heap_ram), 0, 0, 0 } };
const uint32_t kw_heap_npieces = 1;

/* ---- the console -------------------------------------------------------------------------------------
 * 콘솔 */
static char out[8192];
static uint32_t out_len, writes, log_after;     /* log_after: a line of the log comes behind that many lines
                                                 * log_after에 지정한 줄 수 뒤에 로그 한 줄이 나온다 */

static void put(void *ctx, char c)
{
    (void)ctx;
    (void)c;
    CHECK(!"status writes whole lines");
}

static void add(const char *text, uint32_t len)
{
    CHECK(out_len + len < sizeof(out));
    memcpy(out + out_len, text, len);
    out_len += len;
    out[out_len] = '\0';
}

static void put_all(void *ctx, const char *text, uint32_t len)
{
    static const char log_line[] = "$KL,1,1,\"$KS,end,0\"*0000\n";

    (void)ctx;
    add(text, len);
    if (++writes == log_after)
        add(log_line, sizeof(log_line) - 1u);
}

/* ---- the lines of a sample ---------------------------------------------------------------------------
 * 샘플의 출력 줄 */
#define MAX_LINES 96
static struct { char type; const char *word, *text; uint32_t v[10], n; } line[MAX_LINES];
static uint32_t nlines;

static void parse(void)
{
    char *s = out, *next, *star, *field;

    for (nlines = 0; *s != '\0'; s = next) {
        next = strchr(s, '\n');
        CHECK(next != NULL && nlines < MAX_LINES);
        *next++ = '\0';
        star = strrchr(s, '*');
        CHECK(star != NULL && s[0] == '$' && s[1] == 'K');
        if (s[2] == 'L')
            continue;
        CHECK(strtoul(star + 1, NULL, 16) == (kw_crc32(0, s + 1, (uint32_t)(star - s) - 1u) & 0xFFFFu));
        *star = '\0';
        memset(&line[nlines], 0, sizeof(line[0]));
        line[nlines].type = s[2];
        line[nlines].word = line[nlines].text = "";
        for (field = strtok(s + 3, ","); field != NULL; field = strtok(NULL, ",")) {
            if (field[0] == '"')
                line[nlines].text = field;
            else if (field == s + 4 && s[2] == 'S')
                line[nlines].word = field;
            else
                line[nlines].v[line[nlines].n++] = (uint32_t)strtoul(field, NULL, 16);
        }
        nlines++;
    }
}

static kw_shell_t shell;

static void take_sample(void)
{
    char command[8] = "status";

    out_len = writes = 0;
    CHECK(kw_shell_exec(&shell, command) == KW_OK);
    parse();
    CHECK(nlines == writes && nlines > 4);
    CHECK(line[0].type == 'V' && strcmp(line[1].word, "up") == 0 && strcmp(line[nlines - 1].word, "end") == 0);
    CHECK(line[nlines - 1].n == 1 && line[nlines - 1].v[0] == nlines - 3u);         /* without $KV, up and end
         * $KV, up, end 제외 */
}

/* Line number `nth` of this kind; -1: there are fewer.
 * 이 종류의 `nth`번째 줄이다. 줄 수가 부족하면 -1이다. */
static int find(const char *word, uint32_t nth)
{
    uint32_t i;

    for (i = 0; i < nlines; i++)
        if (line[i].type == (word[0] == 'N' ? 'N' : 'S') && (word[0] == 'N' || strcmp(line[i].word, word) == 0) && nth-- == 0u)
            return (int)i;
    return -1;
}

static void setup(void)
{
    const kw_shell_io_t io = { .putc = put, .write = put_all };
    static int done_once;

    if (!done_once) {
        (void)kw_diag_init();
        done_once = 1;
    }
    shell.io = io;                                          /* no banner: put() refuses single characters
                                                             * put()이 한 글자씩 거부하므로 배너가 없다 */
}

/* ---- tests -------------------------------------------------------------------------------------------
 * 테스트 */
static void test_up(void)
{
    uint32_t t0 = (uint32_t)kw_tick_get(), i;

    setup();
    log_after = 4;
    take_sample();
    log_after = 0;
    i = 1;
    CHECK(line[i].n == 7 && line[i].v[0] - t0 <= (uint32_t)kw_tick_get() - t0);
    CHECK(line[i].v[1] == NCORES && line[i].v[2] == kw_fault_count && line[i].v[3] == 5);
    CHECK(line[i].v[4] == 0 && line[i].v[5] == 0 && line[i].v[6] == 0);
    CHECK(find("boot", 0) < 0);
}

static void test_crash_record(void)
{
    setup();
    have_record = 1;
    area.tail.magic = KW_CRASH_NEW;
    area.tail.ledger = 0x4BFF05B0u;                         /* counted, age 127 / 횟수에 반영됨, 경과 값 127 */
    take_sample();
    CHECK(line[1].v[4] == 1 && line[1].v[5] == 127);
    area.tail.magic = KW_CRASH_SAVED;
    area.tail.ledger = 0x4B010500u;
    take_sample();
    CHECK(line[1].v[4] == 2 && line[1].v[5] == 1);
    have_record = 0;
}

static void test_boot_line(void)
{
    int i;

    setup();
    block = (struct kw_boot_info){ .version = 1, .rom = 0x4B700001u, .medium = 3, .reset = 4, .cores = 2, .flags = 0x24, .bl1_slot = 1,
                                   .bl1_how = 2, .fw_slot = 4, .fw_how = 1, .reject = { 1, 0x11, 0x17, 0xFF }, .bl1_version = 9 };
    have_block = 1;
    take_sample();
    i = find("boot", 0);
    CHECK(i == 2 && line[i].n == 5 && line[i].v[0] == 0x4B700001u && line[i].v[1] == 0x03040224u && line[i].v[2] == 0x01020401u);
    CHECK(line[i].v[3] == 0x011117FFu && line[i].v[4] == 9);
    have_block = 0;
}

static void test_cores(void)
{
    kw_core_info_t before[NCORES], after;
    uint32_t i;
    int l;

    setup();
    for (i = 0; i < NCORES; i++)
        CHECK(kw_core_get_info(i, &before[i]) == KW_OK);
    take_sample();
    for (i = 0; i < NCORES; i++) {
        l = find("core", i);
        CHECK(l > 0 && kw_core_get_info(i, &after) == KW_OK);
        CHECK(line[l].n == 5 && line[l].v[0] == i && line[l].v[1] == 1);
        CHECK(line[l].v[2] >= before[i].switches && line[l].v[2] <= after.switches);
        CHECK(line[l].v[4] >= before[i].idle_ticks && line[l].v[4] <= after.idle_ticks);
    }
    CHECK(find("core", NCORES) < 0);
}

static kw_sem_t stop;
static void sleeper(void *arg) { (void)arg; (void)kw_sem_take(&stop, KW_FOREVER); }

static void test_threads(void)
{
    static kw_thread_t t[3];
    static uint32_t stack[3][512];
    static const char *const names[3] = { "one", "two \"quoted\"", NULL };
    kw_thread_info_t info;
    uint32_t i, n = 0;
    int l;

    setup();
    kw_sem_init(&stop, 0, 3);
    for (i = 0; i < 3; i++)
        CHECK(kw_thread_create(&t[i], names[i], sleeper, NULL, stack[i], sizeof(stack[i]), (uint8_t)(20 + i), KW_AFFINITY_ANY) == KW_OK);
    kw_thread_sleep(20);
    take_sample();
    for (l = find("thr", 0); l > 0 && strcmp(line[l].word, "thr") == 0; l++) {
        for (i = 0; i < 3; i++) {
            if (line[l].v[0] != (uint32_t)(uintptr_t)&t[i])
                continue;
            n++;
            CHECK(kw_thread_get_info(&t[i], &info) == KW_OK && line[l].n == 6);
            CHECK(line[l].v[1] == ((uint32_t)info.state << 16 | (20 + i) << 8 | info.cpu) && line[l].v[2] == sizeof(stack[i]));
            CHECK(line[l].v[3] == info.stack_unused && line[l].v[4] == info.switches && line[l].v[5] == (uint32_t)info.run_ticks);
            CHECK(strcmp(line[l].text, i == 0 ? "\"one\"" : i == 1 ? "\"two \\22quoted\\22\"" : "\"\"") == 0);
        }
    }
    CHECK(n == 3);
    for (i = 0; i < 3; i++)
        CHECK(kw_sem_give(&stop) == KW_OK);
    for (i = 0; i < 3; i++)
        CHECK(kw_thread_join(&t[i], 5000) == KW_OK);
}

static void test_devices(void)
{
    uint32_t i;
    int l;

    setup();
    take_sample();
    for (i = 0; i < KW_DT_NUM_DEVICES; i++) {
        l = find("dev", i);
        CHECK(l > 0 && line[l].n == 4 && line[l].v[0] == i && line[l].v[1] == (uint32_t)(uintptr_t)kw_devices[i]);
        CHECK(line[l].v[2] == kw_dev_state(kw_devices[i]) && line[l].v[3] == (uint32_t)kw_dev_error(kw_devices[i]));
    }
    CHECK(KW_DT_NUM_DEVICES > 0 && find("dev", KW_DT_NUM_DEVICES) < 0);
    kw_devices[0]->state->state = KW_DEV_FAILED;            /* as after a probe that failed / 장치 탐색이 실패한 뒤와 같은 상태 */
    kw_devices[0]->state->err = KW_EIO;
    take_sample();
    l = find("dev", 0);
    CHECK(line[l].v[2] == KW_DEV_FAILED && (int32_t)line[l].v[3] == KW_EIO);
    kw_devices[0]->state->state = KW_DEV_UNBOUND;
    kw_devices[0]->state->err = 0;
}

static void test_clients(void)
{
    int l;

    setup();
    take_sample();
    l = find("sup", 0);
    CHECK(l > 0 && line[l].n == 3 && line[l].v[0] == 2 && line[l].v[1] == 0x20 && line[l].v[2] == 0x1F && strcmp(line[l].text, "\"pump\"") == 0);
    CHECK(find("sup", 1) < 0);
}

static void test_memory(void)
{
    static uint32_t own_mem[256], arena[512];
    static kw_heap_t own, empty;
    static kw_msgq_t queue;
    static uint8_t items[5];
    static struct kw_diag_mark mark_own, mark_empty, mark_queue;
    struct kw_heap_info info;
    uint8_t item = 7;
    void *p, *q;
    int l;

    setup();
    take_sample();
    l = find("mem", 0);                                     /* the system heap, and no module memory yet
                                                             * 시스템 힙만 있고 모듈 메모리는 아직 없다 */
    CHECK(l > 0 && line[l].n == 5 && line[l].v[0] == KW_DIAG_MEM_HEAP && line[l].v[1] == (uint32_t)(uintptr_t)&kw_sys_heap);
    CHECK(kw_heap_info(&kw_sys_heap, KW_HEAP_ALL, &info) == KW_OK);
    CHECK(line[l].v[2] == info.size && line[l].v[3] == info.free_bytes && line[l].v[4] == info.least_free);
    CHECK(find("mem", 1) < 0 && kw_mod_arena() == NULL);

    CHECK(kw_heap_init(&own, own_mem, sizeof(own_mem)) == KW_OK && kw_mod_init(arena, sizeof(arena)) == KW_OK);
    kw_msgq_init(&queue, items, 1, sizeof(items));
    kw_diag_watch_queue(&mark_queue, &queue);
    kw_diag_watch_heap(&mark_own, &own);
    kw_diag_watch_heap(&mark_empty, &empty);                /* no memory: no line / 메모리가 없으면 출력 줄도 없다 */
    kw_diag_watch_heap(&mark_own, &own);                    /* once is enough / 한 번이면 충분하다 */
    p = kw_heap_alloc(&own, 100, KW_NO_WAIT);
    q = kw_heap_alloc(&own, 300, KW_NO_WAIT);
    CHECK(p != NULL && q != NULL);
    kw_heap_free(&own, q);
    CHECK(kw_msgq_send(&queue, &item, KW_NO_WAIT) == KW_OK && kw_msgq_send(&queue, &item, KW_NO_WAIT) == KW_OK);
    CHECK(kw_msgq_send(&queue, &item, KW_NO_WAIT) == KW_OK && kw_msgq_recv(&queue, &item, KW_NO_WAIT) == KW_OK);
    CHECK(kw_msgq_recv(&queue, &item, KW_NO_WAIT) == KW_OK);
    CHECK(kw_msgq_send(&queue, &item, KW_NO_WAIT) == KW_OK && kw_msgq_recv(&queue, &item, KW_NO_WAIT) == KW_OK);    /* 2: no new mark
         * 2이면 새 표시가 없다 */
    take_sample();
    l = find("mem", 1);
    CHECK(l > 0 && line[l].v[0] == KW_DIAG_MEM_MODULES && line[l].v[1] == (uint32_t)(uintptr_t)kw_mod_arena());
    CHECK(line[l].v[2] == sizeof(arena) && line[l].v[3] == kw_mod_free_bytes() && line[l].v[4] == line[l].v[3]);
    l = find("mem", 2);
    CHECK(l > 0 && kw_heap_info(&own, KW_HEAP_ALL, &info) == KW_OK);
    CHECK(line[l].v[0] == KW_DIAG_MEM_HEAP && line[l].v[1] == (uint32_t)(uintptr_t)&own && line[l].v[2] == sizeof(own_mem));
    CHECK(line[l].v[3] == info.free_bytes && line[l].v[4] == info.least_free && info.least_free + 300 <= info.free_bytes);
    l = find("mem", 3);
    CHECK(l > 0 && line[l].v[0] == KW_DIAG_MEM_QUEUE && line[l].v[1] == (uint32_t)(uintptr_t)&queue);
    CHECK(line[l].v[2] == sizeof(items) && line[l].v[3] == 1 && line[l].v[4] == 3);
    CHECK(find("mem", 4) < 0);
    kw_msgq_purge(&queue);
    CHECK(queue.most == 3);
    kw_msgq_init(&queue, items, 1, sizeof(items));
    CHECK(queue.most == 0);
    kw_heap_free(&own, p);
}

static void test_counters(void)
{
    uint32_t i;
    int l;

    setup();
    take_sample();
    CHECK(find("N", 0) < 0);                                /* all of them are 0 / 모두 0이다 */
    __kw_cnt_start[1] = 0xFFFFFFFFu;
    __kw_cnt_start[KW_TEST_COUNTERS - 1] = 3;
    take_sample();
    l = find("N", 0);
    CHECK(l > 0 && line[l].n == 1 + KW_TEST_COUNTERS && line[l].v[0] == 0);
    for (i = 0; i < KW_TEST_COUNTERS; i++)
        CHECK(line[l].v[1 + i] == __kw_cnt_start[i]);
    CHECK(find("N", 1) < 0);
    __kw_cnt_start[1] = __kw_cnt_start[KW_TEST_COUNTERS - 1] = 0;
}

KW_TESTS_BEGIN
    KW_TEST(test_up)
    KW_TEST(test_crash_record)
    KW_TEST(test_boot_line)
    KW_TEST(test_cores)
    KW_TEST(test_threads)
    KW_TEST(test_devices)
    KW_TEST(test_clients)
    KW_TEST(test_memory)
    KW_TEST(test_counters)
KW_TESTS_END

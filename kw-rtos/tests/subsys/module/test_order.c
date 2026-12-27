/* The order of an unload: what the loader calls, with which range, how often and in which state of the module. The loader is
 * the unchanged one with every option; what it calls are stand-ins that write a log, one letter for each call:
 *
 *   D kw_driver_unregister_range()   C kw_dev_cb_purge()   S kw_shell_purge()   T kw_timer_purge_range()
 *   G kw_trig_purge_range()
 *   W kw_work_purge_range()          H kw_thread_scan_range()                   z kw_thread_sleep()
 *   x exit() of the module           R kw_dev_purge()      F kw_fs_purge()      L kw_log_purge_range()
 *   P kw_sup_purge_range()          f the block is freed
 *   s kw_arch_code_sync()            i init() of the module
 *
 * One pass over a module is PDCSTGWH. The block is freed after two passes in a row that found nothing alive.
 * 언로드할 때 로더가 어떤 함수를 어느 범위에 몇 번, 어떤 모듈 상태에서 호출하는지 순서를 검사한다. 로더는 모든 옵션을 켠 원본
 * 그대로이며 호출 대상은 호출마다 한 글자씩 기록하는 대체 구현이다. D는 kw_driver_unregister_range(), C는 kw_dev_cb_purge(),
 * S는 kw_shell_purge(), T는 kw_timer_purge_range(), G는 kw_trig_purge_range(), W는 kw_work_purge_range(), H는
 * kw_thread_scan_range(), z는 kw_thread_sleep(), x는 모듈의 exit(), R은 kw_dev_purge(), F는 kw_fs_purge(), L은
 * kw_log_purge_range(), P는 kw_sup_purge_range(), f는 블록 해제, s는 kw_arch_code_sync(), i는 모듈의 init()이다. 모듈을 한 번
 * 순회하면 PDCSTGWH다. 두 번 연속 순회해 살아 있는 것이 없으면 블록을 해제한다. */
#include "loader_stubs.h"
#include <kw/crc.h>
#include <kw/device.h>
#include <kw/kw_export.h>
#include <kw/kw_fs.h>
#include <kw/kw_shell.h>
#include <kw/kw_trig.h>
#include <kw/kw_work.h>
#include <kw/log.h>
#include <kw/supervise.h>

static int checks, failures;
#define CHECK(cond) do { \
        checks++; \
        if (!(cond)) { \
            failures++; \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

const kw_export_t kw_export_table[] = { { 0, NULL } };
const uint32_t kw_export_count = 0;

#define PASS "PDCSTGWH"
#define TICKS KW_MS(KW_CFG_MOD_KILL_WAIT_MS)

static char calls[16u + 8u * 1100u];
static uint32_t ncalls;
static uintptr_t block, block_end;              /* the one module of these tests / 이 테스트들의 유일한 모듈 */
static int unregisters;                         /* number of the D that is refused, 0: none / 거부할 D의 순번이다. 0이면 없다 */
static uint32_t busy_c, busy_g, busy_w, busy_h; /* passes in which C, G, W, H report something alive
                                                 * C, G, W, H가 살아 있는 항목을 보고하는 순회 */

static void note(char c)
{
    if (stub_locked)
        stub_fail("a call out of the loader with the registry locked");
    if (ncalls < sizeof(calls) - 1u)
        calls[ncalls++] = c;
}

/* A purge function: the range is the block of the module, whose identity the loader still knows.
 * 정리 함수에 전달된 범위는 모듈의 블록이며 로더는 아직 이 모듈을 식별할 수 있다. */
static void purge_call(char c, uintptr_t lo, uintptr_t hi)
{
    note(c);
    if (lo != block || hi != block_end)
        stub_fail("a wrong range");
    if (kw_mod_base((const void *)lo) != (const void *)lo || kw_mod_base((const void *)(hi - 1u)) != (const void *)lo)
        stub_fail("kw_mod_base() does not know the module during its unload");
}

static uint32_t alive(uint32_t *passes)
{
    return *passes ? (*passes)--, 1u : 0u;
}

int kw_driver_unregister_range(const void *lo, const void *hi)
{
    purge_call('D', (uintptr_t)lo, (uintptr_t)hi);
    return unregisters && --unregisters == 0 ? KW_EBUSY : KW_OK;
}
uint32_t kw_sup_purge_range(uintptr_t lo, uintptr_t hi) { purge_call('P', lo, hi); return 1; }
uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi) { purge_call('C', lo, hi); return alive(&busy_c); }
void kw_shell_purge(uintptr_t lo, uintptr_t hi) { purge_call('S', lo, hi); }
uint32_t kw_timer_purge_range(uintptr_t lo, uintptr_t hi) { purge_call('T', lo, hi); return 3; }       /* stopped, not alive
     * 중지돼 더는 살아 있지 않다 */
int kw_trig_purge_range(uintptr_t lo, uintptr_t hi) { purge_call('G', lo, hi); return alive(&busy_g) ? -1 : 2; }
int kw_work_purge_range(uintptr_t lo, uintptr_t hi) { purge_call('W', lo, hi); return alive(&busy_w) ? -1 : 2; }
uint32_t kw_thread_scan_range(uintptr_t lo, uintptr_t hi, uint32_t flags)
{
    purge_call('H', lo, hi);
    CHECK(flags == 1u);
    return alive(&busy_h);
}
uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi) { purge_call('R', lo, hi); return 1; }
uint32_t kw_fs_purge(uintptr_t lo, uintptr_t hi) { purge_call('F', lo, hi); return 1; }
void kw_log_purge_range(uintptr_t lo, uintptr_t hi) { purge_call('L', lo, hi); }
void kw_arch_code_sync(const void *addr, uint32_t len) { (void)addr; note('s'); CHECK(len == 16u); }
int kw_thread_sleep(uint32_t ticks) { note('z'); CHECK(ticks == 1u); return KW_OK; }

void kw_heap_free(kw_heap_t *h, void *p)
{
    (void)h;
    if (p) {
        note('f');
        CHECK(kw_mod_base(p) == NULL);          /* no longer listed / 목록에서 빠졌다 */
    }
    stub_heap_free(p);
}

static void set_block(const void *addr)
{
    kw_mod_status_t st;

    if (kw_mod_list(&st, 1) != 1)
        stub_fail("no module is listed");
    block = (uintptr_t)kw_mod_base(addr ? addr : st.base);
    block_end = block + st.size;
}

static int init_result;
static int m_init(void) { note('i'); set_block(NULL); return init_result; }
static void m_exit(void) { note('x'); CHECK(kw_mod_base((const void *)block) == (const void *)block); }
uintptr_t kw_mod_host_fn(uint32_t index);
uintptr_t kw_mod_host_fn(uint32_t index) { return index ? (uintptr_t)m_exit : (uintptr_t)m_init; }

/* Loads the module "m"; a program is not started by the stand-in.
 * 모듈 "m"을 로드한다. 대체 구현은 프로그램을 시작하지 않는다. */
static int load(int type)
{
    uint8_t f[24 + 16 + 16 + 4];
    kw_mod_header_t h;
    uint32_t crc;

    memset(f, 0, sizeof(f));
    memset(&h, 0, sizeof(h));
    h.magic[0] = 'K';
    h.magic[1] = 'W';
    h.abi = KW_MOD_ABI;
    h.cpu = KW_CPU_KIND_HOST;
    h.image_words = h.text_words = 4;
    h.exit = type == KW_MOD_DRIVER ? 1u : KW_MOD_NO_EXIT;
    h.type = (uint8_t)type;
    h.align = 3;
    h.stack_words = type == KW_MOD_APP ? 256 : 0;
    memcpy(f, &h, sizeof(h));
    f[24] = 'm';
    crc = kw_crc32(0, f, sizeof(f) - 4u);
    memcpy(f + sizeof(f) - 4u, &crc, 4);
    ncalls = 0;
    return kw_mod_load(f, sizeof(f), 0, NULL);
}

static int unload(void)
{
    set_block(NULL);
    ncalls = 0;
    return kw_mod_unload("m");
}

static int called(const char *want)
{
    calls[ncalls] = 0;
    if (strcmp(calls, want) == 0)
        return 1;
    printf("  calls: %.200s\n", calls);
    return 0;
}

static int state(void)
{
    kw_mod_status_t st;

    return kw_mod_list(&st, 1) ? st.state : 0;
}

/* n passes that end with a sleep, then the tail.
 * sleep으로 끝나는 순회 n회 후 마지막 처리를 한다. */
static const char *repeated(const char *front, uint32_t n, const char *tail)
{
    static char text[sizeof(calls)];

    strcpy(text, front);
    while (n--)
        strcat(text, PASS "z");
    return strcat(text, tail);
}

int main(void)
{
    uint32_t *source[] = { &busy_c, &busy_g, &busy_w, &busy_h }, i;

    (void)kw_mod_init(NULL, STUB_HEAP_MAX);

    /* a driver: its device drivers go before exit(), which is the last chance to refuse; the references and files last
     * 드라이버의 경우 거부할 마지막 기회인 exit()보다 먼저 장치 드라이버를 제거하고 참조와 파일은 마지막에 정리한다 */
    CHECK(load(KW_MOD_DRIVER) == KW_OK && called("si") && state() == KW_MOD_STATE_LIVE);
    CHECK(unload() == KW_OK && called("Dx" PASS PASS "RFPLf") && stub_live == 0);
    /* a device is in use: nothing else has happened
     * 사용 중인 장치가 있어 다른 처리는 하지 않았다 */
    CHECK(load(KW_MOD_DRIVER) == KW_OK);
    unregisters = 1;
    CHECK(unload() == KW_EBUSY && called("D") && state() == KW_MOD_STATE_LIVE);
    CHECK(unload() == KW_OK && called("Dx" PASS PASS "RFPLf"));
    /* a program has no exit()
     * 프로그램에는 exit()가 없다 */
    CHECK(load(KW_MOD_APP) == KW_OK && called("s"));
    CHECK(unload() == KW_OK && called("D" PASS PASS "RFPLf") && stub_live == 0);

    /* each thing that may be alive starts the count of the two clean passes again
     * 살아 있을 수 있는 항목이 나올 때마다 두 번 연속 깨끗한 순회를 처음부터 다시 센다 */
    for (i = 0; i < sizeof(source) / sizeof(source[0]); i++) {
        CHECK(load(KW_MOD_DRIVER) == KW_OK);
        *source[i] = 2;
        CHECK(unload() == KW_OK && called("Dx" PASS "z" PASS "z" PASS PASS "RFPLf") && stub_live == 0);
    }
    CHECK(load(KW_MOD_DRIVER) == KW_OK);
    unregisters = 2;                            /* a driver that was registered again, by exit() for example
                                                 * exit() 등에서 다시 등록한 드라이버 */
    CHECK(unload() == KW_OK && called("Dx" PASS "z" PASS PASS "RFPLf"));
    CHECK(load(KW_MOD_DRIVER) == KW_OK);
    unregisters = 3;                            /* a clean pass in between does not count
                                                 * 도중에 한 번만 깨끗한 순회는 세지 않는다 */
    CHECK(unload() == KW_OK && called("Dx" PASS PASS "z" PASS PASS "RFPLf"));

    /* the time is up: the block and everything in it are kept, and exit() is not called again
     * 시간이 다 되면 블록과 그 안의 모든 것을 유지하고 exit()는 다시 호출하지 않는다 */
    CHECK(load(KW_MOD_DRIVER) == KW_OK);
    busy_h = TICKS + 2u;
    CHECK(unload() == KW_ETIMEOUT && called(repeated("Dx", TICKS, PASS)) && state() == KW_MOD_STATE_STUCK && stub_live == 1);
    ncalls = 0;
    kw_mod_reap();                              /* one try, without waiting / 기다리지 않고 한 번 시도한다 */
    CHECK(called(PASS) && state() == KW_MOD_STATE_STUCK && busy_h == 0);
    ncalls = 0;
    kw_mod_reap();
    CHECK(called(PASS PASS "RFPLf") && state() == 0 && stub_live == 0);
    CHECK(load(KW_MOD_DRIVER) == KW_OK);
    busy_w = TICKS + 1u;
    CHECK(unload() == KW_ETIMEOUT && state() == KW_MOD_STATE_STUCK);
    CHECK(unload() == KW_OK && called(PASS PASS "RFPLf"));

    /* a failed init(): the same without exit()
     * init() 실패 시에는 exit() 호출만 빠지고 나머지는 같다 */
    init_result = -5;
    CHECK(load(KW_MOD_DRIVER) == -5 && called("si" PASS PASS "RFPLf") && state() == 0 && stub_live == 0);
    init_result = 1;
    CHECK(load(KW_MOD_DRIVER) == KW_EINVAL && called("si" PASS PASS "RFPLf"));
    init_result = -5;
    busy_c = 1;
    CHECK(load(KW_MOD_DRIVER) == -5 && called("si" PASS "z" PASS PASS "RFPLf") && stub_live == 0);
    init_result = 0;

    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

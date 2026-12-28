/* The module loader on the kernel, the driver core, the file system and the shell of the simulation.
 *
 * A module file is made in memory. Its image holds no code of the host: `entry` and `exit` are indices into code[], which
 * kw_mod_host_fn() returns. What a module would have in its .bss lies behind its image, in the block of the loader, so
 * the purges find it by its address as on a chip. Every test ends with all memory of the loader free again.
 * 시뮬레이션의 커널, 드라이버 코어, 파일 시스템, 셸을 사용한 모듈 로더 테스트다. 모듈 파일은 메모리에서 만든다. 이미지에는
 * 호스트 코드가 없으며 `entry`와 `exit`는 kw_mod_host_fn()이 반환할 code[] 항목의 인덱스다. 모듈의 .bss에 들어갈 내용은 로더
 * 블록에서 이미지 뒤에 놓는다. 따라서 실제 칩에서처럼 정리할 때 주소로 찾는다. 각 테스트가 끝나면 로더의 모든 메모리가 다시
 * 해제된다. */
#include <unistd.h>
#include "kw_test.h"
#include "kw_sim.h"
#include "devicetree_generated.h"
#include <kw/crc.h>
#include <kw/device.h>
#include <kw/dtcfg/moddev.h>
#include <kw/kw_arch.h>
#include <kw/kw_export.h>
#include <kw/kw_fs.h>
#include <kw/kw_module.h>
#include <kw/kw_shell.h>
#include <kw/kw_work.h>

#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)
#define COUNT(x)  (void)__atomic_add_fetch(&(x), 1, __ATOMIC_SEQ_CST)
/* Looks once per tick; a loader with a defect fails here instead of running into the time limit.
 * 틱마다 한 번 확인한다. 로더에 결함이 있으면 시간 제한에 걸리기 전에 여기서 실패한다. */
#define AWAIT(cond) do { \
        uint32_t left_ = 20000u; \
        while (!(cond) && left_--) \
            (void)kw_thread_sleep(1); \
        CHECK(cond); \
    } while (0)

/* ---- what the loader gets from outside ---------------------------------------
 * 로더가 외부에서 받는 것 */
const kw_export_t kw_export_table[] = {
    { 0x11u, (void *)0x1000 }, { 0x2223u, (void *)0x2001 }, { 0x80000001u, (void *)0x3000 }
};
const uint32_t kw_export_count = 3;

static const void *sync_addr;
static uint32_t sync_len, syncs;
void kw_arch_code_sync(const void *addr, uint32_t len)
{
    sync_addr = addr;
    sync_len = len;
    syncs++;
}

/* ---- files -------------------------------------------------------------------
 * 파일 */
#define IMAGE_WORDS 16u
#define FILE_SIZE   (KW_MOD_HDR_SIZE + KW_MOD_NAME_LEN + 4u * IMAGE_WORDS + 4u)      /* without units / 단위 없음 */
static uint8_t f1[512], f2[512];

/* Put the CRC behind the first n bytes. Returns the size of the file.
 * 처음 n바이트 뒤에 CRC를 넣고 파일 크기를 반환한다. */
static uint32_t seal(uint8_t *f, uint32_t n)
{
    uint32_t crc = kw_crc32(0, f, n);

    memcpy(f + n, &crc, 4);
    return n + 4u;
}

/* exit_fn < 0: none. A program gets 16 KB of stack and priority 12.
 * exit_fn < 0이면 없다. 프로그램에는 스택 16 KB와 우선순위 12를 준다. */
static kw_mod_header_t header(int type, int entry, int exit_fn, uint32_t bss_words)
{
    kw_mod_header_t h;

    memset(&h, 0, sizeof(h));
    h.magic[0] = 'K';
    h.magic[1] = 'W';
    h.abi = KW_MOD_ABI;
    h.cpu = KW_CPU_KIND_HOST;
    h.image_words = h.text_words = IMAGE_WORDS;
    h.bss_words = (uint16_t)bss_words;
    h.entry = (uint16_t)entry;
    h.exit = exit_fn < 0 ? KW_MOD_NO_EXIT : (uint16_t)exit_fn;
    h.type = (uint8_t)type;
    h.version = 1;
    h.align = 3;
    if (type == KW_MOD_APP) {
        h.stack_words = 4096;
        h.prio = 12;
    }
    return h;
}

/* words, units: may be NULL, then zeros and none.
 * words와 units는 NULL일 수 있다. 그러면 워드는 0으로 채우고 단위는 없다. */
static uint32_t put(uint8_t *f, const kw_mod_header_t *h, const char *name, const uint32_t *words, const uint16_t *units)
{
    uint32_t n = KW_MOD_HDR_SIZE;

    memcpy(f, h, n);
    memset(f + n, 0, KW_MOD_NAME_LEN + 4u * h->image_words);
    strncpy((char *)f + n, name, KW_MOD_NAME_LEN - 1);
    n += KW_MOD_NAME_LEN;
    if (words)
        memcpy(f + n, words, 4u * h->image_words);
    n += 4u * h->image_words;
    if (units)
        memcpy(f + n, units, 2u * h->unit_count);
    return seal(f, n + 2u * h->unit_count);
}

static uint32_t make(uint8_t *f, const char *name, int type, int entry, int exit_fn, uint32_t bss_words)
{
    kw_mod_header_t h = header(type, entry, exit_fn, bss_words);

    return put(f, &h, name, NULL, NULL);
}

/* ---- the loader, as the tests use it -----------------------------------------
 * 테스트에서 사용하는 로더 */
static uint8_t arena[200000] __attribute__((aligned(32)));
static uint32_t free0;                                  /* bytes free without any module
                                                         * 모듈이 하나도 없을 때의 여유 바이트 수 */

#define ALL_FREE() CHECK(kw_mod_free_bytes() == free0)

/* State of the module `name`, 0: not listed. out: may be NULL.
 * `name` 모듈의 상태다. 0이면 목록에 없다. out은 NULL이어도 된다. */
static int state(const char *name, kw_mod_status_t *out)
{
    kw_mod_status_t st[16];
    uint32_t n = kw_mod_list(st, 16), i;

    for (i = 0; i < n; i++)
        if (strcmp(st[i].name, name) == 0) {
            if (out)
                *out = st[i];
            return st[i].state;
        }
    return 0;
}

/* A load in pieces of `chunk` bytes. miss: may be NULL.
 * `chunk`바이트씩 나눠 로드한다. miss는 NULL이어도 된다. */
static int load(const uint8_t *f, uint32_t n, uint32_t flags, uint32_t chunk, uint32_t *miss)
{
    kw_mod_loader_t ld;
    uint32_t pos;
    int r;

    kw_mod_load_begin(&ld);
    for (pos = 0; pos < n; pos += chunk)
        (void)kw_mod_load_write(&ld, f + pos, n - pos < chunk ? n - pos : chunk);
    r = kw_mod_load_end(&ld, flags, 0, NULL);
    if (miss)
        *miss = ld.miss;
    if (ld.mod || !ld.error || kw_mod_load_write(&ld, f, 1) == KW_OK)
        CHECK(!"the loader object is used up after kw_mod_load_end()");
    return r;
}

static int load_file1(uint32_t n) { return kw_mod_load(f1, n, 0, NULL); }

/* .bss of the newest module: of the one whose init() or main() asks, as long as no other one is loaded meanwhile.
 * 가장 최근에 로드한 모듈의 .bss다. 그 사이 다른 모듈이 로드되지 않으면 요청한 init() 또는 main()이 속한 모듈의 영역이다. */
static void *own(void)
{
    kw_mod_status_t st;

    return kw_mod_list(&st, 1) ? (uint8_t *)st.base + 4u * IMAGE_WORDS : NULL;
}

/* ---- code of the modules ------------------------------------------------------
 * 모듈 코드 */
static int inits, exits, slow, quit, runs, held, timer_runs, work_runs, work_hold, cmd_runs, cmd_hold, late, gone;
static int seen_argc;
static char seen[256];
static kw_mutex_t fw_mutex;

static int d_ok(void) { COUNT(inits); return 0; }
static void d_exit(void) { COUNT(exits); }
static int d_error(void) { COUNT(inits); return -5; }
static int d_positive(void) { COUNT(inits); return 7; }
static int d_slow(void) { PUT(slow, 1); (void)kw_thread_sleep(60); PUT(slow, 0); return 0; }

/* A module cannot unload or pin itself while it starts, and it is known by its address already.
 * 모듈이 시작되는 동안 자신의 언로드나 고정은 불가능하지만 주소로 이미 식별할 수 있다. */
static int d_self(void)
{
    kw_mod_status_t st;

    CHECK(kw_mod_unload("self") == KW_EBUSY && kw_mod_ref(own(), 1) == KW_EBUSY);
    CHECK(kw_mod_list(&st, 1) == 1 && st.state == KW_MOD_STATE_BUSY && kw_mod_base(own()) == kw_mod_base(st.base));
    CHECK(kw_mod_base(own()) != NULL && (uintptr_t)kw_mod_base(own()) % 8u == 0);
    return 0;
}

static const void *self_block;                          /* set by the test / 테스트가 설정한다 */
static void d_self_exit(void) { CHECK(kw_mod_base(self_block) == self_block); COUNT(exits); }

static int a_args(int argc, char **argv)
{
    int i;

    seen_argc = argc;
    seen[0] = 0;
    for (i = 0; i < argc; i++) {
        strcat(seen, argv[i]);
        strcat(seen, "|");
    }
    return argv[argc] == NULL && ((uintptr_t)argv & 7u) == 0 ? 42 : -1;
}

static int a_thread_exit(int argc, char **argv) { (void)argc; (void)argv; kw_thread_exit(); return 0; }
static int a_exit9(int argc, char **argv) { (void)argc; (void)argv; kw_mod_exit(9); return 0; }
static int a_sleep(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    for (;;)
        (void)kw_thread_sleep(5);
}

static int a_self(int argc, char **argv)
{
    (void)argc;
    (void)kw_thread_sleep(3);
    return kw_mod_unload(argv[0]) == KW_EINVAL && kw_mod_wait(argv[0], NULL, 5) == KW_EINVAL ? 3 : 4;
}

/* A second thread in the memory of the module.
 * 모듈 메모리에 있는 두 번째 스레드. */
static void second_start(void (*fn)(void *), uint8_t prio)
{
    uint8_t *b = (uint8_t *)own();

    CHECK(kw_thread_create((kw_thread_t *)(void *)b, "second", fn, NULL, b + 512, 2048, prio, KW_AFFINITY_ANY) == KW_OK);
}
#define SECOND_WORDS 1024u                              /* .bss for it / 이 스레드용 .bss */
#define PROBE_TICKS  (KW_MS(KW_CFG_MOD_KILL_WAIT_MS) + 100u)

static void counter(void *arg)
{
    (void)arg;
    while (!GET(quit)) {
        COUNT(runs);
        (void)kw_thread_sleep(1);
    }
}

static int a_second(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    second_start(counter, 11);
    AWAIT(GET(runs) > 0);
    return 1;
}

/* Holds a mutex of the firmware until `quit`, then sleeps for ever.
 * `quit`까지 펌웨어의 mutex를 잡고 있다가 무기한 잔다. */
static void holder(void *arg)
{
    (void)arg;
    (void)kw_mutex_lock(&fw_mutex, KW_FOREVER);
    while (!GET(quit)) {
        PUT(held, 1);
        (void)kw_thread_sleep(1);
    }
    PUT(held, 0);
    (void)kw_mutex_unlock(&fw_mutex);
    for (;;)
        (void)kw_thread_sleep(5);
}

static int a_holder(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    second_start(holder, 9);
    AWAIT(GET(held));
    return 2;
}

/* Its second thread outlives main() and does what every load does.
 * 두 번째 스레드는 main()이 끝나도 살아 있고 로드마다 하는 작업을 수행한다. */
static int reaper_go, reaper_back;
static void reaper(void *arg)
{
    (void)arg;
    while (!GET(reaper_go))
        (void)kw_thread_sleep(1);
    kw_mod_reap();
    PUT(reaper_back, 1);
    for (;;)
        (void)kw_thread_sleep(5);
}
static int a_reaper(int argc, char **argv) { (void)argc; (void)argv; second_start(reaper, 11); return 0; }

static void timer_fn(void *arg) { (void)arg; COUNT(timer_runs); }
static int d_timer(void)
{
    kw_timer_t *t = (kw_timer_t *)own();

    kw_timer_init(t, timer_fn, NULL);
    return kw_timer_start(t, 2, 2);
}

static void work_fn(kw_work_t *w)
{
    (void)w;
    COUNT(work_runs);
    while (GET(work_hold))
        (void)kw_thread_sleep(1);
}
static int d_work(void)
{
    kw_work_t *w = (kw_work_t *)own();

    kw_work_init(w, work_fn);
    return kw_work_submit(&kw_sys_workq, w) == 1 ? 0 : -1;
}

/* The usual polling driver: a delayed work item that schedules itself again; exit() cancels it.
 * 일반적인 폴링 드라이버다. 지연 작업이 스스로 다시 예약하며 exit()가 취소한다. */
static kw_dwork_t *poll_work;
static void poll_fn(kw_work_t *w)
{
    COUNT(work_runs);
    if (GET(gone)) {
        COUNT(late);                                    /* the memory of w is free / w의 메모리가 해제됐다 */
        return;
    }
    (void)kw_dwork_schedule(&kw_sys_workq, (kw_dwork_t *)(void *)w, 2);
}
static int d_poll(void)
{
    poll_work = (kw_dwork_t *)own();
    kw_dwork_init(poll_work, poll_fn);
    return kw_dwork_schedule(&kw_sys_workq, poll_work, 1) >= 0 ? 0 : -1;
}
static void d_poll_exit(void) { (void)kw_dwork_cancel(poll_work); }

/* A work queue of its own: object, item and stack in .bss.
 * 객체, 항목, 스택을 .bss에 둔 자체 작업 큐. */
#define QUEUE_WORDS 2048u
static int d_queue(void)
{
    uint8_t *b = (uint8_t *)own();
    kw_workq_t *q = (kw_workq_t *)(void *)b;
    kw_work_t *w = (kw_work_t *)(void *)(b + 1024);
    int r = kw_workq_start(q, "modq", b + 2048, 4096, 11, KW_AFFINITY_ANY);

    kw_work_init(w, work_fn);
    return r != KW_OK ? r : kw_work_submit(q, w) == 1 ? 0 : -1;
}
static int d_fill(void) { memset(own(), 0x5A, 4u * QUEUE_WORDS); return 0; }

static int cmd_fn(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    (void)argc;
    (void)argv;
    COUNT(cmd_runs);
    while (GET(cmd_hold))
        (void)kw_thread_sleep(1);
    return 5;
}
static int d_command(void)
{
    kw_shell_cmd_t *c = (kw_shell_cmd_t *)own();

    c->name = "modcmd";
    c->help = "h";
    c->fn = cmd_fn;
    return kw_shell_register(c);
}
static int d_command_fails(void) { return d_command() == KW_OK ? -9 : -10; }

/* A device driver. The log shows the order of the calls at the unload.
 * 장치 드라이버다. 로그에서 언로드 시 호출 순서를 확인한다. */
static char order[16];
static void note(char c) { size_t n = strlen(order); if (n < sizeof(order) - 1) order[n] = c; }
static int dev_probe(const struct kw_device *dev) { (void)dev; note('p'); return KW_OK; }
static void dev_remove(const struct kw_device *dev) { (void)dev; note('r'); }
static int d_driver(void)
{
    struct kw_driver *d = (struct kw_driver *)own();

    d->probe = dev_probe;
    d->remove = dev_remove;
    return kw_driver_register(d, KW_DT_COMPAT_MODDEV);
}
static void d_driver_exit(void) { note('x'); }

/* A program whose second thread registers a driver with a probe() that sleeps, longer than an unload waits.
 * 두 번째 스레드가 드라이버를 등록하는 프로그램이다. 그 드라이버의 probe()는 언로드 대기 시간보다 오래 잔다. */
static int slow_probe(const struct kw_device *dev) { (void)dev; note('p'); (void)kw_thread_sleep(PROBE_TICKS); note('P'); return KW_OK; }
static void registers(void *arg)
{
    struct kw_driver *d = (struct kw_driver *)(void *)((uint8_t *)own() + 3000);

    (void)arg;
    d->probe = slow_probe;
    d->remove = dev_remove;
    (void)kw_driver_register(d, KW_DT_COMPAT_MODDEV);
    for (;;)
        (void)kw_thread_sleep(10);
}
static int a_register(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    second_start(registers, 11);
    AWAIT(kw_dev_state(&kw_dev_mdev) == KW_DEV_STARTING);
    return 0;
}

/* Its second thread ends with a code of its own after main() has returned 5.
 * main()이 5를 반환한 뒤 두 번째 스레드가 자체 코드로 종료한다. */
static void ends_with_77(void *arg) { (void)arg; (void)kw_thread_sleep(5); COUNT(late); kw_mod_exit(77); }
static int a_code(int argc, char **argv) { (void)argc; (void)argv; second_start(ends_with_77, 11); return 5; }
static int d_driver_fails(void) { CHECK(d_driver() == KW_OK && kw_dev_get(&kw_dev_mdev) == KW_OK); return -5; }

/* A program that leaves a file and a directory open, both objects in its memory.
 * 파일과 디렉터리를 열어 둔 채 끝나는 프로그램이다. 두 객체 모두 자체 메모리에 있다. */
struct left { kw_file_t file; kw_dir_t dir; };
static int a_files(int argc, char **argv)
{
    struct left *l = (struct left *)own();

    (void)argc;
    (void)argv;
    if (kw_fs_open(kw_fs_root(), &l->file, "/left.txt", KW_FS_O_RDWR | KW_FS_O_CREAT) != KW_OK ||
        kw_fs_write(&l->file, "kept", 4) != 4 || kw_fs_opendir(kw_fs_root(), &l->dir, "/") != KW_OK)
        return 1;
    return 0;
}

/* main() runs, so the program is LIVE, wherever the thread is that loads it.
 * 로드하는 스레드가 어디에 있든 main()이 실행 중이므로 프로그램은 LIVE 상태다. */
static int a_live(int argc, char **argv)
{
    kw_mod_status_t st;
    int r;

    (void)argc;
    (void)argv;
    if (kw_mod_list(&st, 1) != 1 || st.state != KW_MOD_STATE_LIVE)
        return 7;
    r = kw_mod_ref(st.base, 1);
    return r == KW_OK && kw_mod_ref(st.base, -1) == KW_OK ? 6 : 8;
}

enum {
    D_OK, D_EXIT, D_ERROR, D_POSITIVE, D_SLOW, D_SELF, D_SELF_EXIT, D_TIMER, D_WORK, D_POLL, D_POLL_EXIT, D_QUEUE, D_FILL,
    D_COMMAND, D_COMMAND_FAILS, D_DRIVER, D_DRIVER_EXIT, D_DRIVER_FAILS,
    A_ARGS, A_THREAD_EXIT, A_EXIT9, A_SLEEP, A_SELF, A_SECOND, A_HOLDER, A_REAPER, A_FILES, A_REGISTER, A_CODE,
    A_LIVE,
    FUNCTIONS
};
#define FN(f) (uintptr_t)(f)
uintptr_t kw_mod_host_fn(uint32_t index);
uintptr_t kw_mod_host_fn(uint32_t index)
{
    const uintptr_t code[FUNCTIONS] = {
        [D_OK] = FN(d_ok), [D_EXIT] = FN(d_exit), [D_ERROR] = FN(d_error), [D_POSITIVE] = FN(d_positive), [D_SLOW] = FN(d_slow),
        [D_SELF] = FN(d_self), [D_SELF_EXIT] = FN(d_self_exit), [D_TIMER] = FN(d_timer), [D_WORK] = FN(d_work),
        [D_POLL] = FN(d_poll), [D_POLL_EXIT] = FN(d_poll_exit), [D_QUEUE] = FN(d_queue), [D_FILL] = FN(d_fill),
        [D_COMMAND] = FN(d_command), [D_COMMAND_FAILS] = FN(d_command_fails), [D_DRIVER] = FN(d_driver),
        [D_DRIVER_EXIT] = FN(d_driver_exit), [D_DRIVER_FAILS] = FN(d_driver_fails), [A_ARGS] = FN(a_args),
        [A_THREAD_EXIT] = FN(a_thread_exit), [A_EXIT9] = FN(a_exit9), [A_SLEEP] = FN(a_sleep), [A_SELF] = FN(a_self),
        [A_SECOND] = FN(a_second), [A_HOLDER] = FN(a_holder), [A_REAPER] = FN(a_reaper), [A_FILES] = FN(a_files),
        [A_REGISTER] = FN(a_register), [A_CODE] = FN(a_code),
        [A_LIVE] = FN(a_live),
    };

    return code[index];
}

/* A module of 16 image words: its number of code[] must be an offset / 2 inside them.
 * 이미지가 16워드인 모듈이다. code[] 번호는 그 범위 안의 오프셋 / 2여야 한다. */
_Static_assert(FUNCTIONS <= 2 * 16, "entry and exit lie in the image");

/* ---- helper threads ------------------------------------------------------------
 * 보조 스레드 */
static kw_thread_t helper;
static uint32_t helper_stack[1024];

static void help(void (*fn)(void *), void *arg, uint8_t prio)
{
    CHECK(kw_thread_create(&helper, "helper", fn, arg, helper_stack, sizeof(helper_stack), prio, KW_AFFINITY_ANY) == KW_OK);
}
static void helped(void) { CHECK(kw_thread_join(&helper, 20000) == KW_OK); }

static void slow_loader(void *result)
{
    *(int *)result = kw_mod_load(f2, make(f2, "slow", KW_MOD_DRIVER, D_SLOW, D_EXIT, 0), 0, NULL);
}

static void take_and_give(void *arg)
{
    (void)arg;
    if (kw_mutex_lock(&fw_mutex, KW_FOREVER) == KW_OK)
        (void)kw_mutex_unlock(&fw_mutex);
}

static uint32_t threads_named(const char *name, const kw_thread_t **t)
{
    kw_thread_info_t info[32];
    uint32_t n = kw_thread_list(info, 32), i, found = 0;

    for (i = 0; i < n; i++)
        if (strcmp(info[i].name, name) == 0) {
            found++;
            if (t)
                *t = info[i].thread;
        }
    return found;
}

/* ---- files that are refused, fix-ups --------------------------------------------
 * 거부되는 파일과 주소 보정 */
#define FIX_UNITS 9
static const uint16_t fix_units[FIX_UNITS] = { 0, 1, 0x8002, 3, 4, 0x8006, 7, 0x8008, 9 };
static const uint32_t fix_words[IMAGE_WORDS] = { 4, 8, 0x11, 12, 0xFFFFFFFC, 0x100, 0x2223, 4, 0x4444, 8 };

/* The file with two words replaced: index and value.
 * 파일의 워드 두 개를 인덱스와 값으로 지정해 교체한다. */
static uint32_t make_fix(uint32_t i1, uint32_t w1, uint32_t i2, uint32_t w2)
{
    kw_mod_header_t h = header(KW_MOD_DRIVER, D_OK, D_EXIT, 3);
    uint32_t words[IMAGE_WORDS];

    memcpy(words, fix_words, sizeof(words));
    words[i1] = w1;
    words[i2] = w2;
    h.unit_count = FIX_UNITS;
    return put(f1, &h, "fix", words, fix_units);
}

static void test_fixups(void)
{
    static const uint32_t chunks[] = { 1, 2, 3, 7, 64, sizeof(f1) };
    uint32_t n = make_fix(0, 4, 1, 8), i, miss;
    kw_mod_status_t s;

    for (i = 0; i < sizeof(chunks) / sizeof(chunks[0]); i++) {
        CHECK(load(f1, n, KW_MOD_COMMIT, chunks[i], &miss) == KW_OK && miss == 0);
        CHECK(state("fix", &s) == KW_MOD_STATE_LIVE);
        {
            const uint32_t *im = (const uint32_t *)s.base, b = (uint32_t)(uintptr_t)s.base;

            CHECK(im[0] == b + 4 && im[1] == b + 8);                        /* internal addresses / 내부 주소 */
            CHECK(im[2] == 0x1000 && im[3] == 0x100C && im[4] == 0xFFC);    /* an import and its addends / 임포트와 그 가산값 */
            CHECK(im[5] == 0x100);                                          /* no unit: as in the file
                 * 단위가 없으므로 파일 내용 그대로다 */
            CHECK(im[6] == 0x2001 && im[7] == 0x2005);
            CHECK(im[8] == 0 && im[9] == 8);                                /* a weak import that is missing
                 * 누락된 약한 임포트 */
            CHECK(im[16] == 0 && im[17] == 0 && im[18] == 0);               /* .bss / .bss 영역 */
        }
        CHECK(kw_mod_unload("fix") == KW_OK);
        ALL_FREE();
    }
    n = make_fix(8, 0x2222, 0, 4);                      /* a weak import that is there / 존재하는 약한 임포트 */
    CHECK(load(f1, n, KW_MOD_COMMIT, 64, NULL) == KW_OK && state("fix", &s));
    CHECK(((const uint32_t *)s.base)[8] == 0x2001 && ((const uint32_t *)s.base)[9] == 0x2009);
    CHECK(kw_mod_unload("fix") == KW_OK);
    ALL_FREE();
}

static void test_damaged_files(void)
{
    uint32_t n = make_fix(6, 0x7777, 8, 0x4445), i, miss, wrong = 0;
    int before = inits;
    kw_mod_loader_t ld;

    CHECK(load(f1, n, KW_MOD_COMMIT, 5, &miss) == KW_ENOSYM && miss == 0x7777);     /* the first one that is missing
         * 첫 번째 누락 항목 */
    ALL_FREE();
    f1[40 + 24] ^= 2;                                   /* damaged and with a missing import: the damage is reported
                                                         * 손상과 임포트 누락이 겹치면 손상을 보고한다 */
    CHECK(load(f1, n, KW_MOD_COMMIT, 64, NULL) == KW_ENOEXEC);

    n = make_fix(0, 4, 1, 8);
    for (i = 0; i < 8u * n; i++) {                      /* every bit / 모든 비트 */
        int r;

        f1[i / 8u] ^= (uint8_t)(1u << i % 8u);
        r = load(f1, n, KW_MOD_COMMIT, 64, NULL);
        f1[i / 8u] ^= (uint8_t)(1u << i % 8u);
        if (r != KW_ENOEXEC && r != KW_EVERSION && r != KW_ENOMEM) {
            printf("  bit %u: %d\n", (unsigned)i, r);
            wrong++;
        }
    }
    CHECK(wrong == 0);
    for (i = 0; i < n; i++)                             /* every length but the right one / 올바른 길이를 제외한 모든 길이 */
        if (load(f1, i, KW_MOD_COMMIT, 16, NULL) != KW_ENOEXEC)
            wrong++;
    CHECK(wrong == 0);
    f1[n] = 0;
    CHECK(load(f1, n + 1u, KW_MOD_COMMIT, 64, NULL) == KW_ENOEXEC);
    CHECK(load(f1, n, 0, 64, NULL) == KW_EINVAL);       /* abandoned / 중도 포기 */
    ALL_FREE();

    {   /* a unit behind the image / 이미지 뒤에 있는 단위 */
        kw_mod_header_t h = header(KW_MOD_DRIVER, D_OK, D_EXIT, 3);
        uint16_t u[2] = { 0, IMAGE_WORDS };

        h.unit_count = 2;
        CHECK(load(f1, put(f1, &h, "fix", NULL, u), KW_MOD_COMMIT, 64, NULL) == KW_ENOEXEC);
        u[1] = 0xFFFF;
        CHECK(load(f1, put(f1, &h, "fix", NULL, u), KW_MOD_COMMIT, 64, NULL) == KW_ENOEXEC);
    }
    kw_mod_load_begin(&ld);
    CHECK(kw_mod_load_end(&ld, KW_MOD_COMMIT, 0, NULL) == KW_ENOEXEC);              /* nothing at all / 아무것도 없다 */
    CHECK(inits == before);                             /* nothing of all this has run / 이 중 실행된 것은 하나도 없다 */
    ALL_FREE();
}

static void test_header_fields(void)
{
    static const struct { uint32_t off, size, value; int type, result; } t[] = {
        { 0, 1, 'X', KW_MOD_DRIVER, KW_ENOEXEC }, { 1, 1, 'X', KW_MOD_DRIVER, KW_ENOEXEC },
        { 2, 1, KW_MOD_ABI + 1u, KW_MOD_DRIVER, KW_EVERSION }, { 3, 1, KW_CPU_KIND_CM0, KW_MOD_DRIVER, KW_EVERSION },
        { 23, 1, 1, KW_MOD_DRIVER, KW_EVERSION }, { 23, 1, 0x80, KW_MOD_DRIVER, KW_EVERSION },
        { 4, 2, 0, KW_MOD_DRIVER, KW_ENOEXEC }, { 4, 2, 0x8001, KW_MOD_DRIVER, KW_ENOEXEC },         /* image_words
             * image_words 필드 */
        { 4, 2, 0xFFFF, KW_MOD_DRIVER, KW_ENOEXEC },
        { 6, 2, IMAGE_WORDS + 1u, KW_MOD_DRIVER, KW_ENOEXEC }, { 6, 2, 0, KW_MOD_DRIVER, KW_ENOEXEC },   /* text_words
             * text_words 필드 */
        { 8, 2, 0xFFFF, KW_MOD_DRIVER, KW_ENOMEM },                                                  /* bss_words
             * bss_words 필드 */
        { 10, 2, 1, KW_MOD_DRIVER, KW_ENOEXEC }, { 10, 2, 0xFFFF, KW_MOD_DRIVER, KW_ENOEXEC },       /* unit_count
             * unit_count 필드 */
        { 12, 2, 2u * IMAGE_WORDS, KW_MOD_DRIVER, KW_ENOEXEC }, { 12, 2, 0xFFFF, KW_MOD_APP, KW_ENOEXEC },   /* entry
             * entry 필드 */
        { 14, 2, 2u * IMAGE_WORDS, KW_MOD_DRIVER, KW_ENOEXEC }, { 14, 2, 0xFFFE, KW_MOD_DRIVER, KW_ENOEXEC },    /* exit
             * exit 필드 */
        { 16, 2, 60, KW_MOD_APP, KW_ENOEXEC }, { 16, 2, 66, KW_MOD_APP, KW_ENOEXEC },                /* stack_words
             * stack_words 필드 */
        { 16, 2, 0, KW_MOD_APP, KW_ENOEXEC }, { 16, 2, 0xFFFC, KW_MOD_APP, KW_ENOMEM },
        { 18, 1, 0, KW_MOD_DRIVER, KW_ENOEXEC }, { 18, 1, 3, KW_MOD_DRIVER, KW_ENOEXEC },            /* type / type 필드 */
        { 19, 1, KW_CFG_PRIO_LEVELS, KW_MOD_APP, KW_EINVAL }, { 19, 1, 254, KW_MOD_APP, KW_EINVAL },     /* prio / prio 필드 */
        { 22, 1, 2, KW_MOD_DRIVER, KW_ENOEXEC }, { 22, 1, 6, KW_MOD_DRIVER, KW_ENOEXEC },            /* align / align 필드 */
        { 22, 1, 255, KW_MOD_DRIVER, KW_ENOEXEC },
        { 24, 1, 0, KW_MOD_DRIVER, KW_ENOEXEC }, { 39, 1, 'x', KW_MOD_DRIVER, KW_ENOEXEC },          /* name / name 필드 */
    };
    kw_mod_status_t s;
    uint32_t i;

    for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        int app = t[i].type == KW_MOD_APP, r;

        (void)make(f1, "hdr", t[i].type, app ? A_ARGS : D_OK, app ? -1 : D_EXIT, 0);
        memcpy(f1 + t[i].off, &t[i].value, t[i].size);
        r = load(f1, seal(f1, FILE_SIZE - 4u), KW_MOD_COMMIT, 64, NULL);
        if (r != t[i].result) {
            printf("  byte %u = %u: %d\n", (unsigned)t[i].off, (unsigned)t[i].value, r);
            CHECK(!"result for a field of the header");
        }
    }
    ALL_FREE();
    for (i = 3; i <= 5; i++) {
        (void)make(f1, "align", KW_MOD_DRIVER, D_OK, D_EXIT, 1);
        f1[22] = (uint8_t)i;
        CHECK(load_file1(seal(f1, FILE_SIZE - 4u)) == KW_OK && state("align", &s) == KW_MOD_STATE_LIVE);
        CHECK(((uintptr_t)s.base & ((1u << i) - 1u)) == 0 && kw_mod_unload("align") == KW_OK);
    }
    (void)make(f1, "align", KW_MOD_APP, A_SLEEP, -1, 1);
    f1[22] = 5;
    f1[19] = KW_MOD_PRIO_DEFAULT;
    CHECK(load_file1(seal(f1, FILE_SIZE - 4u)) == KW_OK && state("align", &s) == KW_MOD_STATE_LIVE);
    CHECK(((uintptr_t)s.base & 31u) == 0);
    {
        const kw_thread_t *app = NULL;

        CHECK(threads_named("align", &app) == 1 && app != NULL && app->base_prio == KW_PRIO_LOWEST - 2);
    }
    CHECK(kw_mod_unload("align") == KW_OK);
    ALL_FREE();
}

/* ---- drivers, programs -----------------------------------------------------------
 * 드라이버와 프로그램 */
static void test_drivers(void)
{
    uint32_t n = make(f1, "drv", KW_MOD_DRIVER, D_OK, D_EXIT, 9);
    int i0 = inits, x0 = exits;
    kw_mod_status_t s;

    syncs = 0;
    CHECK(load_file1(n) == KW_OK && inits == i0 + 1);
    CHECK(state("drv", &s) == KW_MOD_STATE_LIVE && s.type == KW_MOD_DRIVER && s.version == 1 && s.refs == 0);
    CHECK(syncs == 1 && sync_addr == s.base && sync_len == 4u * IMAGE_WORDS && ((uintptr_t)s.base & 7u) == 0);
    CHECK(load_file1(n) == KW_EEXIST && inits == i0 + 1);
    CHECK(kw_mod_init(arena, sizeof(arena)) == KW_EBUSY);
    CHECK(kw_mod_unload("nobody") == KW_EINVAL);
    CHECK(kw_mod_unload("drv") == KW_OK && exits == x0 + 1 && !state("drv", NULL));
    ALL_FREE();

    n = make(f1, "bad", KW_MOD_DRIVER, D_ERROR, D_EXIT, 0);
    CHECK(load_file1(n) == -5 && !state("bad", NULL));
    n = make(f1, "bad", KW_MOD_DRIVER, D_POSITIVE, D_EXIT, 0);
    CHECK(load_file1(n) == KW_EINVAL && !state("bad", NULL) && exits == x0 + 1);     /* exit() is not for a failed init()
         * init() 실패 시 exit()를 호출하지 않는다 */
    ALL_FREE();

    n = make(f1, "self", KW_MOD_DRIVER, D_SELF, D_SELF_EXIT, 4);
    CHECK(load_file1(n) == KW_OK && state("self", &s) == KW_MOD_STATE_LIVE);
    self_block = kw_mod_base(s.base);
    CHECK(kw_mod_unload("self") == KW_OK && exits == x0 + 2);
    CHECK(kw_mod_base(self_block) == NULL);             /* the block is gone / 블록이 사라졌다 */
    ALL_FREE();
}

static void test_programs(void)
{
    static char big[20000];
    char *av[] = { "x", "yy", "zzz" }, *bv[] = { big };
    uint32_t n = make(f1, "app", KW_MOD_APP, A_ARGS, -1, 0);
    kw_mod_status_t s;
    int code = 0, count;

    CHECK(kw_mod_load(f1, n, 3, av) == KW_OK && kw_mod_wait("app", &code, 2000) == KW_OK && code == 42);
    CHECK(seen_argc == 4 && strcmp(seen, "app|x|yy|zzz|") == 0);
    ALL_FREE();
    memset(big, 'q', sizeof(big) - 1u);
    CHECK(kw_mod_load(f1, n, 1, bv) == KW_EINVAL);      /* more than the stack / 스택보다 크다 */
    big[16384 - 128] = 0;
    CHECK(kw_mod_load(f1, n, 1, bv) == KW_EINVAL);      /* it would leave too little of it / 남을 스택이 너무 적다 */
    CHECK(kw_mod_load(f1, n, -1, NULL) == KW_EINVAL && kw_mod_load(f1, n, 2048, NULL) == KW_EINVAL);
    CHECK(kw_mod_load(f1, n, 0x7FFFFFFF, NULL) == KW_EINVAL);
    ALL_FREE();

    /* exit(9): the entry stays until somebody has read the code
     * exit(9) 후 누군가 코드를 읽을 때까지 항목이 남는다 */
    n = make(f1, "app", KW_MOD_APP, A_EXIT9, -1, 0);
    CHECK(load_file1(n) == KW_OK);
    AWAIT(state("app", &s) == KW_MOD_STATE_EXITED);
    kw_mod_reap();
    CHECK(state("app", &s) == KW_MOD_STATE_EXITED && s.exit_code == 9);
    CHECK(kw_mod_wait("app", &code, KW_NO_WAIT) == KW_OK && code == 9 && !state("app", NULL));
    ALL_FREE();
    /* detached: until the next reaper
     * 분리된 경우 다음 회수까지 남는다 */
    CHECK(load(f1, n, KW_MOD_COMMIT | KW_MOD_DETACH, 64, NULL) == KW_OK);
    AWAIT(state("app", NULL) == KW_MOD_STATE_EXITED);
    kw_mod_reap();
    CHECK(!state("app", NULL));
    ALL_FREE();
    /* a detached program that runs is not released
     * 실행 중인 분리 프로그램은 해제하지 않는다 */
    n = make(f1, "app", KW_MOD_APP, A_SLEEP, -1, 0);
    CHECK(load(f1, n, KW_MOD_COMMIT | KW_MOD_DETACH, 64, NULL) == KW_OK);
    kw_mod_reap();
    CHECK(state("app", NULL) == KW_MOD_STATE_LIVE && kw_mod_unload("app") == KW_OK);
    ALL_FREE();

    n = make(f1, "app", KW_MOD_APP, A_THREAD_EXIT, -1, 0);
    CHECK(load_file1(n) == KW_OK && kw_mod_wait("app", &code, 2000) == KW_OK && code == KW_MOD_KILLED);
    n = make(f1, "app", KW_MOD_APP, A_SELF, -1, 0);
    CHECK(load_file1(n) == KW_OK && kw_mod_wait("app", &code, 2000) == KW_OK && code == 3);
    ALL_FREE();

    /* a second thread ends with its program
     * 두 번째 스레드는 프로그램과 함께 끝난다 */
    PUT(runs, 0);
    PUT(quit, 0);
    n = make(f1, "two", KW_MOD_APP, A_SECOND, -1, SECOND_WORDS);
    CHECK(load_file1(n) == KW_OK && kw_mod_wait("two", &code, 2000) == KW_OK && code == 1);
    ALL_FREE();
    count = GET(runs);
    (void)kw_thread_sleep(10);
    CHECK(count > 0 && GET(runs) == count);

    /* the exit code is that of the main thread, whenever and however another one ends
     * 다른 스레드가 언제 어떻게 끝나든 종료 코드는 주 스레드의 값이다 */
    PUT(late, 0);
    n = make(f1, "app", KW_MOD_APP, A_CODE, -1, SECOND_WORDS);
    CHECK(load_file1(n) == KW_OK);
    AWAIT(GET(late) == 1);
    (void)kw_thread_sleep(10);
    CHECK(kw_mod_wait("app", &code, 2000) == KW_OK && code == 5);
    ALL_FREE();
}

/* A program that is more urgent than its loader, or that runs on another core at once: it finds itself loaded, and it stays
 * until the loader is done with it.
 * 로더보다 우선순위가 높거나 다른 코어에서 즉시 실행되는 프로그램이다. 시작할 때 이미 로드된 상태이고 로더가 처리를 끝낼
 * 때까지 남는다. */
static void live_loader(void *result) { *(int *)result = load_file1(make(f1, "app", KW_MOD_APP, A_LIVE, -1, 0)); }

static void test_live_at_main(void)
{
    int code, r, i, back;

    for (i = 0; i < 200 && !kw_test_failures; i++) {
        code = r = 99;
        help(live_loader, &r, 14);
        if (i & 1) {                    /* somebody else wants it gone in every moment of its start
                                         * 시작하는 매 순간 다른 쪽에서 제거를 요청한다 */
            do {
                if (NCORES == 1)
                    (void)kw_thread_sleep(1);           /* the loader is less urgent than this thread
                                                         * 로더의 우선순위가 이 스레드보다 낮다 */
                back = GET(r) != 99;                    /* before the attempt: that one must succeed then
                                                         * 시도 전이라면 그 시도는 성공해야 한다 */
                code = kw_mod_unload("app");
            } while (code != KW_OK && !back);
            CHECK(code == KW_OK);
            helped();
        } else {
            helped();
            CHECK(kw_mod_wait("app", &code, 2000) == KW_OK && code == 6);
        }
        CHECK(r == KW_OK && !state("app", NULL));
        ALL_FREE();
    }
}

/* A load takes memory and releases nothing; kw_mod_reap() before it makes room.
 * 로드는 메모리를 할당만 하고 해제하지 않는다. 그 전에 kw_mod_reap()으로 공간을 확보한다. */
static void test_reaping(void)
{
    uint32_t n, n2 = make(f2, "drv", KW_MOD_DRIVER, D_OK, D_EXIT, 3000);

    n = make(f1, "app", KW_MOD_APP, A_ARGS, -1, (free0 - 24000u) / 4u);
    CHECK(load(f1, n, KW_MOD_COMMIT | KW_MOD_DETACH, 64, NULL) == KW_OK);
    AWAIT(state("app", NULL) == KW_MOD_STATE_EXITED);
    CHECK(kw_mod_free_bytes() < 12000u);
    CHECK(load(f2, n2, KW_MOD_COMMIT, 64, NULL) == KW_ENOMEM && state("app", NULL) == KW_MOD_STATE_EXITED);
    kw_mod_reap();
    CHECK(!state("app", NULL) && load(f2, n2, KW_MOD_COMMIT, 64, NULL) == KW_OK && kw_mod_unload("drv") == KW_OK);
    ALL_FREE();
    CHECK(load(f1, n, KW_MOD_COMMIT | KW_MOD_DETACH, 64, NULL) == KW_OK);
    AWAIT(state("app", NULL) == KW_MOD_STATE_EXITED);
    CHECK(kw_mod_load(f2, n2, 0, NULL) == KW_OK && !state("app", NULL) && kw_mod_unload("drv") == KW_OK);
    ALL_FREE();
}

static int waited, wait_code;
static void waiter(void *arg) { (void)arg; PUT(waited, kw_mod_wait("app", &wait_code, KW_FOREVER) == KW_OK ? 1 : 2); }

static void test_waiting(void)
{
    uint32_t n = make(f1, "app", KW_MOD_APP, A_SLEEP, -1, 0);
    const kw_thread_t *app = NULL;
    kw_mod_status_t s;
    int code = 0;

    CHECK(load_file1(n) == KW_OK && kw_mod_wait("app", &code, 3) == KW_ETIMEOUT);
    CHECK(kw_mod_wait("app", &code, KW_NO_WAIT) == KW_EAGAIN && kw_mod_unload("app") == KW_OK);
    ALL_FREE();

    /* two waiters: the program is pinned, and both get the code
     * 기다리는 쪽이 둘이면 프로그램이 고정되고 둘 다 코드를 받는다 */
    CHECK(load_file1(n) == KW_OK);
    PUT(waited, 0);
    help(waiter, NULL, 5);
    AWAIT(state("app", &s) && s.refs == 1);
    CHECK(kw_mod_unload("app") == KW_EBUSY && kw_mod_wait("app", &code, 2) == KW_ETIMEOUT);
    CHECK(threads_named("app", &app) == 1 && kw_thread_abort((kw_thread_t *)(uintptr_t)app) == KW_OK);
    helped();
    CHECK(waited == 1 && wait_code == KW_MOD_KILLED && !state("app", NULL));
    ALL_FREE();

    n = make(f1, "drv", KW_MOD_DRIVER, D_OK, D_EXIT, 0);
    CHECK(load_file1(n) == KW_OK && kw_mod_wait("drv", &code, 1) == KW_EINVAL && kw_mod_wait("nobody", &code, 1) == KW_EINVAL);
    CHECK(kw_mod_unload("drv") == KW_OK);
    ALL_FREE();
}

/* ---- pins -------------------------------------------------------------------------
 * 모듈 고정 */
struct asked { const void *addr, *base; int r; };
static void isr_ref(void *arg)
{
    struct asked *a = (struct asked *)arg;

    a->r = kw_mod_ref(a->addr, 1);
    a->base = kw_mod_base(a->addr);
}

static void test_pins(void)
{
    uint32_t n = make(f1, "drv", KW_MOD_DRIVER, D_OK, D_EXIT, 9), i;
    int x0 = exits, r = 99;
    struct asked a;
    kw_mod_status_t s, s2;
    kw_tick_t t0;

    CHECK(load_file1(n) == KW_OK && state("drv", &s));
    CHECK(kw_mod_ref(s.base, 1) == KW_OK && kw_mod_unload("drv") == KW_EBUSY && exits == x0);
    CHECK(kw_mod_ref(s.base, -1) == KW_OK && kw_mod_ref(s.base, -1) == KW_EINVAL);
    CHECK(kw_mod_ref(s.base, 1) == KW_OK && kw_mod_ref(s.base, 0) == KW_EINVAL && kw_mod_ref(s.base, 2) == KW_EINVAL &&
          kw_mod_ref(s.base, -2) == KW_EINVAL && kw_mod_unload("drv") == KW_EBUSY && kw_mod_ref(s.base, -1) == KW_OK);
    CHECK(kw_mod_ref(&waited, 1) == KW_EINVAL && kw_mod_ref(&waited, -1) == KW_EINVAL && kw_mod_base(&waited) == NULL);
    /* the borders of the block
     * 블록 경계 */
    a.addr = kw_mod_base(s.base);
    CHECK(a.addr == (const uint8_t *)s.base - 48 && kw_mod_base(a.addr) == a.addr);
    CHECK(kw_mod_base((const uint8_t *)a.addr + s.size - 1u) == a.addr);
    CHECK(kw_mod_base((const uint8_t *)a.addr - 1) == NULL && kw_mod_base((const uint8_t *)a.addr + s.size) == NULL);
    /* from an interrupt handler
     * 인터럽트 핸들러에서 호출한다 */
    a.addr = s.base;
    kw_sim_isr(NCORES - 1u, isr_ref, &a);
    CHECK(a.r == KW_OK && a.base == kw_mod_base(s.base) && kw_mod_unload("drv") == KW_EBUSY && kw_mod_ref(s.base, -1) == KW_OK);
    /* the count does not run over
     * 횟수에 오버플로가 나지 않는다 */
    for (i = 0; i < UINT16_MAX; i++)
        if (kw_mod_ref(s.base, 1) != KW_OK)
            break;
    CHECK(i == UINT16_MAX && kw_mod_ref(s.base, 1) == KW_EBUSY && kw_mod_unload("drv") == KW_EBUSY);
    while (i--)
        (void)kw_mod_ref(s.base, -1);
    CHECK(kw_mod_ref(s.base, -1) == KW_EINVAL);

    /* no lock is held during a slow init(): another module can be pinned
     * 느린 init() 동안 잠금을 잡지 않아 다른 모듈을 고정할 수 있다 */
    help(slow_loader, &r, 5);
    AWAIT(GET(slow));
    t0 = kw_tick_get();
    CHECK(kw_mod_ref(s.base, 1) == KW_OK && kw_mod_ref(s.base, -1) == KW_OK && kw_tick_get() - t0 < 20);
    CHECK(state("slow", &s2) == KW_MOD_STATE_BUSY && kw_mod_ref(s2.base, 1) == KW_EBUSY && kw_mod_base(s2.base) != NULL);
    CHECK(kw_mod_unload("slow") == KW_EBUSY && kw_mod_wait("slow", NULL, 1) == KW_EINVAL);
    helped();
    CHECK(r == KW_OK && kw_mod_unload("slow") == KW_OK && kw_mod_unload("drv") == KW_OK);
    ALL_FREE();
}

/* Unloading by the base of the block, for which the caller has a pin: what the recovery after a crash does. Somebody who waits
 * for the program does not save it, another pin does.
 * 호출자가 고정한 블록의 시작 주소로 언로드한다. 크래시 후 복구할 때 쓰는 방식이다. 프로그램을 기다리는 쪽이 있어도 제거하지만
 * 다른 고정이 있으면 유지한다. */
static void test_unload_base(void)
{
    uint32_t n = make(f1, "app", KW_MOD_APP, A_SLEEP, -1, 0);
    const kw_thread_t *app = NULL;
    const void *base;
    kw_mod_status_t s;
    int x0 = exits;

    CHECK(load_file1(n) == KW_OK);
    PUT(waited, 0);
    help(waiter, NULL, 5);
    AWAIT(state("app", &s) && s.refs == 1);
    base = kw_mod_base(s.base);
    CHECK(threads_named("app", &app) == 1 && kw_mod_thread_base(app) == base && kw_mod_thread_base(kw_thread_self()) == NULL);
    CHECK(kw_mod_ref(base, 1) == KW_OK && kw_mod_unload_base(base) == KW_OK && kw_mod_base(base) == NULL);
    helped();
    CHECK(waited == 1 && wait_code == KW_MOD_KILLED && !state("app", NULL));
    ALL_FREE();

    n = make(f1, "drv", KW_MOD_DRIVER, D_OK, D_EXIT, 0);
    CHECK(load_file1(n) == KW_OK && state("drv", &s));
    base = kw_mod_base(s.base);
    CHECK(kw_mod_ref(base, 1) == KW_OK && kw_mod_ref(base, 1) == KW_OK && kw_mod_unload_base(base) == KW_EBUSY && exits == x0);
    CHECK(state("drv", &s) == KW_MOD_STATE_LIVE && s.refs == 1);        /* the pin of the caller is gone in every case
         * 어떤 경우든 호출자가 건 고정은 해제된다 */
    CHECK(kw_mod_unload_base(base) == KW_OK && exits == x0 + 1);
    ALL_FREE();
}

/* ---- what a module leaves behind ---------------------------------------------------
 * 모듈이 남기는 것 */
static void test_leftovers(void)
{
    uint32_t n = make(f1, "tm", KW_MOD_DRIVER, D_TIMER, D_EXIT, 64);
    int count;

    PUT(timer_runs, 0);
    CHECK(load_file1(n) == KW_OK);
    AWAIT(GET(timer_runs) > 2);
    CHECK(kw_mod_unload("tm") == KW_OK);
    count = GET(timer_runs);
    ALL_FREE();
    (void)kw_thread_sleep(20);
    CHECK(GET(timer_runs) == count);
}

static void test_driver_core(void)
{
    uint32_t n = make(f1, "drv", KW_MOD_DRIVER, D_DRIVER, D_DRIVER_EXIT, 64);
    kw_mod_status_t s;

    memset(order, 0, sizeof(order));
    CHECK(kw_dev_state(&kw_dev_mdev) == KW_DEV_UNBOUND && load_file1(n) == KW_OK && kw_dev_is_ready(&kw_dev_mdev));
    CHECK(kw_dev_get(&kw_dev_mdev) == KW_OK);           /* a user in the firmware / 펌웨어에서 사용하는 쪽 */
    CHECK(kw_mod_unload("drv") == KW_EBUSY && strcmp(order, "p") == 0);
    CHECK(state("drv", &s) == KW_MOD_STATE_LIVE && kw_mod_ref(s.base, 1) == KW_OK && kw_mod_ref(s.base, -1) == KW_OK);
    CHECK(kw_dev_is_ready(&kw_dev_mdev));               /* nothing has changed / 달라진 것이 없다 */
    kw_dev_put(&kw_dev_mdev);
    CHECK(kw_mod_unload("drv") == KW_OK && strcmp(order, "prx") == 0);              /* remove(), then exit()
         * remove() 다음에 exit()를 호출한다 */
    CHECK(kw_dev_state(&kw_dev_mdev) == KW_DEV_UNBOUND && kw_dev_mdev.drv == NULL);
    ALL_FREE();

    /* a failed init() whose driver cannot be unregistered: the block is kept until it can
     * init() 실패 후 드라이버 등록을 해제할 수 없으면 가능해질 때까지 블록을 유지한다 */
    memset(order, 0, sizeof(order));
    n = make(f1, "bad", KW_MOD_DRIVER, D_DRIVER_FAILS, D_DRIVER_EXIT, 64);
    CHECK(load_file1(n) == -5 && state("bad", &s) == KW_MOD_STATE_STUCK && kw_dev_is_ready(&kw_dev_mdev));
    CHECK(kw_mod_base(s.base) != NULL && kw_mod_ref(s.base, 1) == KW_EBUSY);
    kw_mod_reap();
    CHECK(state("bad", NULL) == KW_MOD_STATE_STUCK && load_file1(n) == KW_EEXIST);
    kw_dev_put(&kw_dev_mdev);
    kw_mod_reap();
    CHECK(!state("bad", NULL) && strcmp(order, "pr") == 0 && kw_dev_mdev.drv == NULL);
    ALL_FREE();
}

/* The program ends while a thread of it is inside a sequence of the driver core. The thread goes when the sequence is
 * over: the core stays usable, and the module can go.
 * 프로그램의 스레드가 드라이버 코어의 일련의 작업을 실행하는 동안 프로그램이 끝난다. 작업이 끝나면 스레드가 종료돼 코어를 계속
 * 쓸 수 있고 모듈도 제거할 수 있다. */
static void test_sequence_of_a_module(void)
{
    uint32_t n = make(f1, "seq", KW_MOD_APP, A_REGISTER, -1, SECOND_WORDS);

    memset(order, 0, sizeof(order));
    CHECK(load(f1, n, KW_MOD_COMMIT | KW_MOD_DETACH, 64, NULL) == KW_OK);
    AWAIT(state("seq", NULL) == KW_MOD_STATE_EXITED);
    kw_mod_reap();
    CHECK(state("seq", NULL) == KW_MOD_STATE_STUCK && strcmp(order, "p") == 0 && kw_pm_resume() == KW_EBUSY);
    AWAIT((kw_mod_reap(), !state("seq", NULL)));
    CHECK(strcmp(order, "pPr") == 0 && kw_dev_state(&kw_dev_mdev) == KW_DEV_UNBOUND);
    ALL_FREE();
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0);
    n = make(f1, "drv", KW_MOD_DRIVER, D_DRIVER, D_DRIVER_EXIT, 64);
    CHECK(load_file1(n) == KW_OK && kw_dev_is_ready(&kw_dev_mdev) && kw_mod_unload("drv") == KW_OK);
    ALL_FREE();
}

/* ---- work ----------------------------------------------------------------------------
 * 작업 */
static void test_work_running(void)
{
    uint32_t n = make(f1, "wk", KW_MOD_DRIVER, D_WORK, D_EXIT, 64);
    int x0 = exits;

    PUT(work_runs, 0);
    PUT(work_hold, 1);
    CHECK(load_file1(n) == KW_OK);
    AWAIT(GET(work_runs) == 1);
    CHECK(kw_mod_unload("wk") == KW_ETIMEOUT && state("wk", NULL) == KW_MOD_STATE_STUCK && exits == x0 + 1);
    PUT(work_hold, 0);
    AWAIT(kw_mod_unload("wk") == KW_OK || !state("wk", NULL));
    CHECK(exits == x0 + 1 && !state("wk", NULL));       /* exit() is called once / exit()는 한 번 호출한다 */
    ALL_FREE();
}

/* The worker of the system queue is less urgent than this thread: the item is handed to it, and the unload starts before it
 * has run.
 * 시스템 큐의 작업 스레드보다 이 스레드의 우선순위가 높다. 항목을 넘긴 뒤 작업 스레드가 실행되기 전에 언로드가 시작된다. */
static void test_work_handed_over(void)
{
    uint32_t n = make(f1, "wk", KW_MOD_DRIVER, D_WORK, D_EXIT, 64), i, wrong = 0;

    for (i = 0; i < 50; i++) {
        int at_return;

        (void)kw_thread_sleep(2);                       /* the worker waits on its queue / 작업 스레드는 자기 큐에서 기다린다 */
        PUT(work_runs, 0);
        if (load_file1(n) != KW_OK || kw_mod_unload("wk") != KW_OK)
            wrong++;
        at_return = GET(work_runs);
        (void)kw_thread_sleep(3);
        if (GET(work_runs) != at_return)
            wrong++;                                    /* the handler ran in memory that was free
                                                         * 해제된 메모리에서 핸들러가 실행됐다 */
    }
    CHECK(wrong == 0);
    ALL_FREE();
}

static void test_work_rearms(void)
{
    uint32_t n = make(f1, "poll", KW_MOD_DRIVER, D_POLL, D_POLL_EXIT, 64), seed = 1, i, failed = 0;

    PUT(late, 0);
    PUT(work_runs, 0);
    for (i = 0; i < 400; i++) {
        PUT(gone, 0);
        if (load_file1(n) != KW_OK) {
            failed++;
            break;
        }
        seed = seed * 1103515245u + 12345u;
        (void)kw_thread_sleep(1u + (seed >> 16) % 7u);
        seed = seed * 1103515245u + 12345u;
        kw_busy_wait((seed >> 16) % 900u);              /* without giving the core away / 코어를 양보하지 않은 채 */
        if (kw_mod_unload("poll") != KW_OK)
            failed++;
        PUT(gone, 1);                                   /* the block is free / 블록이 해제됐다 */
        (void)kw_thread_sleep(3);
    }
    CHECK(i == 400 && failed == 0 && GET(work_runs) > 100);
    CHECK(GET(late) == 0);
    ALL_FREE();
}

static void test_work_queue_of_a_module(void)
{
    uint32_t n = make(f1, "q", KW_MOD_DRIVER, D_QUEUE, D_EXIT, QUEUE_WORDS), n2, i;
    int at_return;

    n2 = make(f2, "fill", KW_MOD_DRIVER, D_FILL, D_EXIT, QUEUE_WORDS);
    for (i = 0; i < 20; i++) {
        PUT(work_runs, 0);
        CHECK(load_file1(n) == KW_OK);
        if (i % 2u)
            (void)kw_thread_sleep(2);
        CHECK(kw_mod_unload("q") == KW_OK && threads_named("modq", NULL) == 0);
        at_return = GET(work_runs);
        CHECK(kw_mod_load(f2, n2, 0, NULL) == KW_OK);   /* the next module writes to the same memory
                                                         * 다음 모듈이 같은 메모리에 쓴다 */
        CHECK(kw_work_purge_range(1, 2) >= 0);          /* walks the queues that the kernel knows / 커널이 아는 큐를 순회한다 */
        (void)kw_thread_sleep(2);
        CHECK(GET(work_runs) == at_return && kw_mod_unload("fill") == KW_OK);
    }
    ALL_FREE();
}

/* ---- blocks that have to be kept -------------------------------------------------------
 * 유지해야 하는 블록 */
static void test_stuck(void)
{
    uint32_t n = make(f1, "hold", KW_MOD_APP, A_HOLDER, -1, SECOND_WORDS);
    kw_mod_status_t s;
    int contended;

    for (contended = 0; contended < 2; contended++) {
        PUT(quit, 0);
        CHECK(load(f1, n, KW_MOD_COMMIT | KW_MOD_DETACH, 64, NULL) == KW_OK);
        AWAIT(state("hold", NULL) == KW_MOD_STATE_EXITED);
        CHECK(GET(held));                               /* a thread of the program holds a mutex of the firmware
                                                         * 프로그램의 스레드가 펌웨어의 mutex를 잡고 있다 */
        if (contended) {
            help(take_and_give, NULL, 7);
            AWAIT(fw_mutex.nwait);
        }
        CHECK(kw_mod_unload("hold") == KW_ETIMEOUT && state("hold", &s) == KW_MOD_STATE_STUCK);
        CHECK(fw_mutex.owner != NULL && GET(held));     /* it was not ended with the mutex in its hands
                                                         * mutex를 잡은 채로 종료되지 않았다 */
        CHECK(kw_mod_ref(s.base, 1) == KW_EBUSY && kw_mod_base(s.base) != NULL && kw_mod_wait("hold", NULL, 1) == KW_EINVAL);
        kw_mod_reap();
        CHECK(state("hold", NULL) == KW_MOD_STATE_STUCK);
        PUT(quit, 1);
        if (contended)
            helped();
        AWAIT((kw_mod_reap(), !state("hold", NULL)));
        CHECK(kw_mutex_lock(&fw_mutex, 100) == KW_OK && kw_mutex_unlock(&fw_mutex) == KW_OK);
        ALL_FREE();
    }
}

/* A thread of an ended program calls the reaper, as every load does: it does not release the block it lives in.
 * 종료된 프로그램의 스레드가 모든 로드 때처럼 회수 함수를 호출한다. 자신이 속한 블록은 해제하지 않는다. */
static void test_reaper_inside(void)
{
    uint32_t n = make(f1, "two", KW_MOD_APP, A_REAPER, -1, SECOND_WORDS);

    PUT(reaper_go, 0);
    PUT(reaper_back, 0);
    CHECK(load(f1, n, KW_MOD_COMMIT | KW_MOD_DETACH, 64, NULL) == KW_OK);
    AWAIT(state("two", NULL) == KW_MOD_STATE_EXITED);
    PUT(reaper_go, 1);
    AWAIT(GET(reaper_back));
    CHECK(state("two", NULL) == KW_MOD_STATE_EXITED);
    kw_mod_reap();
    CHECK(!state("two", NULL));
    ALL_FREE();
}

/* ---- shell -------------------------------------------------------------------------------
 * 셸 */
static kw_shell_t shell;
static char out[8192];
static uint32_t out_len;

static void sh_putc(void *ctx, char c)
{
    (void)ctx;
    if (out_len < sizeof(out) - 1u) {
        out[out_len++] = c;
        out[out_len] = 0;
    }
}
static const kw_shell_io_t sh_io = { NULL, sh_putc, NULL };

/* Runs one command. Its output is in out[].
 * 명령 하나를 실행한다. 출력은 out[]에 있다. */
static int sh(const char *text)
{
    static char line[KW_CFG_SHELL_LINE];

    out_len = 0;
    out[0] = 0;
    strncpy(line, text, sizeof(line) - 1u);
    return kw_shell_exec(&shell, line);
}

/* Types: with the prompt behind it, and with it the reaper.
 * 명령을 입력하면 뒤에 프롬프트가 나오고 회수 함수도 실행된다. */
static void type(kw_shell_t *s, const void *data, uint32_t len)
{
    const char *p = (const char *)data;

    out_len = 0;
    out[0] = 0;
    while (len--)
        kw_shell_feed(s, *p++);
}
#define TYPE(s, text) type(s, text, (uint32_t)strlen(text))

static int exec_result;
static void exec_modcmd(void *arg)
{
    char line[] = "modcmd";

    (void)arg;
    PUT(exec_result, kw_shell_exec(&shell, line));
}

static void test_shell_commands_of_modules(void)
{
    static kw_shell_cmd_t c1 = { "one", "", cmd_fn, NULL }, c2 = { "one", "", cmd_fn, NULL }, c3 = { "help", "", cmd_fn, NULL };
    uint32_t n = make(f1, "shm", KW_MOD_DRIVER, D_COMMAND, D_EXIT, 64);

    kw_shell_init(&shell, &sh_io);
    CHECK(kw_shell_register(&c1) == KW_OK && kw_shell_register(&c1) == KW_EEXIST);  /* the same object / 같은 객체 */
    CHECK(kw_shell_register(&c2) == KW_EEXIST && kw_shell_register(&c3) == KW_EEXIST);      /* a taken name
         * 이미 사용 중인 이름 */
    CHECK(sh("nosuch") == KW_EINVAL && kw_shell_unregister(&c1) == KW_OK);

    /* exit() has forgotten its command
     * exit()가 자기 명령을 정리하지 않았다 */
    CHECK(load_file1(n) == KW_OK && sh("modcmd") == 5);
    CHECK(sh("help") == KW_OK && strstr(out, "modcmd   h"));
    PUT(cmd_hold, 1);
    PUT(cmd_runs, 0);
    help(exec_modcmd, NULL, 5);
    AWAIT(GET(cmd_runs) == 1);
    CHECK(kw_mod_unload("shm") == KW_EBUSY);            /* while the command runs / 명령 실행 중 */
    PUT(cmd_hold, 0);
    helped();
    CHECK(exec_result == 5 && kw_mod_unload("shm") == KW_OK && sh("modcmd") == KW_EINVAL);
    CHECK(strstr(out, "command not found"));
    ALL_FREE();
    n = make(f1, "shf", KW_MOD_DRIVER, D_COMMAND_FAILS, D_EXIT, 64);
    CHECK(load_file1(n) == -9 && sh("modcmd") == KW_EINVAL);
    ALL_FREE();
}

/* kill, prio, suspend, resume: the program is pinned only during the operation.
 * kill, prio, suspend, resume는 작업 중에만 프로그램을 고정한다. */
static void test_shell_threads(void)
{
    uint32_t n = make(f1, "app", KW_MOD_APP, A_SLEEP, -1, 0);
    kw_mod_status_t s;
    int code = 0;

    CHECK(load_file1(n) == KW_OK);
    CHECK(sh("prio app 13") == KW_OK && sh("suspend app") == KW_OK && sh("resume app") == KW_OK && sh("taskset app 1") == KW_OK);
    CHECK(sh("kill nobody") == KW_EINVAL && state("app", &s) == KW_MOD_STATE_LIVE && s.refs == 0);
    CHECK(sh("kill app") == KW_OK && kw_mod_wait("app", &code, 2000) == KW_OK && code == KW_MOD_KILLED);
    CHECK(sh("kill app") == KW_EINVAL);
    ALL_FREE();
}

/* The first call without a file system, a later one with it: only what is missing is added.
 * 처음에는 파일 시스템 없이 호출한 뒤 나중에 파일 시스템과 함께 호출한다. 빠진 것만 추가된다. */
static uint8_t disk_mem[64 * 512];
static kw_ramdisk_t disk;
static kw_fs_t fs;

/* Lines of the output of `help` that begin with this command.
 * `help` 출력에서 이 명령으로 시작하는 줄. */
static uint32_t commands(const char *name)
{
    char text[16];
    const char *p = out;
    uint32_t n = 0;

    snprintf(text, sizeof(text), "\n  %-8s ", name);
    while ((p = strstr(p, text)) != NULL) {
        n++;
        p++;
    }
    return n;
}

/* A command whose node lies in memory of the firmware and whose handler lies in the module goes with it, too.
 * 노드는 펌웨어 메모리에 있고 핸들러는 모듈에 있는 명령도 모듈과 함께 제거된다. */
static void test_command_outside_the_block(void)
{
    static kw_shell_cmd_t cmd = { "outside", "h", NULL, NULL }, stays = { "stays", "h", cmd_fn, NULL };
    uint32_t n = make(f1, "drv", KW_MOD_DRIVER, D_OK, D_EXIT, 0);
    kw_mod_status_t s;

    CHECK(load_file1(n) == KW_OK && state("drv", &s) == KW_MOD_STATE_LIVE);
    cmd.fn = (kw_shell_fn)(uintptr_t)s.base;
    CHECK(kw_shell_register(&stays) == KW_OK && kw_shell_register(&cmd) == KW_OK);
    CHECK(sh("help") == KW_OK && commands("outside") == 1 && commands("stays") == 1);
    CHECK(kw_mod_unload("drv") == KW_OK);
    CHECK(sh("help") == KW_OK && commands("outside") == 0 && commands("stays") == 1);
    ALL_FREE();
}

static void test_shell_init(void)
{
    CHECK(kw_mod_shell_init(NULL) == KW_OK && kw_mod_shell_init(NULL) == KW_OK);
    CHECK(sh("help") == KW_OK && commands("insmod") == 1 && commands("rmmod") == 1 && commands("lsmod") == 1);
    CHECK(commands("load") == 0 && commands("run") == 0);
    memset(disk_mem, 0xFF, sizeof(disk_mem));
    CHECK(kw_ramdisk_init(&disk, disk_mem, sizeof(disk_mem), 512, 64) == KW_OK);
    CHECK(kw_fs_format(&fs, &disk.dev) == KW_OK && kw_fs_mount(&fs, &disk.dev) == KW_OK);
    kw_fs_set_root(&fs);
    CHECK(kw_mod_shell_init(&fs) == KW_OK && kw_mod_shell_init(&fs) == KW_OK && kw_mod_shell_init(NULL) == KW_OK);
    CHECK(sh("help") == KW_OK && commands("insmod") == 1 && commands("load") == 1 && commands("run") == 1);
}

static void test_insmod(void)
{
    static kw_shell_t other;
    uint32_t n = make(f1, "app", KW_MOD_APP, A_ARGS, -1, 0);
    char line[64];

    kw_shell_init(&other, &sh_io);
    CHECK(sh("insmod") == KW_EINVAL && sh("insmod 39") == KW_EINVAL && sh("insmod 4x") == KW_EINVAL);
    CHECK(sh("insmod 4294967400") == KW_EINVAL && strstr(out, "usage: insmod"));    /* 104 with 32 bits / 32비트에서는 104다 */
    snprintf(line, sizeof(line), "insmod %u p1 p22\r", (unsigned)n);
    TYPE(&shell, line);
    CHECK(strstr(out, "send 108 bytes"));
    TYPE(&other, "insmod 100\r");                       /* one transfer at a time / 한 번에 하나씩 전송한다 */
    CHECK(strstr(out, "error: busy"));
    type(&shell, f1, n);
    CHECK(strstr(out, "ok\r\n"));
    AWAIT(state("app", NULL) != KW_MOD_STATE_LIVE);     /* detached: gone at the next prompt
                                                         * 분리된 경우 다음 프롬프트에서 사라진다 */
    CHECK(seen_argc == 3 && strcmp(seen, "app|p1|p22|") == 0);
    TYPE(&shell, "\r");
    CHECK(!state("app", NULL));
    ALL_FREE();

    {   /* an import that is missing / 누락된 임포트 */
        kw_mod_header_t h = header(KW_MOD_DRIVER, D_OK, D_EXIT, 0);
        uint32_t words[IMAGE_WORDS] = { 0x55555557u };
        uint16_t u[1] = { 0x8000 };

        h.unit_count = 1;
        n = put(f1, &h, "imp", words, u);
        snprintf(line, sizeof(line), "insmod %u\r", (unsigned)n);
        TYPE(&shell, line);
        type(&shell, f1, n);
        CHECK(strstr(out, "unresolved import 0x55555557") && strstr(out, "(-16)"));
    }

    /* lsmod and rmmod: every state by its name
     * lsmod와 rmmod에서 모든 상태를 이름으로 표시한다 */
    n = make(f1, "app", KW_MOD_APP, A_EXIT9, -1, 0);
    CHECK(load_file1(n) == KW_OK);
    n = make(f1, "drv", KW_MOD_DRIVER, D_OK, D_EXIT, 0);
    CHECK(load_file1(n) == KW_OK);
    n = make(f1, "bad", KW_MOD_DRIVER, D_DRIVER_FAILS, D_EXIT, 64);
    CHECK(load_file1(n) == -5);
    AWAIT(state("app", NULL) == KW_MOD_STATE_EXITED);
    CHECK(sh("lsmod") == KW_OK && strstr(out, "exit=9 ") && strstr(out, "live   ") && strstr(out, "stuck  "));
    CHECK(strstr(out, "bytes free for modules") && sh("rmmod drv") == KW_OK && strstr(out, "ok"));
    CHECK(sh("rmmod drv") == KW_EINVAL && strstr(out, "error: invalid argument") && sh("rmmod") == KW_EINVAL);
    kw_dev_put(&kw_dev_mdev);
    CHECK(sh("rmmod bad") == KW_OK && sh("rmmod app") == KW_OK);
    ALL_FREE();
}

/* ---- files --------------------------------------------------------------------------------
 * 파일 */
static char reports[512];
static void reporter(void *ctx, const char *path, int error, uint32_t key)
{
    char line[160];

    CHECK(ctx == (void *)reports);
    snprintf(line, sizeof(line), "%s: %d %08x;", path, error, (unsigned)key);
    strncat(reports, line, sizeof(reports) - strlen(reports) - 1u);
}

static void test_module_files(void)
{
    static char deep[100];
    kw_mod_header_t h = header(KW_MOD_DRIVER, D_OK, D_EXIT, 0);
    uint32_t words[IMAGE_WORDS] = { 0x55555557u }, n, key;
    uint16_t u[1] = { 0x8000 };

    CHECK(kw_fs_mkdir(&fs, "/mod") == KW_OK && kw_fs_mkdir(&fs, "/bin") == KW_OK);
    n = make(f1, "fdrv", KW_MOD_DRIVER, D_OK, D_EXIT, 0);
    CHECK(kw_fs_write_file(&fs, "/mod/fdrv.kwm", f1, n) >= 0);
    h.unit_count = 1;
    n = put(f1, &h, "imp", words, u);
    CHECK(kw_fs_write_file(&fs, "/mod/imp.kwm", f1, n) >= 0);
    f1[50] ^= 1;
    CHECK(kw_fs_write_file(&fs, "/mod/bad.kwm", f1, n) >= 0 && kw_fs_write_file(&fs, "/mod/readme.txt", "x", 1) >= 0);
    n = make(f1, "bg", KW_MOD_APP, A_ARGS, -1, 0);
    CHECK(kw_fs_write_file(&fs, "/mod/zz.kwm", f1, n) >= 0 && kw_fs_write_file(&fs, "/bin/prog.kwm", f1, n) >= 0);

    /* two of four are refused, and the others run
     * 4개 중 2개는 거부되고 나머지는 실행된다 */
    reports[0] = 0;
    CHECK(kw_fs_load_modules(&fs, "/mod", reporter, reports) == 2);
    CHECK(strstr(reports, "/mod/imp.kwm: -16 55555557;") && strstr(reports, "/mod/bad.kwm: -9 00000000;"));
    CHECK(kw_fs_load_modules(&fs, "/none", reporter, reports) == KW_ENOENT);
    AWAIT((kw_mod_reap(), !state("bg", NULL)));
    CHECK(state("fdrv", NULL) == KW_MOD_STATE_LIVE && !state("imp", NULL) && kw_mod_unload("fdrv") == KW_OK);
    ALL_FREE();
    CHECK(kw_fs_load_module(&fs, "/mod/imp.kwm", KW_MOD_COMMIT, 0, NULL, &key) == KW_ENOSYM && key == 0x55555557u);
    CHECK(kw_fs_load_module(&fs, "/mod/imp.kwm", KW_MOD_COMMIT, 0, NULL, NULL) == KW_ENOSYM);
    CHECK(kw_fs_load_module(&fs, "/mod/fdrv.kwm", 0, 0, NULL, &key) == KW_EINVAL && key == 0);      /* abandoned / 중도 포기 */

    /* a path that is too long for the buffer is reported, not left out
     * 버퍼보다 긴 경로는 누락하지 않고 보고한다 */
    memset(deep, '/', sizeof(deep) - 1u);
    memcpy(deep + sizeof(deep) - 5u, "/bin", 4);
    CHECK(kw_fs_rename(&fs, "/bin/prog.kwm", "/bin/a-name-of-a-file-that-is-longer-than-others.kwm") == KW_OK);
    reports[0] = 0;
    CHECK(kw_fs_load_modules(&fs, deep, reporter, reports) == 1);
    CHECK(strcmp(reports, "a-name-of-a-file-that-is-longer-than-others.kwm: -3 00000000;") == 0);
    CHECK(kw_fs_load_modules(&fs, deep, NULL, NULL) == 1);
    CHECK(kw_fs_rename(&fs, "/bin/a-name-of-a-file-that-is-longer-than-others.kwm", "/bin/prog.kwm") == KW_OK);

    CHECK(sh("run /bin/prog.kwm a b") == 42 && strstr(out, "bg: exit code 42") && strcmp(seen, "bg|a|b|") == 0);
    ALL_FREE();
    CHECK(sh("load /mod/imp.kwm") == KW_ENOSYM);
    CHECK(strstr(out, "error: module needs a symbol this firmware does not have (-16) import 0x55555557"));
    CHECK(sh("run /mod/fdrv.kwm") == KW_OK && strstr(out, "ok") && state("fdrv", NULL) && kw_mod_unload("fdrv") == KW_OK);
    CHECK(sh("load /mod/none.kwm") == KW_ENOENT && sh("load") == KW_EINVAL && strstr(out, "usage: load <file.kwm>"));
    CHECK(sh("load /bin/prog.kwm q") == KW_OK);
    AWAIT(state("bg", NULL) != KW_MOD_STATE_LIVE);
    TYPE(&shell, "\r");
    CHECK(strcmp(seen, "bg|q|") == 0 && !state("bg", NULL));
    ALL_FREE();
}

/* Read number `reads_left` of the device below the file system fails, or it works and the file system is gone behind it.
 * 파일 시스템 아래 장치에서 `reads_left`번째 읽기가 실패하거나 읽기는 성공해도 직후 파일 시스템이 사라진다. */
static uint32_t reads_left;
static int fs_goes;
static kw_fs_t bad_fs;
static int flaky_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    if (reads_left == 0u) {
        if (!fs_goes)
            return KW_EIO;
        bad_fs.mounted = 0;
    }
    reads_left--;
    return disk.dev.read(ctx, block, off, buf, size);
}

/* A file that cannot be read to its end is not started, not even when every byte of it has arrived.
 * 파일의 모든 바이트가 도착했어도 끝까지 읽기를 마칠 수 없으면 시동하지 않는다. */
static void test_read_error(void)
{
    kw_blockdev_t flaky = disk.dev;
    uint32_t n = make(f1, "fdrv", KW_MOD_DRIVER, D_OK, D_EXIT, 0), i, errors;
    int in0, r;

    flaky.read = flaky_read;
    CHECK(kw_fs_write_file(&fs, "/flaky.kwm", f1, n) >= 0);
    for (fs_goes = 0; fs_goes < 2; fs_goes++) {
        for (i = errors = 0, r = KW_EIO; i < 100u && r != KW_OK; i++) {
            reads_left = 0xFFFFFFFFu;
            CHECK(kw_fs_mount(&bad_fs, &flaky) == KW_OK);
            reads_left = i;
            in0 = inits;
            r = kw_fs_load_module(&bad_fs, "/flaky.kwm", KW_MOD_COMMIT, 0, NULL, NULL);
            if (r != KW_OK) {
                errors++;
                CHECK(inits == in0 && !state("fdrv", NULL) && kw_mod_free_bytes() == free0);
                if (fs_goes)
                    bad_fs.files = NULL;                /* the file was on the stack of the loader / 파일은 로더 스택에 있었다 */
            }
            bad_fs.mounted = 1;
            CHECK(kw_fs_unmount(&bad_fs) == KW_OK);
        }
        CHECK(r == KW_OK && errors > 0u && kw_mod_unload("fdrv") == KW_OK);
        ALL_FREE();
    }
}

/* A file and a directory that a program has left open are closed before its memory is used again.
 * 프로그램이 열어 둔 파일과 디렉터리는 그 메모리를 재사용하기 전에 닫힌다. */
static void test_open_files(void)
{
    uint32_t n = make(f1, "files", KW_MOD_APP, A_FILES, -1, (uint32_t)(sizeof(struct left) + 3u) / 4u), n2;
    char back[8];
    int code = -1;

    n2 = make(f2, "fill", KW_MOD_DRIVER, D_FILL, D_EXIT, QUEUE_WORDS);
    CHECK(load_file1(n) == KW_OK && kw_mod_wait("files", &code, 2000) == KW_OK && code == 0);
    CHECK(fs.files == NULL && fs.dirs == NULL);
    ALL_FREE();
    CHECK(kw_mod_load(f2, n2, 0, NULL) == KW_OK);       /* writes to that memory / 그 메모리에 쓴다 */
    CHECK(kw_fs_read_file(&fs, "/left.txt", back, sizeof(back)) == 4 && memcmp(back, "kept", 4) == 0);
    CHECK(kw_fs_write_file(&fs, "/other.txt", "y", 1) >= 0 && kw_fs_mkdir(&fs, "/new") == KW_OK);
    CHECK(kw_mod_unload("fill") == KW_OK);
    ALL_FREE();
}

/* ---- several at once ------------------------------------------------------------------------
 * 여러 개 동시 실행 */
static void test_two_loads(void)
{
    uint32_t n = make(f1, "dup", KW_MOD_DRIVER, D_OK, D_EXIT, 0);
    int i0 = inits;
    kw_mod_loader_t l1, l2;

    kw_mod_load_begin(&l1);
    kw_mod_load_begin(&l2);
    (void)kw_mod_load_write(&l1, f1, n);
    (void)kw_mod_load_write(&l2, f1, n);
    CHECK(kw_mod_load_end(&l1, KW_MOD_COMMIT, 0, NULL) == KW_OK && kw_mod_load_end(&l2, KW_MOD_COMMIT, 0, NULL) == KW_EEXIST);
    CHECK(inits == i0 + 1 && kw_mod_unload("dup") == KW_OK);
    ALL_FREE();
}

#define STRESS_THREADS 4u
static int stress_stop, stress_ops;
static void stress(void *arg)
{
    static uint8_t files[STRESS_THREADS][256];
    uint32_t seed = (uint32_t)(uintptr_t)arg * 7919u + 1u;
    uint8_t *f = files[(uintptr_t)arg];
    kw_mod_status_t st[8];
    char name[8];
    int code;

    while (!GET(stress_stop)) {
        seed = seed * 1103515245u + 12345u;
        snprintf(name, sizeof(name), "m%u", (unsigned)((seed >> 16) % 5u));
        switch ((seed >> 8) % 8u) {
        case 0:
            (void)kw_mod_load(f, make(f, name, KW_MOD_DRIVER, D_OK, D_EXIT, 0), 0, NULL);
            break;
        case 1:
            (void)kw_mod_load(f, make(f, name, KW_MOD_APP, A_EXIT9, -1, 0), 0, NULL);
            break;
        case 2:
            (void)load(f, make(f, name, KW_MOD_APP, (seed >> 20) & 1u ? A_SLEEP : A_EXIT9, -1, 0),
                       KW_MOD_COMMIT | KW_MOD_DETACH, 64, NULL);
            break;
        case 3:
        case 4:
            (void)kw_mod_unload(name);
            break;
        case 5:
            if (kw_mod_list(st, 8) && kw_mod_ref(st[0].base, 1) == KW_OK) {
                (void)kw_thread_sleep(1);
                (void)kw_mod_ref(st[0].base, -1);
            }
            break;
        case 6:
            kw_mod_reap();
            break;
        default:
            (void)kw_mod_wait(name, &code, 1);
            break;
        }
        COUNT(stress_ops);
        if (((seed >> 4) & 3u) == 0)
            (void)kw_thread_sleep(1);
    }
}

static void test_stress(void)
{
    static kw_thread_t th[STRESS_THREADS];
    static uint32_t st[STRESS_THREADS][1024];
    kw_mod_status_t left[16];
    uint32_t i;

    for (i = 0; i < STRESS_THREADS; i++)
        CHECK(kw_thread_create(&th[i], "stress", stress, (void *)(uintptr_t)i, st[i], sizeof(st[i]), 9, KW_AFFINITY_ANY) == KW_OK);
    (void)kw_thread_sleep(4000);
    PUT(stress_stop, 1);
    for (i = 0; i < STRESS_THREADS; i++)
        CHECK(kw_thread_join(&th[i], 20000) == KW_OK);
    printf("[%d operations] ", stress_ops);
    CHECK(stress_ops > 500);
    while (kw_mod_list(left, 1) == 1 && kw_mod_unload(left[0].name) == KW_OK) { }
    CHECK(kw_mod_list(left, 16) == 0);
    ALL_FREE();
}

/* A thread that is killed while it loads a module: the entry stays BUSY until the next reset, and the loader goes on. The
 * last test: the memory is lost.
 * 모듈을 로드하는 동안 스레드가 강제 종료되면 항목은 다음 리셋까지 BUSY로 남고 로더는 계속 동작한다. 메모리가 유실되므로
 * 마지막에 시험한다. */
static void test_loader_killed(void)
{
    uint32_t n = make(f1, "drv", KW_MOD_DRIVER, D_OK, D_EXIT, 0);
    kw_mod_status_t s;
    int r = 99;

    help(slow_loader, &r, 5);
    AWAIT(GET(slow));
    CHECK(kw_thread_abort(&helper) == KW_OK);
    helped();
    kw_mod_reap();
    CHECK(r == 99 && state("slow", &s) == KW_MOD_STATE_BUSY && kw_mod_unload("slow") == KW_EBUSY && kw_mod_ref(s.base, 1) == KW_EBUSY);
    CHECK(sh("lsmod") == KW_OK && strstr(out, "busy   "));
    CHECK(load_file1(n) == KW_OK && kw_mod_unload("drv") == KW_OK && kw_mod_free_bytes() < free0);
}

void kw_test_area_init(void)
{
    kw_mutex_init(&fw_mutex);
    CHECK(kw_sys_workq_start() == KW_OK);
    CHECK(kw_mod_init(arena, 8) == KW_EINVAL);
    CHECK(kw_mod_init(arena, sizeof(arena)) == KW_OK);
    free0 = kw_mod_free_bytes();
    CHECK(free0 > sizeof(arena) - 64u);
}

KW_TESTS_BEGIN
    KW_TEST(test_fixups)
    KW_TEST(test_damaged_files)
    KW_TEST(test_header_fields)
    KW_TEST(test_drivers)
    KW_TEST(test_programs)
    KW_TEST(test_live_at_main)
    KW_TEST(test_reaping)
    KW_TEST(test_waiting)
    KW_TEST(test_pins)
    KW_TEST(test_unload_base)
    KW_TEST(test_leftovers)
    KW_TEST(test_driver_core)
    KW_TEST(test_sequence_of_a_module)
    KW_TEST(test_work_running)
    KW_TEST(test_work_handed_over)
    KW_TEST(test_work_rearms)
    KW_TEST(test_work_queue_of_a_module)
    KW_TEST(test_stuck)
    KW_TEST(test_reaper_inside)
    KW_TEST(test_shell_commands_of_modules)
    KW_TEST(test_command_outside_the_block)
    KW_TEST(test_shell_threads)
    KW_TEST(test_shell_init)
    KW_TEST(test_insmod)
    KW_TEST(test_module_files)
    KW_TEST(test_read_error)
    KW_TEST(test_open_files)
    KW_TEST(test_two_loads)
    KW_TEST(test_stress)
    KW_TEST(test_loader_killed)
KW_TESTS_END

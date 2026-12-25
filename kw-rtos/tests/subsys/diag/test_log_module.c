/* The log and the module loader: a thread of a module logs without end, with a text in the memory of the module, and the module
 * is unloaded in the middle of it. With KW_CFG_LOG_SYNC that thread is often the one that outputs when it is ended. */
#include <kw/crc.h>
#include <kw/diag.h>
#include <kw/kw_arch.h>
#include <kw/kw_export.h>
#include <kw/kw_module.h>
#include <kw/kw_work.h>
#include <kw/log.h>
#include "kw_test_pool.h"
#include "log_lines.h"

#define ROUNDS 200
#define GET(x) __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
/* Looks once per tick. */
#define AWAIT(cond) do { \
        uint32_t left_ = 20000u; \
        while (!(cond) && left_-- != 0u) \
            (void)kw_thread_sleep(1); \
        CHECK(cond); \
    } while (0)
#define ADD(x) (void)__atomic_add_fetch(&(x), 1, __ATOMIC_SEQ_CST)

/* ---- the console: slower than those who write ----------------------------------------------------------- */
static uint32_t nmod, ngone, nfirm, bad;
int kw_log_can_output(void) { return 1; }

static void look(const struct log_seen *s)
{
    if (s->type == 'O' || (s->n == 5u && s->v[4] == KW_LOG_FMT_BOOT))
        return;
    if (strcmp(s->text, "firmware") == 0)
        ADD(nfirm);
    else if (strcmp(s->text, "module") == 0)
        ADD(nmod);
    else if (s->text[0] == '\0' && s->n == 4u && s->v[3] == KW_LOG_FMT_GONE)
        ADD(ngone);
    else
        ADD(bad);
}

void kw_log_output(const char *line, uint32_t len)
{
    struct log_seen s = log_read(line, len);

    CHECK(s.type != 0);
    look(&s);
    (void)kw_thread_sleep(1);
}

/* ---- the module: see tests/subsys/module/test_module.c for the file --------------------------------------- */
#define IMAGE_WORDS 4u
struct own {                                                /* its .bss */
    kw_thread_t thread;
    uint32_t stack[1024] __attribute__((aligned(16)));
    char text[8];
};
static struct own *own;
static uint32_t module_logs;

const kw_export_t kw_export_table[] = { { 0, NULL } };
const uint32_t kw_export_count = 0;
void kw_arch_code_sync(const void *addr, uint32_t len) { (void)addr; (void)len; }

static void module_thread(void *arg)
{
    struct own *o = (struct own *)arg;
    uint32_t i;

    for (i = 0;; i++) {
        kw_log_write(o->text, KW_LOG_ERR_LEVEL << 4 | 1u, (uintptr_t)i);
        ADD(module_logs);
        if (i % 4u == 3u)
            (void)kw_thread_sleep(1);
    }
}

static int module_init(void)
{
    kw_mod_status_t st;

    if (kw_mod_list(&st, 1) != 1)
        return -1;
    own = (struct own *)(((uintptr_t)st.base + 4u * IMAGE_WORDS + 15u) & ~(uintptr_t)15u);
    strcpy(own->text, "module");
    return kw_thread_create(&own->thread, "module", module_thread, own, own->stack, sizeof(own->stack), 12, KW_AFFINITY_ANY);
}

static void module_exit(void) { }
uintptr_t kw_mod_host_fn(uint32_t index);
uintptr_t kw_mod_host_fn(uint32_t index) { return index ? (uintptr_t)module_exit : (uintptr_t)module_init; }

static uint32_t module_file(uint8_t *f)
{
    kw_mod_header_t h = { .magic = { 'K', 'W' }, .abi = KW_MOD_ABI, .cpu = KW_CPU_KIND_HOST, .image_words = IMAGE_WORDS, .text_words = IMAGE_WORDS,
                          .entry = 0, .exit = 1, .type = KW_MOD_DRIVER, .version = 1, .align = 3 };
    uint32_t n = KW_MOD_HDR_SIZE + KW_MOD_NAME_LEN + 4u * IMAGE_WORDS, crc;

    h.bss_words = (uint16_t)((sizeof(struct own) + 16u) / 4u);
    memset(f, 0, n);
    memcpy(f, &h, KW_MOD_HDR_SIZE);
    strcpy((char *)f + KW_MOD_HDR_SIZE, "talker");
    crc = kw_crc32(0, f, n);
    memcpy(f + n, &crc, 4);
    return n + 4u;
}

/* ---- the firmware goes on logging, faster than the console takes it --------------------------------------- */
static volatile int stop;
static void firmware_logs(void *arg)
{
    (void)arg;
    while (!stop) {
        KW_LOG_INF("firmware");
        KW_LOG_INF("firmware");
        KW_LOG_INF("firmware");
        (void)kw_thread_sleep(1);
    }
    (void)kw_sem_give(&done);
}

static void history(void *ctx, const char *line, uint32_t len)
{
    struct log_seen s = log_read(line, len);

    (void)ctx;
    CHECK(s.type == 'H');
    look(&s);
}

static void test_log_unload(void)
{
    static uint8_t arena[100000] __attribute__((aligned(32))), file[128];
    uint32_t size = module_file(file), before, seen_mod;
    int i, r;

    CHECK(kw_diag_init() == 0 && kw_sys_workq_start() == KW_OK && kw_mod_init(arena, sizeof(arena)) == KW_OK);
    (void)spawn("firmware", firmware_logs, NULL, 12, KW_AFFINITY_ANY);
    for (i = 0; i < ROUNDS; i++) {
        before = GET(module_logs);
        r = kw_mod_load(file, size, 0, NULL);
        CHECK(r >= 0);
        if (r < 0)
            break;
        (void)kw_thread_sleep(1u + (uint32_t)i % 5u);
        AWAIT(GET(module_logs) != before);
        r = kw_mod_unload("talker");
        CHECK(r == KW_OK);
        if (r != KW_OK)
            break;
        seen_mod = GET(nmod);
        strcpy(own->text, "freed");                         /* nobody reads it any more */
        (void)kw_log_dump(history, NULL);
        CHECK(GET(nmod) == seen_mod);                       /* no record holds an address of the block */
    }
    CHECK(GET(bad) == 0 && GET(ngone) > 0 && GET(nmod) > 0);
    before = GET(nfirm);
    AWAIT(GET(nfirm) - before > 5u);                        /* the log goes on */
    stop = 1;
    wait_done(1);
}

KW_TESTS_BEGIN
    KW_TEST(test_log_unload)
KW_TESTS_END

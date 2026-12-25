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
#include "log_stop.h"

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
static const kw_thread_t *volatile outputs;                 /* who is in kw_log_output() */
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
    outputs = kw_thread_self();
    (void)kw_thread_sleep(1);
    outputs = NULL;
}

/* ---- the module: see tests/subsys/module/test_module.c for the file --------------------------------------- */
#define IMAGE_WORDS 4u
struct own {                                                /* its .bss */
    kw_thread_t thread;
    uint32_t stack[1024] __attribute__((aligned(16)));
    char text[8];
};
struct in_heap {                                            /* a block of the heap that the module does not give back */
    kw_thread_t thread;
    char text[8];
    uint32_t pad[8];
};
static uint8_t heap_ram[4096] __attribute__((aligned(16)));
const struct kw_heap_piece kw_heap_pieces[] = { { heap_ram, heap_ram + sizeof(heap_ram), 0, 0, 0 } };
const uint32_t kw_heap_npieces = 1;
static struct own *own;
static char *mod_text;                                      /* in the one or in the other */
static int use_heap;
static uint32_t module_logs;

const kw_export_t kw_export_table[] = { { 0, NULL } };
const uint32_t kw_export_count = 0;
void kw_arch_code_sync(const void *addr, uint32_t len) { (void)addr; (void)len; }

static void module_thread(void *arg)
{
    uint32_t i;

    for (i = 0;; i++) {
        kw_log_write((const char *)arg, KW_LOG_ERR_LEVEL << 4 | 1u, (uintptr_t)i);
        ADD(module_logs);
        if (i % 4u == 3u)
            (void)kw_thread_sleep(1);
    }
}

static int module_init(void)
{
    kw_mod_status_t st;
    kw_thread_t *t;

    if (kw_mod_list(&st, 1) != 1)
        return -1;
    own = (struct own *)(((uintptr_t)st.base + 4u * IMAGE_WORDS + 15u) & ~(uintptr_t)15u);
    t = &own->thread;
    mod_text = own->text;
    if (use_heap) {
        struct in_heap *h = (struct in_heap *)kw_mod_malloc(sizeof(*h), own);

        if (h == NULL)
            return KW_ENOMEM;
        memset(h, 0, sizeof(*h));
        t = &h->thread;
        mod_text = h->text;
    }
    strcpy(mod_text, "module");
    return kw_thread_create(t, "module", module_thread, mod_text, own->stack, sizeof(own->stack), 12, KW_AFFINITY_ANY);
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

static uint8_t arena[100000] __attribute__((aligned(32))), file[128];
static uint32_t size;

/* A thread of the firmware is ended while it outputs, as the shell command kill does it. Others output from then on, also when
 * the object of the thread serves another one. */
static void outputs_itself(void *arg)
{
    (void)arg;
    for (;;) {
        KW_LOG_INF("firmware");
        (void)kw_log_flush();
        (void)kw_thread_sleep(1);
    }
}
static void idles(void *arg) { (void)arg; (void)kw_thread_sleep(KW_FOREVER); }

static void test_end_in_output(void)
{
    static uint32_t stack[1024] __attribute__((aligned(16)));
    static kw_thread_t victim;
    uint32_t before, i;
    int met = 0;

    CHECK(kw_diag_init() == 0 && kw_sys_workq_start() == KW_OK && kw_mod_init(arena, sizeof(arena)) == KW_OK);
    size = module_file(file);
    CHECK(kw_thread_create(&victim, "victim", outputs_itself, NULL, stack, sizeof(stack), 12, KW_AFFINITY_ANY) == KW_OK);
    for (i = 0; i < 20000u && !met; i++) {
        met = outputs == &victim;
        if (!met)
            (void)kw_thread_sleep(1);
    }
    CHECK(met);
    (void)kw_thread_scan_range((uintptr_t)&victim, (uintptr_t)&victim + 1u, 1u);
    CHECK(kw_thread_join(&victim, 5000) == KW_OK && log_who(0) != &victim);
    CHECK(kw_thread_create(&victim, "idle", idles, NULL, stack, sizeof(stack), 12, KW_AFFINITY_ANY) == KW_OK);
    before = GET(nfirm);
    for (i = 0; i < 20u; i++) {
        KW_LOG_INF("firmware");
        (void)kw_thread_sleep(3);
    }
    AWAIT(GET(nfirm) - before >= 20u);
}

/* ---- the history is read while a module goes ------------------------------------------------------------- */
static const kw_thread_t *volatile dumper;                  /* before_text() stops this thread, once */
static kw_sem_t at_text, go_on;
static uint32_t hold;                                       /* for so long */
void before_text(const char *text)
{
    if (dumper == NULL || kw_thread_self() != dumper || text != mod_text)
        return;
    dumper = NULL;
    (void)kw_sem_give(&at_text);
    (void)kw_sem_take(&go_on, hold);
}

static void dumps(void *arg)
{
    (void)arg;
    dumper = kw_thread_self();
    (void)kw_log_dump(history, NULL);
    (void)kw_sem_give(&done);
}

static void test_dump_and_unload(void)
{
    kw_thread_t *t;

    kw_sem_init(&at_text, 0, 1);
    kw_sem_init(&go_on, 0, 1);
    for (use_heap = 0; use_heap < 2; use_heap++) {
        CHECK(kw_mod_load(file, size, 0, NULL) >= 0);
        (void)kw_thread_sleep(10);
        hold = 50;                                          /* the unload has the time to go wrong */
        t = spawn("dumps", dumps, NULL, 12, KW_AFFINITY_ANY);
        CHECK(kw_sem_take(&at_text, 5000) == KW_OK);
        CHECK(kw_mod_unload("talker") == KW_OK);
        strcpy(mod_text, "freed");
        CHECK(kw_thread_join(t, 5000) == KW_OK && GET(bad) == 0);
        wait_done(1);
    }
    /* It is ended there: neither another dump nor the unload waits for it. */
    CHECK(kw_mod_load(file, size, 0, NULL) >= 0);
    (void)kw_thread_sleep(10);
    hold = KW_FOREVER;
    t = spawn("dumps", dumps, NULL, 12, KW_AFFINITY_ANY);
    CHECK(kw_sem_take(&at_text, 5000) == KW_OK);
    (void)kw_thread_scan_range((uintptr_t)t, (uintptr_t)t + 1u, 1u);
    CHECK(kw_thread_join(t, 5000) == KW_OK && log_who(1) == NULL);
    if (log_who(1) == NULL)
        CHECK(kw_log_dump(history, NULL) > 0u && kw_mod_unload("talker") == KW_OK && GET(bad) == 0);
}

static void test_log_unload(void)
{
    uint32_t before, seen_mod;
    int i, r;

    (void)spawn("firmware", firmware_logs, NULL, 12, KW_AFFINITY_ANY);
    for (i = 0; i < ROUNDS; i++) {
        before = GET(module_logs);
        use_heap = i & 1;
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
        strcpy(mod_text, "freed");                          /* nobody reads it any more */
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
    KW_TEST(test_end_in_output)
    KW_TEST(test_dump_and_unload)
    KW_TEST(test_log_unload)
KW_TESTS_END

/* Modules and the system heap: kw_malloc() of a module (kw_mod_malloc() and its like), what the loader frees when a module
 * goes, and the blocks of the modules themselves from that heap (kw_mod_init(NULL, 0)).
 *
 * The files are made as in test_module.c: the image holds no code of the host, `entry` and `exit` are indices of code[].
 * The pieces of the system heap are named here in place of the build. */
#include "kw_test.h"
#include <kw/crc.h>
#include <kw/kw_fs.h>
#include <kw/kw_module.h>
#include <kw/kw_work.h>

#define ELEMENTS(a) (sizeof(a) / sizeof((a)[0]))
#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)

static uint8_t ram[120000] __attribute__((aligned(8)));
const struct kw_heap_piece kw_heap_pieces[] = {
    { ram, ram + 1000, 0, 0, 0 }, { ram + 1003, ram + 90000, 0, 0, 1 }, { ram + 90000, ram + sizeof(ram), 0, 0, 2 }
};
const uint32_t kw_heap_npieces = ELEMENTS(kw_heap_pieces);

static int fatal;
void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)thread;
    if (code != 3) {
        printf("kw_fatal_hook(%d)\n", code);
        exit(3);
    }
    (void)__atomic_add_fetch(&fatal, 1, __ATOMIC_SEQ_CST);
}

/* ---- files */
#define IMAGE_WORDS 8u
#define HEAP_STACK  16384u
static uint8_t file[256];

static uint32_t make(const char *name, int type, int entry, int exit_fn)
{
    kw_mod_header_t h;
    uint32_t n = KW_MOD_HDR_SIZE + KW_MOD_NAME_LEN + 4u * IMAGE_WORDS, crc;

    memset(&h, 0, sizeof(h));
    memset(file, 0, sizeof(file));
    h.magic[0] = 'K';
    h.magic[1] = 'W';
    h.abi = KW_MOD_ABI;
    h.cpu = KW_CPU_KIND_HOST;
    h.image_words = h.text_words = IMAGE_WORDS;
    h.bss_words = 600;                                  /* room for a second thread */
    h.entry = (uint16_t)entry;
    h.exit = exit_fn < 0 ? KW_MOD_NO_EXIT : (uint16_t)exit_fn;
    h.type = (uint8_t)type;
    h.align = 3;
    if (type == KW_MOD_APP) {
        h.stack_words = 512;
        h.prio = 12;
    }
    memcpy(file, &h, sizeof(h));
    strncpy((char *)file + KW_MOD_HDR_SIZE, name, KW_MOD_NAME_LEN - 1);
    crc = kw_crc32(0, file, n);
    memcpy(file + n, &crc, 4);
    return n + 4u;
}

/* The memory of the newest module. */
static void *own(void)
{
    kw_mod_status_t st;

    return kw_mod_list(&st, 1) ? st.base : NULL;
}

/* ---- code of the modules */
static volatile uint32_t rounds;

/* Takes and gives back for ever, all calls, with blocks in use at every moment. */
static void work(void *self)
{
    static const uint8_t what[] = { 0, 1, 2, 3, 0, 2, 0, 3 };
    uint8_t *held[6] = { NULL }, *p;
    uint32_t seed = (uint32_t)(uintptr_t)&held, s, n;

    for (;;) {
        seed = seed * 1103515245u + 12345u;
        s = (seed >> 16) % 6u;
        n = 1u + (seed >> 19) % 200u;
        p = held[s];
        if (!p) {
            switch (what[(seed >> 28) % 8u]) {
            case 1:  p = (uint8_t *)kw_mod_calloc(n, 2, self); break;
            case 2:  p = (uint8_t *)kw_mod_malloc_aligned(64, n, self); break;
            default: p = (uint8_t *)kw_mod_malloc(n, self); break;
            }
        } else if (seed & 0x1000000u) {
            p = (uint8_t *)kw_mod_realloc(p, n, self);
            if (!p)
                continue;
        } else {
            kw_mod_free(p);
            p = NULL;
        }
        held[s] = p;
        if (p)
            memset(p, 0xA5, n);
        (void)__atomic_add_fetch(&rounds, 1, __ATOMIC_RELAXED);
    }
}

static int a_two_threads(int argc, char **argv)
{
    uint8_t *b = (uint8_t *)own() + 4u * IMAGE_WORDS;

    (void)argc;
    (void)argv;
    CHECK(kw_thread_create((kw_thread_t *)(void *)b, "second", work, b, b + 512, 1536, 12, KW_AFFINITY_ANY) == KW_OK);
    work(b);
    return 0;
}

/* The object and the stack of the second thread come from kw_malloc(). */
static int a_heap_thread(int argc, char **argv)
{
    void *self = own();
    kw_thread_t *t = (kw_thread_t *)kw_mod_malloc(sizeof(*t), self);
    uint8_t *stack = (uint8_t *)kw_mod_malloc_aligned(16, HEAP_STACK, self);
    static kw_thread_t elsewhere;

    (void)argv;
    CHECK(t && stack && kw_thread_create(t, "second", work, self, stack, HEAP_STACK, 12, KW_AFFINITY_ANY) == KW_OK);
    memset(&elsewhere, 0, sizeof(elsewhere));               /* one whose object is not the module's, but its stack */
    elsewhere.stack_base = (void *)stack;
    CHECK(kw_mod_thread_base(t) == kw_mod_base(self) && kw_mod_thread_base(&elsewhere) == kw_mod_base(self));
    CHECK(kw_mod_thread_base(kw_thread_self()) == kw_mod_base(self));
    while (argc > 1)                                    /* with an argument it works, too, until it is killed */
        work(self);
    (void)kw_thread_sleep(5);
    return 0;
}

static volatile uint32_t late;
static void work_fn(kw_work_t *w) { (void)w; late++; }
static void timer_fn(void *arg) { (void)arg; late++; }

/* Delayed work, whose timer calls a function of the firmware, and a timer: both left behind. */
static int d_objects(void)
{
    const void *self = own();
    kw_dwork_t *d = (kw_dwork_t *)kw_mod_malloc(sizeof(*d), self);
    kw_timer_t *t = (kw_timer_t *)kw_mod_malloc_aligned(64, sizeof(*t), self);

    CHECK(d && t);
    kw_dwork_init(d, work_fn);
    CHECK(kw_dwork_schedule(&kw_sys_workq, d, 60) >= 0);
    kw_timer_init(t, timer_fn, NULL);
    kw_timer_start(t, 60, 0);
    return 0;
}

static kw_fs_t fs;

static int a_open_file(int argc, char **argv)
{
    kw_file_t *f = (kw_file_t *)kw_mod_malloc(sizeof(*f), own());

    (void)argc;
    (void)argv;
    CHECK(f && kw_fs_open(&fs, f, "/x", KW_FS_O_WRONLY | KW_FS_O_CREAT) == KW_OK && kw_fs_write(f, "abcd", 4) == 4);
    return 0;
}

static uint8_t *left;

static int d_init(void)
{
    const void *self = own();
    uint8_t *p = (uint8_t *)kw_mod_malloc(100, self), *q = (uint8_t *)kw_mod_calloc(3, 50, self), *r;
    uint32_t i;

    CHECK(p && q && (((uintptr_t)p | (uintptr_t)q) & 7u) == 0u);
    for (i = 0; i < 150u && !q[i]; i++) { }
    CHECK(i == 150u);
    memset(p, 0x11, 100);
    r = (uint8_t *)kw_mod_realloc(p, 5000, self);       /* moves: q is behind it */
    CHECK(r && r != p && r[0] == 0x11 && r[99] == 0x11);
    CHECK(kw_mod_realloc(r, 40, self) == r && r[39] == 0x11);
    p = (uint8_t *)kw_mod_malloc_aligned(256, 30, self);
    CHECK(p && ((uintptr_t)p & 255u) == 0u);
    memset(p, 0x22, 30);
    r = (uint8_t *)kw_mod_realloc(p, 200000, self);
    CHECK(r == NULL && p[29] == 0x22);                  /* too large: it stays */
    r = (uint8_t *)kw_mod_realloc(p, 3000, self);
    CHECK(r && r[0] == 0x22 && r[29] == 0x22);
    kw_mod_free(q);                                     /* from the middle of the list */
    CHECK(kw_mod_realloc(NULL, 0, self) == NULL);
    q = (uint8_t *)kw_mod_realloc(NULL, 10, self);
    CHECK(q && kw_mod_realloc(q, 0, self) == NULL);
    kw_mod_free(NULL);
    left = (uint8_t *)kw_mod_malloc(10, self);
    return 0;
}

static void d_exit(void)
{
    left[0] = 1;
}

static int d_nothing(void) { return 0; }
static void d_leave(void) { }
static int d_fail(void) { return kw_mod_malloc(500, own()) ? -9 : 0; }

static const uintptr_t code[] = { (uintptr_t)d_init, (uintptr_t)d_exit, (uintptr_t)d_fail, (uintptr_t)a_two_threads,
                                  (uintptr_t)d_nothing, (uintptr_t)d_leave, (uintptr_t)a_heap_thread, (uintptr_t)d_objects,
                                  (uintptr_t)a_open_file };
uintptr_t kw_mod_host_fn(uint32_t index) { return index < ELEMENTS(code) ? code[index] : 0; }

/* ---- the tests */
static void test_blocks_of_a_driver(void)
{
    static uint8_t arena[8000] __attribute__((aligned(8)));
    uint32_t before = kw_sys_heap.free_bytes, n, free_of_arena;
    struct kw_heap_info info;

    /* 1. The block of the module from the system heap, too: there is no fixed share. */
    CHECK(kw_mod_init(NULL, 0) == KW_OK);
    CHECK(kw_mod_free_bytes() == before);
    n = make("drv", KW_MOD_DRIVER, 0, 1);
    CHECK(kw_mod_load(file, n, 0, NULL) == KW_OK);
    CHECK((uint8_t *)own() >= ram && (uint8_t *)own() < ram + sizeof(ram));
    CHECK(kw_mod_init(arena, sizeof(arena)) == KW_EBUSY);
    CHECK(kw_sys_heap.free_bytes < before - 5000u);
    CHECK(kw_mod_unload("drv") == KW_OK);
    CHECK(kw_sys_heap.free_bytes == before);
    CHECK(kw_heap_info(&kw_sys_heap, KW_HEAP_ALL, &info) == KW_OK && info.used_blocks == 0u);

    /* 2. init() refuses: what it has taken by then is freed. */
    n = make("no", KW_MOD_DRIVER, 2, -1);
    CHECK(kw_mod_load(file, n, 0, NULL) == -9);
    CHECK(kw_sys_heap.free_bytes == before);

    /* 3. With an arena of its own the loader takes nothing else from the system heap than kw_malloc(). */
    CHECK(kw_mod_init(arena, sizeof(arena)) == KW_OK);
    free_of_arena = kw_mod_free_bytes();
    CHECK(free_of_arena < sizeof(arena));
    n = make("drv", KW_MOD_DRIVER, 0, 1);
    CHECK(kw_mod_load(file, n, 0, NULL) == KW_OK);
    CHECK((uint8_t *)own() >= arena && (uint8_t *)own() < arena + sizeof(arena));
    CHECK(kw_sys_heap.free_bytes < before && kw_mod_free_bytes() < free_of_arena);
    CHECK(kw_mod_unload("drv") == KW_OK);
    CHECK(kw_sys_heap.free_bytes == before && kw_mod_free_bytes() == free_of_arena);
    CHECK(kw_mod_init(NULL, 0) == KW_OK);
    CHECK(fatal == 0);
}

static void test_bad_calls(void)
{
    uint32_t before = kw_sys_heap.free_bytes, n = make("drv", KW_MOD_DRIVER, 0, 1), held;
    uint8_t *p, *q;
    const void *self;

    CHECK(kw_mod_malloc(10, &before) == NULL);          /* nobody's address */
    CHECK(kw_mod_malloc(10, NULL) == NULL);
    CHECK(kw_sys_heap.free_bytes == before);
    CHECK(kw_mod_load(file, n, 0, NULL) == KW_OK);
    self = own();
    CHECK(kw_mod_malloc(0, self) == NULL && kw_mod_malloc(0xFFFFFFFFu, self) == NULL && kw_mod_malloc(200000, self) == NULL);
    CHECK(kw_mod_calloc(0x10000u, 0x10001u, self) == NULL && kw_mod_calloc(0, 1, self) == NULL);
    CHECK(kw_mod_malloc_aligned(0, 8, self) == NULL && kw_mod_malloc_aligned(24, 8, self) == NULL &&
          kw_mod_malloc_aligned(0x80000000u, 8, self) == NULL && kw_mod_malloc_aligned(64, 0, self) == NULL);
    p = (uint8_t *)kw_mod_malloc(50, self);
    q = (uint8_t *)kw_mod_malloc_aligned(128, 50, self);
    CHECK(p && q && kw_mod_realloc(p, 0xFFFFFFF0u, self) == NULL);
    kw_mod_free(p);
    kw_mod_free(p);
    CHECK(fatal == 1);
    kw_mod_free(q);
    kw_mod_free(q);
    CHECK(fatal == 2);
    /* a block that was given back, and whose place belongs to the firmware now: it keeps its size */
    p = (uint8_t *)kw_mod_malloc(400, self);
    CHECK(p != NULL);
    kw_mod_free(p);
    q = (uint8_t *)kw_malloc(400 + 2u * sizeof(uintptr_t));
    CHECK(q == p - 2u * sizeof(uintptr_t));
    memset(q, 0, 400 + 2u * sizeof(uintptr_t));
    held = kw_sys_heap.free_bytes;
    CHECK(kw_mod_realloc(p, 40, self) == NULL && fatal == 3 && kw_sys_heap.free_bytes == held);
    CHECK(kw_mod_realloc(p, 1000, self) == NULL && fatal == 4 && kw_sys_heap.free_bytes == held);
    kw_free(q);
    CHECK(kw_mod_unload("drv") == KW_OK);
    CHECK(kw_sys_heap.free_bytes == before);

    /* The module has written in front of its newer block: reported once, and the module goes all the same. */
    n = make("wild", KW_MOD_DRIVER, 4, 5);
    CHECK(kw_mod_load(file, n, 0, NULL) == KW_OK);
    p = (uint8_t *)kw_mod_malloc(50, own());
    q = (uint8_t *)kw_mod_malloc(50, own());
    CHECK(p && q);
    memset(q - sizeof(uintptr_t), 0, sizeof(uintptr_t));
    fatal = 0;
    CHECK(kw_mod_unload("wild") == KW_OK);
    CHECK(fatal == 1);
    kw_free(q - 2u * sizeof(uintptr_t));                /* the two blocks that are lost, by the start that the heap knows */
    kw_free(p - 2u * sizeof(uintptr_t));
    CHECK(kw_sys_heap.free_bytes == before);
    fatal = 0;
}

/* What a module leaves behind in the memory that it has from kw_malloc() goes with it, before that memory is free. */
static void test_objects_in_the_heap(void)
{
    static uint8_t disk_mem[64 * 512];
    static kw_ramdisk_t disk;
    uint32_t before = kw_sys_heap.free_bytes, n = make("ht", KW_MOD_APP, 6, -1), seen;
    int result = 9;
    void *p;

    CHECK(kw_mod_load(file, n, 0, NULL) == KW_OK && kw_mod_wait("ht", &result, 2000) == KW_OK && result == 0);
    seen = GET(rounds);
    CHECK(seen > 0u && kw_sys_heap.free_bytes == before);
    (void)kw_thread_sleep(20);
    CHECK(GET(rounds) == seen);                         /* the thread has ended, too */

    CHECK(kw_sys_workq_start() == KW_OK);
    n = make("dw", KW_MOD_DRIVER, 7, 5);
    CHECK(kw_mod_load(file, n, 0, NULL) == KW_OK && kw_mod_unload("dw") == KW_OK);
    CHECK(kw_sys_heap.free_bytes == before);
    (void)kw_thread_sleep(100);
    CHECK(late == 0u);

    memset(disk_mem, 0xFF, sizeof(disk_mem));
    CHECK(kw_ramdisk_init(&disk, disk_mem, sizeof(disk_mem), 512, 64) == KW_OK);
    CHECK(kw_fs_mount(&fs, &disk.dev, 1) == KW_OK);
    n = make("fi", KW_MOD_APP, 8, -1);
    CHECK(kw_mod_load(file, n, 0, NULL) == KW_OK && kw_mod_wait("fi", &result, 2000) == KW_OK && result == 0);
    CHECK(fs.files == NULL && kw_sys_heap.free_bytes == before);
    p = kw_malloc(60000);
    CHECK(p != NULL);
    if (p)
        memset(p, 0x5A, 60000);
    CHECK(kw_fs_write_file(&fs, "/other", "y", 1) >= 0);
    kw_free(p);
    CHECK(kw_fs_unmount(&fs) == KW_OK && fatal == 0);
}

/* A thread of the firmware that waits at a semaphore in a block of the module. */
static kw_sem_t *in_block;
static void waiter(void *arg) { (void)arg; (void)kw_sem_take(in_block, KW_FOREVER); }

/* A module that is stuck gets nothing more and gives nothing back: its blocks are the same until it can go. */
static void test_stuck_module(void)
{
    static kw_thread_t t;
    static uint8_t stack[HEAP_STACK] __attribute__((aligned(16)));
    uint32_t before = kw_sys_heap.free_bytes, n = make("dw", KW_MOD_DRIVER, 7, 5), held;
    kw_mod_status_t st;
    uint8_t *p;

    late = 0;
    CHECK(kw_mod_load(file, n, 0, NULL) == KW_OK);
    p = (uint8_t *)kw_mod_malloc(2000, own());
    in_block = (kw_sem_t *)(void *)p;
    CHECK(p != NULL);
    kw_sem_init(in_block, 0, 1);
    CHECK(kw_thread_create(&t, "waiter", waiter, NULL, stack, sizeof(stack), 5, KW_AFFINITY_ANY) == KW_OK);
    (void)kw_thread_sleep(3);
    CHECK(kw_mod_unload("dw") == KW_ETIMEOUT && kw_mod_list(&st, 1) == 1u && st.state == KW_MOD_STATE_STUCK);
    held = kw_sys_heap.free_bytes;
    CHECK(kw_mod_malloc(8, own()) == NULL && kw_mod_realloc(p, 8, own()) == NULL && kw_mod_realloc(p, 4000, own()) == NULL);
    kw_mod_free(p);
    CHECK(kw_sys_heap.free_bytes == held && fatal == 0);
    CHECK(kw_sem_give(in_block) == KW_OK && kw_thread_join(&t, 2000) == KW_OK);
    CHECK(kw_mod_unload("dw") == KW_OK && kw_sys_heap.free_bytes == before && late == 0u);
}

/* A program that is killed while its two threads allocate and free on all cores: whatever a thread was doing, no block is
 * lost and none is freed twice. program: number of its main() in code[]; one has its second thread in a heap block. */
static void killed_at_work(int program, uint32_t times)
{
    char *arg[] = { "x" };
    uint32_t before = kw_sys_heap.free_bytes, n = make("app", KW_MOD_APP, program, -1), i, seen;
    struct kw_heap_info info;

    for (i = 0; i < times; i++) {
        CHECK(kw_mod_load(file, n, 1, arg) == KW_OK);
        seen = GET(rounds);
        while (GET(rounds) - seen < 200u + 37u * i)
            (void)kw_thread_sleep(1);
        CHECK(kw_mod_unload("app") == KW_OK);
        if (kw_sys_heap.free_bytes != before)
            break;
    }
    CHECK(i == times);
    CHECK(kw_heap_info(&kw_sys_heap, KW_HEAP_ALL, &info) == KW_OK);
    CHECK(info.used_blocks == 0u && info.free_blocks == 3u);
    CHECK(fatal == 0);
}
static void test_killed_at_work(void) { killed_at_work(3, 40); }
static void test_killed_in_the_heap(void) { killed_at_work(6, 40); }

KW_TESTS_BEGIN
    KW_TEST(test_blocks_of_a_driver)
    KW_TEST(test_bad_calls)
    KW_TEST(test_objects_in_the_heap)
    KW_TEST(test_stuck_module)
    KW_TEST(test_killed_at_work)
    KW_TEST(test_killed_in_the_heap)
KW_TESTS_END

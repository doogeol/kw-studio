/* Modules and triggers (kw/kw_trig.h): what a module leaves in the triggers when it goes, and what a trigger refuses to
 * modules. The loader, the kernel and the soft stage are those of the firmware; the frames start in the handler of a line.
 *
 * As in test_module.c the image of a module holds no code: init() and exit() are functions of this file, and the objects of the
 * module lie in its .bss. Its exit() takes nothing back, unless a test says so. After each unload another module fills the same
 * memory, frames go on, and nobody may have written there; the build with the address checks of the compiler (module_trig_asan)
 * also finds a read.
 *
 *   test_jobs             jobs of the module in every mode, and jobs of the firmware that lead into the module
 *   test_lists            the standing list, and one that waits for the next frame
 *   test_waiting          SOFT work whose turn has not come, of the module and in a trigger of the module
 *   test_running          a job and a list whose function runs on another core while the module goes
 *   test_stuck            the same for longer than the loader waits
 *   test_own_trigger      a trigger of the module with jobs of the firmware
 *   test_own_trigger_runs the same while its ISR stage is at work
 *   test_owner_goes       a thread takes back its job, or waits for it, while the module with the trigger goes
 *   test_flags            KW_TRIG_MOD_NO_ISR and KW_TRIG_MOD_NO_ATTACH
 *   test_exit             the regular way: exit() takes back what the module has posted
 *   test_any_moment       a thread of the module posts, lists change and frames start while the module goes
 * 모듈과 트리거(kw/kw_trig.h)를 시험한다. 모듈 제거 시 트리거에 남는 항목과 트리거가 모듈에 거부하는 작업을 확인한다. 로더,
 * 커널, 소프트 단계는 실제 펌웨어의 것이며 라인 핸들러에서 프레임을 시작한다. test_module.c처럼 모듈 이미지에는 코드가 없다.
 * init()과 exit()는 이 파일의 함수이고 모듈 객체는 .bss에 있다. 별도 지정이 없으면 exit()에서 아무것도 회수하지 않는다.
 * 언로드할 때마다 다른 모듈이 같은 메모리를 채운 상태에서 프레임이 계속된다. 이때 아무도 그곳에 쓰면 안 된다. 컴파일러의 주소
 * 검사를 켠 빌드(module_trig_asan)는 읽기까지 찾아낸다. test_jobs는 모든 모드의 모듈 작업과 모듈로 이어지는 펌웨어 작업을
 * 검사한다. test_lists는 상시 목록과 다음 프레임을 기다리는 목록을 검사한다. test_waiting은 아직 차례가 오지 않은 모듈의 SOFT
 * 작업과 모듈 트리거의 SOFT 작업을 검사한다. test_running은 모듈 제거 중 다른 코어에서 함수가 실행되는 작업과 목록을 검사한다.
 * test_stuck은 같은 상황에서 로더의 대기 시간을 넘긴다. test_own_trigger는 펌웨어 작업이 있는 모듈의 트리거를,
 * test_own_trigger_runs는 같은 트리거의 ISR 단계가 실행 중인 경우를 검사한다. test_owner_goes는 트리거가 속한 모듈을 제거하는
 * 동안 스레드가 자기 작업을 회수하거나 기다리는 경우다. test_flags는 KW_TRIG_MOD_NO_ISR과 KW_TRIG_MOD_NO_ATTACH를 검사한다.
 * test_exit는 exit()가 모듈이 등록한 항목을 정상 회수하는 경우다. test_any_moment는 모듈을 제거하는 동안 모듈 스레드가 작업을
 * 등록하고 목록이 바뀌며 프레임이 시작되는 경우다. */
#include "kw_test.h"
#include <kw/crc.h>
#include <kw/kw_arch.h>
#include <kw/kw_module.h>
#include <kw/kw_trig.h>
#include <kw/kw_work.h>
#include "devicetree_facts.h"

#if defined(__has_feature)
#if __has_feature(address_sanitizer) && !defined(__SANITIZE_ADDRESS__)
#define __SANITIZE_ADDRESS__ 1
#endif
#endif
#ifdef __SANITIZE_ADDRESS__
#include <sanitizer/asan_interface.h>
const char *__asan_default_options(void);
const char *__asan_default_options(void) { return "symbolize=0"; }      /* the program that finds the names would hang
     * 이름을 찾는 프로그램이 멈출 수 있다 */
#else
#define __asan_poison_memory_region(p, n)   ((void)(p), (void)(n))
#define __asan_unpoison_memory_region(p, n) ((void)(p), (void)(n))
#endif

#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)
#define COUNT(x)  (void)__atomic_add_fetch(&(x), 1u, __ATOMIC_SEQ_CST)
#define AWAIT_TICKS 20000u
#define AWAIT(cond) do { \
        uint32_t left_ = AWAIT_TICKS; \
        int met_; \
        while (!(met_ = (cond) ? 1 : 0) && left_--) \
            (void)kw_thread_sleep(1); \
        CHECK(met_); \
    } while (0)

/* ---- the module ---------------------------------------------------------
 * 모듈 */
struct module_mem {                                     /* what a module may have in its .bss
                                                         * 모듈의 .bss에 들어갈 수 있는 내용 */
    kw_trig_job_t j[8];
    kw_trig_ent_t ent[2];
    kw_trig_set_t set;
    kw_trig_t trig;
    kw_trig_cfg_t cfg;
    kw_sem_t sem;
    kw_work_t work;
    kw_thread_t thread;
    uint8_t stack[4096] __attribute__((aligned(16)));
};
#define IMAGE_WORDS 16u
#define BSS_WORDS   (((uint32_t)sizeof(struct module_mem) + 16u) / 4u)

static struct module_mem *mem;                          /* of the module that is loaded, or was the last one
                                                         * 현재 로드된 모듈 또는 마지막으로 로드한 모듈의 것 */
static void (*setup)(void), (*leave)(void);             /* what its init() and exit() do; may be NULL
                                                         * 해당 모듈의 init()과 exit() 동작으로 NULL이어도 된다 */
static uint32_t exits;

/* Its block is the newest one while init() runs.
 * init()이 실행되는 동안에는 이 모듈 블록이 가장 최근 블록이다. */
static void *own(void)
{
    kw_mod_status_t st;

    CHECK(kw_mod_list(&st, 1) == 1);
    return (void *)(((uintptr_t)st.base + 4u * IMAGE_WORDS + 15u) & ~(uintptr_t)15u);
}

static int d_init(void)
{
    mem = (struct module_mem *)own();
    if (setup != NULL)
        setup();
    return 0;
}
static void d_exit(void)
{
    COUNT(exits);
    if (leave != NULL)
        leave();
}
static int d_fill(void) { memset(own(), 0x5A, sizeof(struct module_mem)); return 0; }
static void d_nothing(void) { }

uintptr_t kw_mod_host_fn(uint32_t index);
uintptr_t kw_mod_host_fn(uint32_t index)
{
    return index == 0u ? (uintptr_t)d_init : index == 1u ? (uintptr_t)d_exit : index == 2u ? (uintptr_t)d_fill : (uintptr_t)d_nothing;
}

static uint8_t arena[65536] __attribute__((aligned(32)));
static uint32_t free0;

static int load(const char *name, uint16_t init, uint16_t done)
{
    static uint8_t f[KW_MOD_HDR_SIZE + KW_MOD_NAME_LEN + 4u * IMAGE_WORDS + 4u];
    kw_mod_header_t h;
    uint32_t crc;

    memset(f, 0, sizeof(f));
    memset(&h, 0, sizeof(h));
    h.magic[0] = 'K';
    h.magic[1] = 'W';
    h.abi = KW_MOD_ABI;
    h.cpu = KW_CPU_KIND_HOST;
    h.image_words = h.text_words = IMAGE_WORDS;
    h.bss_words = (uint16_t)BSS_WORDS;
    h.entry = init;
    h.exit = done;
    h.type = KW_MOD_DRIVER;
    h.version = 1;
    h.align = 4;
    memcpy(f, &h, sizeof(h));
    strcpy((char *)f + sizeof(h), name);
    crc = kw_crc32(0, f, sizeof(f) - 4u);
    memcpy(f + sizeof(f) - 4u, &crc, 4);
    return kw_mod_load(f, sizeof(f), 0, NULL);
}

static void load_mod(void (*with)(void))
{
    setup = with;
    CHECK(load("mod", 0, 1) == KW_OK);
}

static int unload_mod(void) { return kw_mod_unload("mod"); }

static int state(void)
{
    kw_mod_status_t st;

    return kw_mod_list(&st, 1) != 0u ? st.state : 0;
}

/* ---- the firmware -------------------------------------------------------
 * 펌웨어 */
static const kw_trig_cfg_t cfg = { .name = "fw", .wq = &kw_sys_workq, .max_hard = 8, .max_soft = 8, .max_jobs = 12 };
static kw_trig_t trig, spare;                           /* spare: a second one in the register
                                                         * spare는 목록에 두 번째로 등록한 트리거다. */
static kw_trig_job_t j_fw;
static uint32_t fw_runs, runs, work_runs;

int kw_soc_irq(uint32_t line)
{
    if (line != KW_DT_SOURCE_IRQ)
        return 0;
    kw_trig_fire(&trig);
    return 1;
}

static void frame(void)
{
    uint32_t n = kw_trig_frame(&trig) + 1u;

    kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
    CHECK(kw_trig_wait(&trig, n, AWAIT_TICKS) == KW_OK);
}

static void fw_fn(const kw_trig_ctx_t *c, void *arg) { (void)c; (void)arg; COUNT(fw_runs); }
static void mod_fn(const kw_trig_ctx_t *c, void *arg) { (void)c; (void)arg; COUNT(runs); }
static void mod_work(kw_work_t *w) { (void)w; COUNT(work_runs); }

static void job(kw_trig_job_t *j, uint8_t mode, void (*fn)(const kw_trig_ctx_t *, void *), void *arg, uint16_t period, uint16_t count)
{
    const kw_trig_ent_t e = { .fn = fn, .arg = arg, .bits = 1u, .mode = mode };

    kw_trig_job_init(j, &e, period, count);
}

/* The triggers of the firmware, with a job that runs in every frame.
 * 매 프레임 실행되는 작업을 가진 펌웨어 트리거들. */
static void begin(void)
{
    static const kw_trig_cfg_t none = { .max_jobs = 1 };

    leave = NULL;
    PUT(fw_runs, 0u);
    PUT(runs, 0u);
    CHECK(kw_trig_init(&trig, &cfg) == KW_OK && kw_trig_init(&spare, &none) == KW_OK);
    CHECK(kw_arch_irq_enable(KW_DT_SOURCE_IRQ, KW_DT_SOURCE_IRQ_PRIO) == KW_OK);
    job(&j_fw, KW_TRIG_ISR, fw_fn, NULL, 1, 0);
    CHECK(kw_trig_attach(&trig, &j_fw, NULL) == KW_OK);
    frame();
}

/* Nothing leads to the module that has gone: frames go on over its memory, which is somebody else's now.
 * 제거된 모듈로 이어지는 참조가 없어야 한다. 다른 쪽이 그 메모리를 사용하는 동안 프레임이 계속된다. */
static void gone(void)
{
    const uint8_t *p = (const uint8_t *)mem;
    uint32_t before = GET(fw_runs), runs0 = GET(runs), wrong = 0, i;

    CHECK(state() == 0 && kw_mod_free_bytes() == free0);
    CHECK(load("fill", 2, 3) == KW_OK && kw_mod_base(mem) != NULL);
    __asan_poison_memory_region(mem, sizeof(*mem));
    for (i = 0; i < 5u; i++)
        frame();
    CHECK(kw_trig_purge_range(1, 2) == 0);              /* walks everything that is left / 남은 것을 모두 순회한다 */
    CHECK(kw_trig_find("no such trigger") == NULL);
    __asan_unpoison_memory_region(mem, sizeof(*mem));
    for (i = 0; i < sizeof(*mem); i++)
        wrong += p[i] != 0x5Au;
    CHECK(wrong == 0u);
    CHECK(GET(fw_runs) == before + 5u && GET(runs) == runs0);
    CHECK(kw_mod_unload("fill") == KW_OK && kw_mod_free_bytes() == free0);
}

static void finish(void)
{
    CHECK(trig.n_jobs == 1u && trig.n_rep_hard == 1u && trig.n_rep_soft == 0u);
    CHECK(kw_trig_cancel(&j_fw, NULL) == KW_TRIG_REMOVED && trig.head == NULL && trig.tail == NULL);
    CHECK(kw_trig_destroy(&trig) == KW_OK && kw_trig_destroy(&spare) == KW_OK);
}

/* ---- jobs ---------------------------------------------------------------
 * 작업 */
static void setup_jobs(void)
{
    kw_trig_job_t *j = mem->j;

    kw_sem_init(&mem->sem, 0, 100000);
    kw_work_init(&mem->work, mod_work);
    job(&j[0], KW_TRIG_ISR, mod_fn, NULL, 1, 0);
    job(&j[1], KW_TRIG_SOFT, mod_fn, NULL, 1, 0);
    job(&j[2], KW_TRIG_WORK, NULL, &mem->work, 2, 0);
    job(&j[3], KW_TRIG_SEM, NULL, &mem->sem, 3, 0);
    job(&j[4], KW_TRIG_ISR, mod_fn, NULL, 0, 0);
    CHECK(kw_trig_attach(&trig, &j[0], NULL) == KW_OK && kw_trig_attach(&trig, &j[1], NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, &j[2], NULL) == KW_OK && kw_trig_attach(&trig, &j[3], NULL) == KW_OK);
    CHECK(kw_trig_post_in(&trig, &j[4], KW_CFG_TRIG_HORIZON, NULL) == KW_OK);
}

static void test_jobs(void)
{
    static kw_trig_job_t to_sem, to_fn, far;            /* of the firmware / 펌웨어 소유 */
    uint32_t round, i;

    begin();
    job(&far, KW_TRIG_ISR, fw_fn, NULL, 0, 0);
    for (round = 0; round < 4u; round++) {
        PUT(runs, 0u);
        PUT(work_runs, 0u);
        load_mod(setup_jobs);
        /* The argument leads into the module; the function does, and it never runs.
         * 인수가 모듈을 가리키는 경우와 함수가 모듈을 가리키는 경우다. 함수는 실행되지 않는다. */
        job(&to_sem, KW_TRIG_SEM, NULL, &mem->sem, 1, 0);
        job(&to_fn, KW_TRIG_ISR, (void (*)(const kw_trig_ctx_t *, void *))(uintptr_t)mem, NULL, 0, 0);
        CHECK(kw_trig_attach(&trig, &to_sem, NULL) == KW_OK && kw_trig_post_in(&trig, &to_fn, 100, NULL) == KW_OK);
        CHECK(kw_trig_post_in(&trig, &far, 100, NULL) == KW_OK);
        CHECK(trig.n_jobs == 9u);
        for (i = 0; i < round * 2u; i++) {
            frame();
            (void)kw_thread_sleep(1);                   /* the item leaves its queue before it is submitted again
                                                         * 항목은 다시 제출되기 전에 큐에서 빠진다 */
        }
        CHECK(GET(runs) == round * 4u && mem->sem.count >= round * 2u);
        AWAIT(GET(work_runs) == round);
        CHECK(unload_mod() == KW_OK);
        CHECK(trig.n_jobs == 2u);
        CHECK(kw_trig_cancel(&to_sem, NULL) == KW_TRIG_IDLE && kw_trig_cancel(&to_fn, NULL) == KW_TRIG_IDLE);
        gone();
        CHECK(kw_trig_cancel(&far, NULL) == KW_TRIG_REMOVED);
        CHECK(GET(work_runs) == round);
    }
    finish();
}

/* ---- standing lists ------------------------------------------------------
 * 상시 목록 */
static void setup_list(void)
{
    mem->ent[0] = (kw_trig_ent_t){ .fn = mod_fn, .mode = KW_TRIG_ISR };
    mem->ent[1] = (kw_trig_ent_t){ .fn = mod_fn, .mode = KW_TRIG_SOFT };
    mem->set = (kw_trig_set_t){ mem->ent, 1, 1, 0 };
}

/* A swap inside a frame waits for the next one.
 * 프레임 안에서 교체하면 다음 프레임까지 기다린다. */
static void swap_fn(const kw_trig_ctx_t *c, void *arg)
{
    CHECK(kw_trig_set_swap(c->trig, (const kw_trig_set_t *)arg, NULL) == 1);
}

static void test_lists(void)
{
    static const kw_trig_ent_t fw_ent = { .fn = fw_fn, .mode = KW_TRIG_ISR };
    static const kw_trig_set_t fw_set = { &fw_ent, 1, 0, 0 };
    static kw_trig_set_t half;                          /* of the firmware, with the entries of the module
                                                         * 모듈 항목을 담은 펌웨어 목록 */
    static struct { kw_trig_set_t set; uint8_t rest[64]; } old __attribute__((aligned(64)));
    kw_trig_job_t j;
    uint32_t round, before;
    int now;

    begin();
    for (round = 0; round < 6u; round++) {
        kw_trig_set_t *set;

        now = round < 3u;
        PUT(runs, 0u);
        load_mod(setup_list);
        half = mem->set;
        set = round % 3u == 1u ? &half : &mem->set;
        if (round % 3u == 2u)                           /* the list of the module has the entries of the firmware
                                                         * 모듈 목록에 펌웨어 항목이 있다 */
            mem->set = fw_set;
        if (now) {                                      /* it is the list of the trigger / 트리거의 목록이다 */
            CHECK(kw_trig_set_swap(&trig, set, NULL) == 0);
            frame();
            frame();
            CHECK(GET(runs) == (round == 2u ? 0u : 4u));
        } else {                                        /* the next frame would be its first / 다음 프레임이 첫 실행 차례다 */
            CHECK(kw_trig_set_swap(&trig, &fw_set, NULL) == 0);
            job(&j, KW_TRIG_ISR, swap_fn, set, 0, 0);
            CHECK(kw_trig_attach(&trig, &j, NULL) == KW_OK);
            frame();
            CHECK(trig.has_next == 1u && trig.next_set == set);
        }
        before = GET(fw_runs);
        CHECK(unload_mod() == KW_OK);
        CHECK(GET(fw_runs) == before);
        CHECK(trig.set == (now ? NULL : &fw_set) && trig.next_set != set);
        gone();                                         /* without a list: the entry of fw_set does not run either
                                                         * 목록이 없으면 fw_set의 항목도 실행되지 않는다 */
        CHECK(trig.set == NULL && trig.has_next == 0u);
    }
    /* A list of the firmware stays.
     * 펌웨어의 목록은 유지된다. */
    CHECK(kw_trig_set_swap(&trig, &fw_set, NULL) == 0);
    load_mod(setup_list);
    CHECK(unload_mod() == KW_OK && trig.set == &fw_set);
    /* A list that was replaced inside a frame is free after that frame: the unload does not look into it.
     * 프레임 안에서 교체된 이전 목록은 프레임이 끝나면 해제할 수 있다. 언로드할 때 이 목록은 살펴보지 않는다. */
    old.set = fw_set;
    CHECK(kw_trig_set_swap(&trig, &old.set, NULL) == 0);
    job(&j, KW_TRIG_ISR, swap_fn, (void *)(uintptr_t)&fw_set, 0, 0);
    CHECK(kw_trig_attach(&trig, &j, NULL) == KW_OK);
    frame();
    load_mod(setup_list);
    old.set.ent = mem->ent;                             /* somebody else's data, which looks like a list of the module
                                                         * 모듈 목록처럼 보이지만 다른 쪽의 데이터다 */
    __asan_poison_memory_region(&old, sizeof(old));
    CHECK(unload_mod() == KW_OK);
    __asan_unpoison_memory_region(&old, sizeof(old));
    CHECK(trig.set == &old.set && trig.has_next == 1u && trig.next_set == &fw_set);
    CHECK(kw_trig_set_swap(&trig, NULL, NULL) == 0);
    finish();
}

/* ---- soft work that has not begun -----------------------------------------
 * 시작 전인 소프트 작업 */
static void setup_soft_job(void)
{
    job(&mem->j[0], KW_TRIG_SOFT, mod_fn, NULL, 1, 0);
    CHECK(kw_trig_attach(&trig, &mem->j[0], NULL) == KW_OK);
}
static void setup_soft_list(void)
{
    mem->ent[0] = (kw_trig_ent_t){ .fn = mod_fn, .mode = KW_TRIG_SOFT };
    mem->set = (kw_trig_set_t){ mem->ent, 0, 1, 0 };
    CHECK(kw_trig_set_swap(&trig, &mem->set, NULL) == 0);
}
static void setup_trigger(void);

static void test_waiting(void)
{
    static void (*const what[])(void) = { setup_soft_job, setup_soft_list };
    static kw_trig_job_t a;
    uint32_t i, n, key;

    begin();
    for (i = 0; i < 2u; i++) {
        load_mod(what[i]);
        n = kw_trig_frame(&trig) + 1u;
        kw_arch_irq_disable(KW_DT_TRIG_SOFT_IRQ);       /* holds the stage back / 단계 진행을 막는다 */
        kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
        AWAIT(kw_trig_frame(&trig) == n && GET(fw_runs) == n);
        CHECK(kw_trig_done(&trig) == n - 1u);
        CHECK(unload_mod() == KW_OK);
        CHECK(trig.soft[0] == NULL && trig.soft_set[1].set == NULL && trig.set == NULL && trig.n_jobs == 1u);
        CHECK(load("fill", 2, 3) == KW_OK);
        __asan_poison_memory_region(mem, sizeof(*mem));
        CHECK(kw_arch_irq_enable(KW_DT_TRIG_SOFT_IRQ, KW_DT_TRIG_SOFT_IRQ_PRIO) == KW_OK);
        CHECK(kw_trig_wait(&trig, n, AWAIT_TICKS) == KW_OK);
        __asan_unpoison_memory_region(mem, sizeof(*mem));
        CHECK(GET(runs) == 0u && kw_mod_unload("fill") == KW_OK);
        gone();
    }
    /* A trigger of the module stands in the queue of the stage: it cannot go.
     * 모듈의 트리거가 해당 단계의 큐에 있어 제거할 수 없다. */
    CHECK(kw_thread_set_affinity(NULL, 1u << KW_CFG_IRQ_CORE) == KW_OK);
    load_mod(setup_trigger);
    job(&a, KW_TRIG_SOFT, fw_fn, NULL, 0, 0);
    CHECK(kw_trig_attach(&mem->trig, &a, NULL) == KW_OK);
    kw_arch_irq_disable(KW_DT_TRIG_SOFT_IRQ);
    key = kw_irq_lock();
    kw_trig_fire(&mem->trig);
    kw_irq_unlock(key);
    n = GET(fw_runs);
    CHECK(kw_trig_purge_range((uintptr_t)mem, (uintptr_t)mem + sizeof(*mem)) == -1);
    CHECK(kw_trig_find("mod") == &mem->trig && mem->trig.n_jobs == 1u);
    CHECK(kw_arch_irq_enable(KW_DT_TRIG_SOFT_IRQ, KW_DT_TRIG_SOFT_IRQ_PRIO) == KW_OK);
    CHECK(kw_trig_wait(&mem->trig, 1, AWAIT_TICKS) == KW_OK && GET(fw_runs) == n + 1u);
    CHECK(unload_mod() == KW_OK && kw_trig_find("mod") == NULL);
    gone();
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
    finish();
}

/* ---- something of the module is at work -----------------------------------
 * 모듈의 일부가 동작 중인 경우 */
#if NCORES > 1
#define OTHER_CORE (1u << ((KW_CFG_IRQ_CORE + 1u) % NCORES))
static uint32_t running, let_go, ended;
static kw_thread_t helper;
static uint32_t helper_stack[1024];

static void long_fn(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t left = 2000000000u;

    (void)c;
    (void)arg;
    COUNT(runs);
    PUT(running, 1u);
    while (GET(let_go) == 0u && --left != 0u)
        kw_arch_cpu_relax();
    CHECK(left != 0u);
    PUT(ended, 1u);
}

static void help(void (*fn)(void *), void *arg, uint8_t prio, uint32_t cores)
{
    CHECK(kw_thread_create(&helper, "helper", fn, arg, helper_stack, sizeof(helper_stack), prio, cores) == KW_OK);
}

/* Less urgent than the thread that unloads, and on its core: runs when that one sleeps, because something is at work.
 * 언로드 스레드와 같은 코어에서 더 낮은 우선순위로 동작한다. 진행 중인 작업 때문에 언로드 스레드가 잠들 때 실행된다. */
static void release_fn(void *arg)
{
    (void)arg;
    PUT(let_go, 1u);
}

static uint8_t run_mode;
static void setup_long_job(void)
{
    job(&mem->j[0], run_mode, long_fn, NULL, 1, 0);
    CHECK(kw_trig_attach(&trig, &mem->j[0], NULL) == KW_OK);
}
static void setup_long_list(void)
{
    mem->ent[0] = (kw_trig_ent_t){ .fn = long_fn, .mode = run_mode };
    mem->set = (kw_trig_set_t){ mem->ent, run_mode == KW_TRIG_ISR, run_mode == KW_TRIG_SOFT, 0 };
    CHECK(kw_trig_set_swap(&trig, &mem->set, NULL) == 0);
}

static void expect_long_run(void)
{
    PUT(runs, 0u);
    PUT(running, 0u);
    PUT(let_go, 0u);
    PUT(ended, 0u);
}

static void test_running(void)
{
    static void (*const what[])(void) = { setup_long_job, setup_long_list };
    uint32_t i;

    begin();
    CHECK(kw_thread_set_affinity(NULL, OTHER_CORE) == KW_OK);
    for (i = 0; i < 4u; i++) {
        run_mode = (i & 1u) != 0u ? KW_TRIG_SOFT : KW_TRIG_ISR;
        load_mod(what[i / 2u]);
        expect_long_run();
        kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
        while (GET(running) == 0u)
            (void)kw_thread_yield();
        help(release_fn, NULL, 14, OTHER_CORE);
        CHECK(unload_mod() == KW_OK);
        CHECK(GET(ended) == 1u);                        /* not a moment earlier / 그보다 조금이라도 일찍 실행되지 않는다 */
        PUT(let_go, 1u);
        CHECK(kw_thread_join(&helper, AWAIT_TICKS) == KW_OK);
        CHECK(kw_trig_wait(&trig, kw_trig_frame(&trig), AWAIT_TICKS) == KW_OK);
        CHECK(GET(runs) == 1u);                         /* it was not repeated / 반복되지 않았다 */
        gone();
    }
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
    finish();
}

/* Starts a frame itself and is the ISR stage then. Real code masks interrupts around the call; here they stay on, because the
 * ticker of the simulation waits for a core with masked interrupts, and the loader could count no ticks.
 * 프레임을 직접 시작하고 그때 ISR 단계 역할을 한다. 실제 코드에서는 호출 전후로 인터럽트를 마스킹하지만 여기서는 허용한다.
 * 시뮬레이션의 틱 발생기가 마스킹된 코어를 기다리므로 마스킹하면 로더가 틱을 셀 수 없다. */
static void fire_fn(void *arg) { kw_trig_fire((kw_trig_t *)arg); }

static void test_stuck(void)
{
    uint32_t i, n;

    begin();
    CHECK(kw_thread_set_affinity(NULL, 1u << KW_CFG_IRQ_CORE) == KW_OK);
    for (i = 0; i < 2u; i++) {
        run_mode = KW_TRIG_ISR;
        load_mod(i != 0u ? setup_long_list : setup_long_job);
        expect_long_run();
        n = exits;
        help(fire_fn, &trig, 5, OTHER_CORE);
        AWAIT(GET(running) == 1u);
        CHECK(unload_mod() == KW_ETIMEOUT && state() == KW_MOD_STATE_STUCK && exits == n + 1u);
        kw_mod_reap();
        CHECK(state() == KW_MOD_STATE_STUCK && GET(ended) == 0u);
        PUT(let_go, 1u);
        CHECK(kw_thread_join(&helper, AWAIT_TICKS) == KW_OK);
        if (i == 0u) {                                  /* the unload that failed has stopped the repetition all the same
                                                         * 언로드가 실패해도 반복은 중단됐다 */
            frame();
            CHECK(GET(runs) == 1u);
        }
        CHECK(unload_mod() == KW_OK && exits == n + 1u);
        gone();
    }
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
    finish();
}
#endif

/* ---- a trigger of the module -----------------------------------------------
 * 모듈의 트리거 */
static void setup_trigger(void)
{
    mem->cfg = (kw_trig_cfg_t){ .name = "mod", .max_hard = 4, .max_soft = 4, .max_jobs = 8 };
    CHECK(kw_trig_init(&mem->trig, &mem->cfg) == KW_OK);
}

static void waiter(void *arg)
{
    CHECK(kw_trig_wait((kw_trig_t *)arg, 1000, 20) == KW_ETIMEOUT);
}

static void test_own_trigger(void)
{
    static kw_trig_job_t a[3];
    static kw_trig_t outside;                           /* in the firmware, but its constant part is in the module
                                                         * 펌웨어에 있으나 상수 부분은 모듈에 있다 */
    static kw_thread_t th;
    static uint32_t stack[1024];
    kw_trig_t *t;
    uint32_t round, i;

    begin();
    for (round = 0; round < 3u; round++) {
        load_mod(setup_trigger);
        t = kw_trig_find("mod");
        CHECK(t == &mem->trig);
        if (round == 1u) {
            CHECK(kw_trig_destroy(t) == KW_OK && kw_trig_init(&outside, &mem->cfg) == KW_OK);
            t = &outside;
        }
        job(&a[0], KW_TRIG_ISR, mod_fn, NULL, 1, 0);
        job(&a[1], KW_TRIG_SOFT, mod_fn, NULL, 0, 0);
        job(&a[2], KW_TRIG_ISR, mod_fn, NULL, 5, 7);
        CHECK(kw_trig_attach(t, &a[0], NULL) == KW_OK && kw_trig_post_in(t, &a[1], 9, NULL) == KW_OK);
        CHECK(kw_trig_post_in(t, &a[2], 3, NULL) == KW_OK);
        if (round == 2u) {                              /* a thread of the firmware waits there: its call has to end first
                                                         * 펌웨어 스레드가 그곳에서 기다린다. 해당 호출이 먼저 끝나야 한다 */
            CHECK(kw_thread_create(&th, "wait", waiter, t, stack, sizeof(stack), 5, KW_AFFINITY_ANY) == KW_OK);
            AWAIT(GET(t->evt.nwait) == 1u);
        }
        CHECK(unload_mod() == KW_OK);
        CHECK(kw_trig_find("mod") == NULL);
        for (i = 0; i < 3u; i++)
            CHECK(a[i].trig == NULL && kw_trig_cancel(&a[i], NULL) == KW_TRIG_IDLE);
        gone();
        if (round == 2u)
            CHECK(kw_thread_join(&th, AWAIT_TICKS) == KW_OK);
        CHECK(kw_trig_destroy(&mem->trig) == KW_EINVAL && kw_trig_destroy(&outside) == KW_EINVAL);
        /* The jobs are as good as new.
         * 작업들이 새것과 같은 상태다. */
        CHECK(kw_trig_attach(&trig, &a[0], NULL) == KW_OK && kw_trig_cancel(&a[0], NULL) == KW_TRIG_REMOVED);
    }
    finish();
}

/* The kernel calls this in kw_trig_cancel() and kw_trig_job_wait(). Place 0: it has seen that the job is posted, and holds no
 * lock.
 * 커널이 kw_trig_cancel()과 kw_trig_job_wait()에서 호출한다. 위치 0에서는 작업이 등록된 것을 확인했고 잡고 있는 잠금은 없다. */
void kw_trig_seam_owner(int place);
static uint32_t held, in_seam;
void kw_trig_seam_owner(int place)
{
    if (place != 0 || GET(held) == 0u)
        return;
    PUT(in_seam, 1u);
    while (GET(held) != 0u)
        (void)kw_thread_sleep(1);
}

static kw_trig_job_t j_taken;
static int taken;
static void take_back(void *arg) { taken = arg != NULL ? kw_trig_job_wait(&j_taken, 100) : kw_trig_cancel(&j_taken, NULL); }

static void test_owner_goes(void)
{
    static kw_thread_t th;
    static uint32_t stack[1024];
    const uint8_t *p;
    uint32_t round, i, wrong;

    begin();
    for (round = 0; round < 2u; round++) {
        load_mod(setup_trigger);
        job(&j_taken, KW_TRIG_ISR, fw_fn, NULL, 1, 0);
        CHECK(kw_trig_attach(&mem->trig, &j_taken, NULL) == KW_OK);
        PUT(in_seam, 0u);
        PUT(held, 1u);
        CHECK(kw_thread_create(&th, "take", take_back, round != 0u ? &j_taken : NULL, stack, sizeof(stack), 12, KW_AFFINITY_ANY) == KW_OK);
        AWAIT(GET(in_seam) == 1u);
        CHECK(unload_mod() == KW_OK && load("fill", 2, 3) == KW_OK);
        __asan_poison_memory_region(mem, sizeof(*mem));
        PUT(held, 0u);
        CHECK(kw_thread_join(&th, AWAIT_TICKS) == KW_OK);
        __asan_unpoison_memory_region(mem, sizeof(*mem));
        CHECK(taken == (round != 0u ? KW_OK : KW_TRIG_IDLE) && j_taken.trig == NULL);
        p = (const uint8_t *)mem;
        for (i = 0, wrong = 0; i < sizeof(*mem); i++)
            wrong += p[i] != 0x5Au;
        CHECK(wrong == 0u && kw_mod_unload("fill") == KW_OK);
        gone();
    }
    finish();
}

#if NCORES > 1
static void test_own_trigger_runs(void)
{
    static kw_trig_job_t a, b;

    begin();
    CHECK(kw_thread_set_affinity(NULL, 1u << KW_CFG_IRQ_CORE) == KW_OK);
    load_mod(setup_trigger);
    job(&a, KW_TRIG_ISR, long_fn, NULL, 1, 0);
    job(&b, KW_TRIG_ISR, mod_fn, NULL, 1, 0);
    CHECK(kw_trig_attach(&mem->trig, &a, NULL) == KW_OK && kw_trig_attach(&mem->trig, &b, NULL) == KW_OK);
    expect_long_run();
    help(fire_fn, &mem->trig, 5, OTHER_CORE);
    AWAIT(GET(running) == 1u);
    CHECK(unload_mod() == KW_ETIMEOUT && state() == KW_MOD_STATE_STUCK);
    CHECK(kw_trig_find("mod") == &mem->trig && mem->trig.n_jobs == 2u);     /* nothing has changed / 달라진 것이 없다 */
    PUT(let_go, 1u);
    CHECK(kw_thread_join(&helper, AWAIT_TICKS) == KW_OK);
    CHECK(mem->trig.done == 1u && GET(runs) == 2u);
    CHECK(unload_mod() == KW_OK && kw_trig_find("mod") == NULL);
    CHECK(kw_trig_cancel(&a, NULL) == KW_TRIG_IDLE && kw_trig_cancel(&b, NULL) == KW_TRIG_IDLE);
    gone();
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
    finish();
}
#endif

/* ---- what a trigger refuses -------------------------------------------------
 * 트리거가 거부하는 것 */
static void setup_mem(void) { }

static void test_flags(void)
{
    static const uint8_t flags[] = { 0, KW_TRIG_MOD_NO_ISR, KW_TRIG_MOD_NO_ATTACH, KW_TRIG_MOD_NO_ISR | KW_TRIG_MOD_NO_ATTACH };
    static kw_trig_cfg_t strict;
    static kw_trig_job_t j;
    kw_trig_t *const t = &spare;
    uint32_t i;

    begin();
    load_mod(setup_mem);
    kw_sem_init(&mem->sem, 0, 100);
    CHECK(kw_trig_destroy(&spare) == KW_OK);
    for (i = 0; i < 4u; i++) {
        const int isr = (flags[i] & KW_TRIG_MOD_NO_ISR) != 0u ? KW_EPERM : KW_OK;
        const int ever = (flags[i] & KW_TRIG_MOD_NO_ATTACH) != 0u ? KW_EPERM : KW_OK;
        void (*const inside)(const kw_trig_ctx_t *, void *) = (void (*)(const kw_trig_ctx_t *, void *))(uintptr_t)mem;
        kw_trig_job_t *m = &mem->j[0];

        strict = (kw_trig_cfg_t){ .max_hard = 4, .max_soft = 4, .max_jobs = 8, .flags = flags[i] };
        CHECK(kw_trig_init(t, &strict) == KW_OK);
        /* a job of the module: mode, period, count
         * 모듈 작업의 모드, 주기, 횟수 */
#define POSTED(j_, want) (kw_trig_post_in(t, j_, 1, NULL) == (want) && \
                          kw_trig_cancel(j_, NULL) == ((want) == KW_OK ? KW_TRIG_REMOVED : KW_TRIG_IDLE))
        job(m, KW_TRIG_ISR, mod_fn, NULL, 0, 0);
        CHECK(POSTED(m, isr));
        job(m, KW_TRIG_ISR, mod_fn, NULL, 1, 3);
        CHECK(POSTED(m, isr));
        job(m, KW_TRIG_ISR, mod_fn, NULL, 1, 0);
        CHECK(POSTED(m, isr != KW_OK ? isr : ever));
        job(m, KW_TRIG_SOFT, mod_fn, NULL, 2, 0);
        CHECK(POSTED(m, ever));
        job(m, KW_TRIG_SOFT, mod_fn, NULL, 2, 1);
        CHECK(POSTED(m, KW_OK));
        job(m, KW_TRIG_SEM, NULL, &mem->sem, 0, 0);
        CHECK(POSTED(m, KW_OK));
        job(m, KW_TRIG_SEM, NULL, &mem->sem, 1, 0);
        CHECK(POSTED(m, ever));
        /* its function in a job that lies elsewhere
         * 다른 곳의 작업에 들어 있는 모듈 함수 */
        job(&j, KW_TRIG_ISR, inside, NULL, 0, 0);
        CHECK(POSTED(&j, isr));
        job(&j, KW_TRIG_SOFT, inside, NULL, 1, 0);
        CHECK(POSTED(&j, ever));
        /* the firmware may, also with an argument in the module
         * 펌웨어는 인수가 모듈 안에 있어도 가능하다 */
        job(&j, KW_TRIG_ISR, fw_fn, NULL, 1, 0);
        CHECK(POSTED(&j, KW_OK));
        job(&j, KW_TRIG_SEM, NULL, &mem->sem, 1, 0);
        CHECK(POSTED(&j, KW_OK));
        CHECK(kw_trig_destroy(t) == KW_OK);
    }
    CHECK(kw_trig_init(&spare, &cfg) == KW_OK);
    CHECK(unload_mod() == KW_OK);
    gone();
    finish();
}

/* ---- the regular way ---------------------------------------------------------
 * 정상 처리 경로 */
static uint32_t taken_back;
static void leave_properly(void)
{
    uint32_t i;

    for (i = 0; i < 5u; i++) {
        if (kw_trig_cancel(&mem->j[i], NULL) != KW_TRIG_IDLE)
            COUNT(taken_back);
        CHECK(kw_trig_job_wait(&mem->j[i], AWAIT_TICKS) == KW_OK);
    }
}

static void test_exit(void)
{
    begin();
    load_mod(setup_jobs);
    leave = leave_properly;
    frame();
    CHECK(unload_mod() == KW_OK && GET(taken_back) == 5u);
    CHECK(trig.n_jobs == 1u);
    gone();
    finish();
}

/* ---- at any moment ------------------------------------------------------------
 * 임의 시점 */
static uint32_t unloaded, late_runs, any_runs, any_seed, any_used[6];

static void any_fn(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    COUNT(any_runs);
    if (GET(unloaded) != 0u)
        COUNT(late_runs);                               /* c->job is gone / c->job이 사라졌다 */
    else if (c->job != NULL && c->job->period == 0u)
        (void)kw_trig_post_in(c->trig, c->job, 1u + c->frame % 3u, NULL);
}

/* A thread of the module that never stops: posts, takes back, changes the list.
 * 모듈의 스레드가 쉬지 않고 등록, 회수, 목록 변경을 반복한다. */
static void any_main(void *arg)
{
    struct module_mem *m = (struct module_mem *)arg;
    uint32_t state = GET(any_seed), n = 0;

    for (;;) {
        kw_trig_job_t *j;

        state = state * 1103515245u + 12345u;           /* a module lives for a few ticks: it starts in another place each time
                                                         * 모듈은 몇 틱 동안만 유지되며 매번 다른 지점에서 시작한다 */
        n = state >> 16;
        j = &m->j[n / 7u % 6u];
        any_used[n / 7u % 6u]++;
        if (kw_trig_post_in(&trig, j, 1u + n % 4u, NULL) == KW_EBUSY && n % 3u == 0u)
            (void)kw_trig_cancel(j, NULL);
        if (n % 7u == 0u)
            (void)kw_trig_set_swap(&trig, &m->set, NULL);
        if (n % 4u == 0u)
            (void)kw_thread_sleep(1);
    }
}

static void setup_any(void)
{
    uint32_t i;

    for (i = 0; i < 6u; i++)
        job(&mem->j[i], i % 3u == 0u ? KW_TRIG_SOFT : KW_TRIG_ISR, any_fn, NULL, (uint16_t)(i / 2u), 0);
    mem->ent[0] = (kw_trig_ent_t){ .fn = any_fn, .mode = KW_TRIG_ISR };
    mem->ent[1] = (kw_trig_ent_t){ .fn = any_fn, .mode = KW_TRIG_SOFT };
    mem->set = (kw_trig_set_t){ mem->ent, 1, 1, 0 };
    CHECK(kw_thread_create(&mem->thread, "any", any_main, mem, mem->stack, sizeof(mem->stack), 11, KW_AFFINITY_ANY) == KW_OK);
}

static void tick_frame(void *arg) { (void)arg; kw_arch_irq_pend(KW_DT_SOURCE_IRQ); }

static void test_any_moment(void)
{
    static kw_timer_t timer;
    uint32_t round, seed = 1, failed = 0, n = 0;

    begin();
    kw_timer_init(&timer, tick_frame, NULL);
    CHECK(kw_timer_start(&timer, 1, 1) == KW_OK);
    PUT(any_runs, 0u);
    for (round = 0; round < 200u; round++) {
        PUT(unloaded, 0u);
        setup = setup_any;
        PUT(any_seed, round * 2654435761u);
        if (load("mod", 0, 1) != KW_OK) {
            failed++;
            break;
        }
        seed = seed * 1103515245u + 12345u;
        (void)kw_thread_sleep(1u + (seed >> 16) % 5u);
        seed = seed * 1103515245u + 12345u;
        kw_busy_wait((seed >> 16) % 900u);
        failed += unload_mod() != KW_OK;
        PUT(unloaded, 1u);
        __asan_poison_memory_region(mem, sizeof(*mem));
        (void)kw_thread_sleep(3);
        __asan_unpoison_memory_region(mem, sizeof(*mem));
        n += trig.n_jobs != 1u;
    }
    CHECK(round == 200u && failed == 0u && n == 0u && GET(any_runs) > 100u);
    CHECK(GET(late_runs) == 0u);
    for (n = 0; n < 6u; n++)
        CHECK(any_used[n] > 20u);                       /* the repeated ones as well / 반복하는 것도 포함한다 */
    CHECK(kw_timer_stop(&timer) == KW_OK);
    AWAIT(kw_trig_done(&trig) == kw_trig_frame(&trig));
    (void)kw_thread_sleep(2);
    CHECK(trig.set == NULL && trig.stage == 0u && trig.busy[0] == NULL && trig.busy[1] == NULL);
    finish();
}

void kw_test_area_init(void)
{
    CHECK(kw_mod_init(arena, sizeof(arena)) == KW_OK);
    free0 = kw_mod_free_bytes();
    CHECK(kw_sys_workq_start() == KW_OK);
}

KW_TESTS_BEGIN
    KW_TEST(test_jobs)
    KW_TEST(test_lists)
    KW_TEST(test_waiting)
#if NCORES > 1
    KW_TEST(test_running)
    KW_TEST(test_stuck)
    KW_TEST(test_own_trigger_runs)
#endif
    KW_TEST(test_own_trigger)
    KW_TEST(test_owner_goes)
    KW_TEST(test_flags)
    KW_TEST(test_exit)
    KW_TEST(test_any_moment)
KW_TESTS_END

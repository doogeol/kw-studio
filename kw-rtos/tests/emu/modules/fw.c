/* A firmware for test_modules_m0.py: the real loader and an export table made by scripts/kwmod.py, stand-ins for what the
 * loader needs of the kernel, functions for the modules, and entry points for the test. There is no start code: the test
 * writes .data and clears .bss.
 *
 *   FW_X   more exports. Only its keys are used, it is never linked: what it declares need not exist
 *   FW_B   something else lies in front, so that every address moves
 *   FW_C   another version of one structure and of one prototype
 *   FW_D   a derived chip: modules go to the code RAM behind the image; fw_wide() is not exported
 * test_modules_m0.py용 펌웨어다. 실제 로더와 scripts/kwmod.py가 만든 내보내기 테이블, 로더에 필요한 커널 기능의 대역, 모듈용
 * 함수, 테스트 진입점을 제공한다. 시작 코드가 없어 테스트가 .data를 쓰고 .bss를 지운다. FW_X는 더 많이 내보낸다. 키만 쓰고
 * 링크하지 않으므로 선언한 항목이 실제로 없어도 된다. FW_B는 앞에 다른 내용이 있어 모든 주소가 옮겨진다. FW_C는 구조체 하나와
 * 원형 하나의 버전이 다르다. FW_D는 파생 칩으로 이미지 뒤의 코드 RAM에 모듈을 두고 fw_wide()는 내보내지 않는다. */
#include <string.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_export.h>
#include <kw/kw_module.h>
#include "fwapi.h"

/* ---- stand-ins for the kernel -----------------------------------------
 * ---- 커널 대역 */
struct blk {
    uint32_t size;                      /* with this header, a multiple of 8 / 이 헤더를 포함하면 8의 배수다. */
    uint32_t used;
};
static uint8_t *heap_lo, *heap_hi;

int kw_heap_init(kw_heap_t *h, void *mem, uint32_t size)
{
    struct blk *b = (struct blk *)mem;

    heap_lo = (uint8_t *)mem;
    heap_hi = heap_lo + (size & ~7u);
    b->size = size & ~7u;
    b->used = 0;
    h->free_bytes = b->size;
    return KW_OK;
}

void *kw_heap_alloc(kw_heap_t *h, uint32_t size, uint32_t timeout)
{
    uint8_t *p;

    (void)timeout;
    size = ((size + 7u) & ~7u) + sizeof(struct blk);
    for (p = heap_lo; p < heap_hi; p += ((struct blk *)(void *)p)->size) {
        struct blk *b = (struct blk *)(void *)p, *n;

        while (!b->used && p + b->size < heap_hi && !(n = (struct blk *)(void *)(p + b->size))->used)
            b->size += n->size;
        if (!b->used && b->size >= size) {
            if (b->size - size >= 16u) {
                n = (struct blk *)(void *)(p + size);
                n->size = b->size - size;
                n->used = 0;
                b->size = size;
            }
            b->used = 1;
            h->free_bytes -= b->size;
            return b + 1;
        }
    }
    return NULL;
}

void kw_heap_free(kw_heap_t *h, void *ptr)
{
    struct blk *b = (struct blk *)ptr - 1;

    if (!ptr)
        return;
    b->used = 0;
    h->free_bytes += b->size;
}

uint32_t kw_spin_lock(kw_spinlock_t *l) { l->locked = 1; return 0; }
void kw_spin_unlock(kw_spinlock_t *l, uint32_t key) { (void)key; l->locked = 0; }

static kw_thread_t *cur_thread, *last_thread;
static uint32_t last_prio, syncs, sync_len;
static const void *sync_addr;

int kw_thread_create(kw_thread_t *t, const char *name, void (*entry)(void *), void *arg,
                     void *stack, uint32_t stack_size, uint8_t prio, uint32_t affinity)
{
    (void)affinity;
    last_prio = prio;
    t->name = name;
    t->entry = entry;
    t->arg = arg;
    t->stack_base = stack;
    t->stack_size = stack_size;
    t->state = KW_THREAD_READY;
    last_thread = t;
    return KW_OK;
}

kw_thread_t *kw_thread_self(void) { return cur_thread; }
int kw_thread_sleep(uint32_t ticks) { (void)ticks; return KW_OK; }
int kw_thread_join(kw_thread_t *t, uint32_t timeout) { (void)timeout; return t->state == KW_THREAD_DEAD ? KW_OK : KW_EAGAIN; }
void kw_thread_exit(void) { cur_thread->state = KW_THREAD_DEAD; }      /* returns here: emu_run_app() goes on
     * 여기로 반환하면 emu_run_app()이 계속 실행된다. */

uint32_t kw_thread_scan_range(uintptr_t lo, uintptr_t hi, uint32_t flags)
{
    if ((uintptr_t)last_thread - lo < hi - lo && (flags & 1u)) {
        last_thread->state = KW_THREAD_DEAD;
        last_thread = NULL;             /* its memory goes to another module next / 다음에는 다른 모듈이 이 메모리를 쓴다. */
    }
    return 0;
}

uint32_t kw_timer_purge_range(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; return 0; }

void fw_code_sync(const void *addr, uint32_t len);      /* code_sync.h / code_sync.h 참조 */
void fw_code_sync(const void *addr, uint32_t len)
{
    sync_addr = addr;
    sync_len = len;
    syncs++;
    kw_arch_code_sync(addr, len);
}

/* ---- exported to modules ----------------------------------------------
 * ---- 모듈에 내보내는 항목 */
KW_EXPORT_HEADER(app, "fwapi.h");
KW_EXPORT_HEADER(kernel, "kw/kw.h");
KW_EXPORT_HEADER(libc, "string.h");

kw_tick_t kw_tick_get(void) { return 0x100000002ull; }
KW_EXPORT(kernel, kw_tick_get);

int fw_arr[8] = { 10, 11, 12, 13, 14, 15, 16, 17 };
KW_EXPORT_ATTR(app, fw_arr, fw_arr, "data");
int fw_var = 1000;
KW_EXPORT_ATTR(app, fw_var, fw_var, "data");
int fw_var2 = 7;
KW_EXPORT_ATTR(app, fw_var2, fw_var2, "data");

#ifdef FW_C
int fw_six(int a, int b, int c, int d, int e, int f, int g) { return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + g; }
KW_EXPORT(app, fw_six);
uint32_t fw_obj_sum(const struct fw_obj *o) { return o->a + o->added + o->b + o->c; }
KW_EXPORT(app, fw_obj_sum);
#else
int fw_six(int a, int b, int c, int d, int e, int f) { return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f; }
KW_EXPORT(app, fw_six);
uint32_t fw_obj_sum(const struct fw_obj *o) { return o->a + o->b + o->c; }
KW_EXPORT(app, fw_obj_sum);
#endif

uint64_t fw_wide(uint32_t hi, uint32_t lo) { return (uint64_t)hi << 32 | lo; }
#ifndef FW_D
KW_EXPORT(app, fw_wide);
#endif

void *fw_self(void) { return (void *)fw_self; }
KW_EXPORT(app, fw_self);

static tmod_fn registered;
void fw_register(tmod_fn fn) { registered = fn; }
KW_EXPORT(app, fw_register);

static uint32_t reports[16], nreports;
void fw_report(uint32_t v)
{
    if (nreports < 16)
        reports[nreports++] = v;
}
KW_EXPORT(app, fw_report);

int fw_present(int x) { return x + 7; }
KW_EXPORT(app, fw_present);
KW_EXPORT_AS(app, fw_present_weak, fw_present);

int fw_tail(int x) { return x * 3; }
KW_EXPORT(app, fw_tail);

/* ---- entry points for the test ----------------------------------------
 * ---- 테스트 진입점 */
#define EMU __attribute__((used, section(".text.keep")))
#define ARENA_SIZE (20u * 1024u)
#ifdef FW_D
extern uint8_t __code_free[];
#define arena __code_free
#else
static uint8_t arena[ARENA_SIZE] __attribute__((aligned(8)));
#endif
static uint32_t miss;                   /* the missing import of the last load / 마지막 로드 때 가져오지 못한 항목 */

int emu_boot(uint32_t offset);
EMU int emu_boot(uint32_t offset)
{
    nreports = 0;
    registered = 0;
    return kw_mod_init(arena + offset, ARENA_SIZE - offset);
}

/* A load in pieces of `chunk` bytes, with two arguments.
 * 인수 두 개를 넘겨 chunk바이트씩 나눠 로드한다. */
int emu_load(const uint8_t *file, uint32_t size, uint32_t chunk, uint32_t flags);
EMU int emu_load(const uint8_t *file, uint32_t size, uint32_t chunk, uint32_t flags)
{
    static char arg1[] = "alpha", arg2[] = "be";
    char *argv[2] = { arg1, arg2 };
    kw_mod_loader_t ld;
    int r;

    kw_mod_load_begin(&ld);
    while (size) {
        uint32_t n = size < chunk ? size : chunk;

        (void)kw_mod_load_write(&ld, file, n);
        file += n;
        size -= n;
    }
    r = kw_mod_load_end(&ld, flags, 2, argv);
    miss = ld.miss;
    return r;
}

/* The thread of the program that was loaded last, run in place.
 * 마지막으로 로드한 프로그램의 스레드를 그 자리에서 실행한다. */
int emu_run_app(void);
EMU int emu_run_app(void)
{
    cur_thread = last_thread;
    cur_thread->entry(cur_thread->arg);
    cur_thread = NULL;
    return KW_OK;
}

int emu_unload(const char *name);
EMU int emu_unload(const char *name) { return kw_mod_unload(name); }

uint32_t emu_call(uint32_t what, uint32_t arg);
EMU uint32_t emu_call(uint32_t what, uint32_t arg) { return registered ? registered(what, arg) : 0xDEAD0000u; }

uint32_t emu_report(uint32_t i);
EMU uint32_t emu_report(uint32_t i) { return i < nreports ? reports[i] : 0xDEAD0001u; }

uint32_t emu_nreports(void);
EMU uint32_t emu_nreports(void) { return nreports; }

void emu_forget_reports(void);
EMU void emu_forget_reports(void) { nreports = 0; }

uint32_t emu_free(void);
EMU uint32_t emu_free(void) { return kw_mod_free_bytes(); }

static kw_mod_status_t st[4];
uint32_t emu_list(void);
EMU uint32_t emu_list(void) { return kw_mod_list(st, 4); }

const kw_mod_status_t *emu_status(uint32_t i);
EMU const kw_mod_status_t *emu_status(uint32_t i) { return &st[i]; }

int emu_ref(const void *addr, int delta);
EMU int emu_ref(const void *addr, int delta) { return kw_mod_ref(addr, delta); }

const void *emu_base(const void *addr);
EMU const void *emu_base(const void *addr) { return kw_mod_base(addr); }

/* Exit code of the program, or an error.
 * 프로그램의 종료 코드 또는 오류다. */
int emu_wait(const char *name);
EMU int emu_wait(const char *name)
{
    int code = -1, r = kw_mod_wait(name, &code, KW_NO_WAIT);

    return r == KW_OK ? code : r;
}

void emu_reap(void);
EMU void emu_reap(void) { kw_mod_reap(); }

/* 0: top of the stack of the last thread; 1: its priority; 2: the missing import of the last load; 3, 4, 5: address, length
 * and number of the calls that make new code visible to the instruction fetch.
 * 0은 마지막 스레드의 스택 꼭대기, 1은 그 우선순위, 2는 마지막 로드에서 가져오지 못한 항목이다. 3, 4, 5는 명령 인출 시 새
 * 코드가 보이게 하는 호출의 주소, 길이, 횟수다. */
uint32_t emu_get(uint32_t what);
EMU uint32_t emu_get(uint32_t what)
{
    switch (what) {
    case 0:  return last_thread ? (uint32_t)(uintptr_t)last_thread->stack_base + last_thread->stack_size : 0;
    case 1:  return last_prio;
    case 2:  return miss;
    case 3:  return (uint32_t)(uintptr_t)sync_addr;
    case 4:  return sync_len;
    default: return syncs;
    }
}

#ifdef FW_B
__attribute__((section(".pad"), used)) static const uint8_t pad[1532] = { 1 };
__attribute__((section(".datapad"), used)) static int data_pad[25] = { 1 };
#endif

/* The functions of the compiler library or of nobody.
 * 컴파일러 라이브러리의 함수이거나 어디에도 없는 함수다. */
KW_EXPORT(libc, memcpy);
KW_EXPORT(libc, memset);
#ifdef FW_X
KW_EXPORT(app, fw_missing);
KW_EXPORT(app, fw_missing_too);
KW_EXPORT(app, fw_absent);
KW_EXPORT(app, fw_only_tested);
#endif

/* Test firmware: kw_malloc() on all RAM that this image leaves free, from the firmware, from a program that is a part of it
 * and from two loadable modules, whose blocks come from the same heap. The program knows nothing of the board; the runner
 * and test_boards.py compare the variables with the report of the build (scripts/kwheap.py).
 *
 * The modules come from files of the computer that runs QEMU.
 * 이미지가 남긴 모든 RAM에서 kw_malloc()을 시험하는 펌웨어다. 펌웨어 자체, 안에 포함된 프로그램, 로드 가능한 모듈 두 개에서
 * 호출하고 모듈의 블록도 같은 힙에서 할당한다. 프로그램은 보드 정보를 모른다. 실행기와 test_boards.py가 변수와 빌드
 * 보고서(scripts/kwheap.py)를 비교한다. 모듈은 QEMU를 실행하는 컴퓨터의 파일에서 읽는다. */
#include <string.h>
#include <kw/kw.h>
#include <kw/kw_module.h>
#include <kw/linker.h>
#include "../test_host.h"

/* Read by the runner.
 * 실행기가 읽는다. */
KW_USED volatile uint32_t failed_at, heap_bytes, heap_free, heap_regions, pieces_in, pieces_out, blocks_filled, loaded;

static kw_thread_t main_thread;
static uint32_t main_stack[512];
static kw_heap_t own;                   /* of the pieces that are not in the system heap / 시스템 힙에 포함되지 않은 조각의 값 */
static volatile uint32_t fatal_calls;

#define CHECK(condition) do { if (!(condition)) fail(__LINE__); } while (0)

static void fail(uint32_t line)
{
    failed_at = line;
    test_exit(line);
}

void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)thread;
    if (code != 3)
        fail(0xF000u + (uint32_t)code);
    fatal_calls++;
}

static uint32_t whole(const struct kw_heap_piece *p)
{
    return (uint32_t)(((uintptr_t)p->end & ~(uintptr_t)7) - (((uintptr_t)p->start + 7u) & ~(uintptr_t)7));
}

/* Is [p, p + n) in one region of the heap?
 * [p, p + n)이 힙 영역 하나에 모두 들어가는가? */
static int in_one_region(kw_heap_t *h, const void *p, uint32_t n)
{
    const struct kw_heap_region *r;

    for (r = h->regions; r; r = r->next)
        if ((uintptr_t)p >= (uintptr_t)r && (uintptr_t)p + n <= (uintptr_t)r + r->size)
            return 1;
    return 0;
}

/* Every piece of the table is where its flags say, and the regions are the pieces.
 * 표의 각 조각은 플래그가 가리키는 위치에 있고 영역과 조각이 일치한다. */
static void pieces(void)
{
    struct kw_heap_info info;
    uint32_t i, sum = 0;

    for (i = 0; i < kw_heap_npieces; i++) {
        const struct kw_heap_piece *p = &kw_heap_pieces[i];

        if (p->flags) {
            pieces_out++;
            CHECK(p->end - p->start < 8 || !in_one_region(&kw_sys_heap, (void *)(((uintptr_t)p->start + 7u) & ~(uintptr_t)7), 1));
        } else if (p->end > p->start && whole(p) >= KW_HEAP_REGION_MIN) {
            pieces_in++;
            sum += whole(p);
        }
    }
    CHECK(kw_heap_info(&kw_sys_heap, KW_HEAP_ALL, &info) == KW_OK);
    CHECK(info.size == sum);
    heap_bytes = info.size;
    heap_free = info.free_bytes;
    for (i = 0; kw_heap_info(&kw_sys_heap, i, &info) == KW_OK; i++) { }
    heap_regions = i;
}

/* Takes all of the heap, in blocks of the largest size that succeeds; the last ones are the scraps. Every byte is written
 * and read, and no block spans two regions.
 * 할당에 성공하는 최대 크기의 블록으로 힙 전체를 채운다. 마지막에는 자투리를 할당한다. 모든 바이트를 쓰고 읽으며 두 영역에
 * 걸치는 블록은 없다. */
struct link { struct link *next; uint32_t size; };

static void fill(void)
{
    uint32_t before = kw_sys_heap.free_bytes, size, i;
    struct link *list = NULL, *b;
    struct kw_heap_info info;

    for (;;) {
        CHECK(kw_heap_info(&kw_sys_heap, KW_HEAP_ALL, &info) == KW_OK);
        size = info.largest > 5000u ? 5000u + blocks_filled % 7u : info.largest;
        if (size < sizeof(*b))
            break;
        b = (struct link *)kw_malloc(size);
        CHECK(b != NULL && ((uintptr_t)b & 7u) == 0u);
        CHECK(in_one_region(&kw_sys_heap, b, size));
        memset(b, (int)(blocks_filled & 0xFFu), size);
        b->next = list;
        b->size = size;
        list = b;
        blocks_filled++;
    }
    CHECK(kw_sys_heap.free_bytes == 0u);
    CHECK(kw_malloc(1) == NULL);
    for (i = blocks_filled; list; list = b) {
        const uint8_t *p = (const uint8_t *)list;

        i--;
        for (size = sizeof(*b); size < list->size; size++)
            CHECK(p[size] == (uint8_t)i);
        b = list->next;
        kw_free(list);
    }
    CHECK(i == 0u && kw_sys_heap.free_bytes == before);
}

/* A heap of the pieces that the devicetree keeps out.
 * devicetree에서 제외한 조각으로 만든 힙. */
static void kept_out(void)
{
    uint32_t i;
    void *p;

    CHECK(kw_heap_init(&own, NULL, 0) == KW_OK);
    for (i = 0; i < kw_heap_npieces; i++)
        if (kw_heap_pieces[i].flags)
            CHECK(kw_heap_add(&own, kw_heap_pieces[i].start,
                              (uint32_t)(kw_heap_pieces[i].end - kw_heap_pieces[i].start)) == KW_OK);
    if (pieces_out) {
        p = kw_heap_alloc(&own, 1000, KW_NO_WAIT);
        CHECK(p != NULL && in_one_region(&own, p, 1000) && !in_one_region(&kw_sys_heap, p, 1));
        kw_heap_free(&own, p);
    }
}

/* ---- modules
 * 모듈 */
static void load(const char *file, uint32_t length, int argc, char *const argv[])
{
    static uint8_t part[100];
    uint32_t ask[3] = { (uint32_t)(uintptr_t)file, 1u, length }, fd, missing;       /* 1: "rb" / 1은 "rb" 모드다 */
    kw_mod_loader_t ld;

    fd = semihost(SEMIHOST_OPEN, ask);
    CHECK(fd != 0xFFFFFFFFu);
    kw_mod_load_begin(&ld);
    do {
        ask[0] = fd;
        ask[1] = (uint32_t)(uintptr_t)part;
        ask[2] = sizeof(part);
        missing = semihost(0x06u, ask);                 /* SYS_READ: bytes that it did not read
                                                         * SYS_READ가 읽지 못한 바이트 수 */
        CHECK(missing <= sizeof(part));
        CHECK(kw_mod_load_write(&ld, part, sizeof(part) - missing) == KW_OK);
    } while (missing == 0u);
    ask[0] = fd;
    semihost(SEMIHOST_CLOSE, ask);
    CHECK(kw_mod_load_end(&ld, KW_MOD_COMMIT, argc, argv) == KW_OK);
    loaded++;
}
#define LOAD(file, argc, argv) load(file, sizeof(file) - 1u, argc, argv)

static void modules(void)
{
    static char size[] = "700";
    char *const argv[] = { size };
    uint32_t before = kw_sys_heap.free_bytes, with, calls = fatal_calls;
    kw_mod_status_t status;
    int code = 0;

    CHECK(kw_mod_init(NULL, 0) == KW_OK);
    CHECK(kw_mod_free_bytes() == before);
    LOAD(DRIVER_FILE, 0, NULL);                         /* init() allocates, and leaves blocks behind
                                                         * init()이 할당한 블록을 남긴다 */
    CHECK(kw_mod_list(&status, 1) == 1u);
    CHECK(in_one_region(&kw_sys_heap, status.base, 4));
    with = kw_sys_heap.free_bytes;
    CHECK(with + 3000u < before);
    CHECK(kw_mod_unload("heap_drv") == KW_OK);
    CHECK(kw_sys_heap.free_bytes == before);

    LOAD(PROGRAM_FILE, 1, argv);                        /* ends with blocks in use / 블록이 사용 중인 상태로 끝난다 */
    CHECK(kw_mod_wait("heap_app", &code, 1000) == KW_OK);
    CHECK(code == 700);
    CHECK(kw_sys_heap.free_bytes == before);
    LOAD(PROGRAM_FILE, 0, NULL);                        /* does not end: it is killed in the middle of its work
                                                         * 스스로 끝나지 않아 작업 도중 강제 종료한다 */
    kw_thread_sleep(20);
    CHECK(kw_mod_unload("heap_app") == KW_OK);
    CHECK(kw_sys_heap.free_bytes == before);
    CHECK(fatal_calls == calls);

    /* The calls of the loader for an address that belongs to no module, and a block freed twice.
     * 어느 모듈에도 속하지 않는 주소에 대한 로더 호출과 블록 이중 해제. */
    CHECK(kw_mod_malloc(10, &own) == NULL);
    LOAD(DRIVER_FILE, 0, NULL);
    CHECK(kw_mod_list(&status, 1) == 1u);
    {
        void *p = kw_mod_malloc(10, status.base);

        CHECK(p != NULL);
        kw_mod_free(p);
        kw_mod_free(p);
        CHECK(fatal_calls == calls + 1u);
        CHECK(kw_mod_malloc_aligned(24, 10, status.base) == NULL && kw_mod_calloc(0x10000u, 0x10000u, status.base) == NULL);
        CHECK(kw_mod_malloc(0, status.base) == NULL && kw_mod_malloc(0xFFFFFFF0u, status.base) == NULL);
    }
    CHECK(kw_mod_unload("heap_drv") == KW_OK);
    CHECK(kw_sys_heap.free_bytes == before);
}

/* ---- the same source as the module heap_app, as a part of the firmware
 * heap_app 모듈과 같은 소스를 펌웨어에 포함한다 */
int heap_app_main(int argc, char **argv);

static void run(void *arg)
{
    static char name[] = "built_in", size[] = "300", *argv[] = { name, size, NULL };
    uint32_t before = kw_sys_heap.free_bytes;

    (void)arg;
    fill();
    kept_out();
    CHECK(heap_app_main(2, argv) == 300);
    CHECK(kw_sys_heap.free_bytes < before);             /* nobody frees for a part of the firmware
                                                         * 펌웨어 일부가 사용한 메모리는 대신 해제해 주는 쪽이 없다 */
    modules();
    test_exit(0);
}

int main(void);
int main(void)
{
    kw_kernel_init();
    pieces();
    if (kw_thread_create(&main_thread, "main", run, NULL, main_stack, sizeof(main_stack), 2, KW_AFFINITY_ANY) != KW_OK)
        fail(__LINE__);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

/* Module files that use the trigger of a firmware: mod_scene.c, which takes everything back in its exit(), and mod_left.c, which
 * takes nothing back. The properties of the unload are those of tests/subsys/module/test_module_trig.c; here the functions of
 * the modules are machine code in the block of the loader, reached through the export table.
 *
 * The runner tests/emu/run_trigmod.py writes the module files into file[] and starts the test with `go`. Exit code 0, or
 * 0x100 + the line of the check that failed.
 * 펌웨어의 트리거를 쓰는 모듈 파일들이다. mod_scene.c는 exit()에서 모두 회수하고 mod_left.c는 하나도 회수하지 않는다. 언로드
 * 조건은 tests/subsys/module/test_module_trig.c와 같다. 여기서는 모듈 함수가 로더 블록의 기계어이며 내보내기 표를 통해
 * 호출한다. 실행기 tests/emu/run_trigmod.py가 모듈 파일을 file[]에 쓰고 `go`로 테스트를 시작한다. 종료 코드는 0 또는 0x100 +
 * 실패한 검사의 줄 번호다. */
#include "../kernel/test_image.h"
#include <kw/drv_arch.h>
#include <kw/kw_export.h>
#include <kw/kw_module.h>
#include <kw/kw_trig.h>
#include <kw/linker.h>
#include "devicetree_facts.h"
#include "trigmod.h"

FATAL_ENDS_THE_RUN

#define MUST(c) do { if (!(c)) finish(0x100u + __LINE__); } while (0)
#define WAIT 2000u                              /* ticks / tick 수 */

/* ---- for the modules ----------------------------------------------------
 * 모듈용 */
KW_EXPORT_HEADER(app, "trigmod.h");

static kw_atomic_t notes[TRIGMOD_WHO], lates;
static uint32_t last[TRIGMOD_WHO], first_frame;

void trigmod_note(uint32_t who, uint32_t frame, uint32_t late)
{
    MUST(who < TRIGMOD_WHO && kw_is_in_isr());
    last[who] = frame;
    (void)kw_atomic_inc(&notes[who]);
    if (late != 0u)
        (void)kw_atomic_inc(&lates);
}
KW_EXPORT(app, trigmod_note);

void trigmod_from(uint32_t frame) { first_frame = frame; }
KW_EXPORT(app, trigmod_from);

/* ---- the firmware -------------------------------------------------------
 * 펌웨어 */
enum { SCENE, LEFT, FILES };
KW_USED volatile struct { const void *data; uint32_t size; } file[FILES];
KW_USED volatile uint32_t ready, go, scenes, lefts, refused, busy_rounds, frames;     /* the runner reads the last five
     * 실행기가 마지막 5개를 읽는다 */

static kw_trig_t vsync;
static kw_trig_job_t j_fw, j_own;
static kw_atomic_t fw_runs;

int kw_soc_irq(uint32_t line)
{
    MUST(line == KW_DT_SOURCE_IRQ);
    kw_trig_fire(&vsync);
    return 1;
}

static void run_frames(uint32_t n)
{
    while (n-- > 0u) {
        uint32_t next = kw_trig_frame(&vsync) + 1u;

        kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
        MUST(kw_trig_wait(&vsync, next, WAIT) == KW_OK);
        frames++;
    }
}

static void fw_fn(const kw_trig_ctx_t *c, void *arg) { (void)c; (void)arg; (void)kw_atomic_inc(&fw_runs); }

static void begin(const kw_trig_cfg_t *cfg)
{
    static const kw_trig_ent_t e = { fw_fn, NULL, 0, KW_TRIG_ISR, 0, 0 };

    MUST(kw_trig_init(&vsync, cfg) == KW_OK);
    kw_trig_job_init(&j_fw, &e, 1, 0);
    MUST(kw_trig_attach(&vsync, &j_fw, NULL) == KW_OK);
}

static void end(void)
{
    MUST(kw_trig_cancel(&j_fw, NULL) == KW_TRIG_REMOVED);
    MUST(kw_trig_wait(&vsync, kw_trig_frame(&vsync), WAIT) == KW_OK && kw_trig_destroy(&vsync) == KW_OK);
}

static int load(uint32_t which)
{
    uint32_t i;

    for (i = 0; i < TRIGMOD_WHO; i++)
        notes[i] = 0;
    return kw_mod_load(file[which].data, file[which].size, 0, NULL);
}

/* Frames go on, and only the firmware takes part.
 * 프레임이 계속되고 펌웨어만 참여한다. */
static void only_firmware(uint32_t before)
{
    uint32_t seen[TRIGMOD_WHO], i, n;

    for (i = 0; i < TRIGMOD_WHO; i++)
        seen[i] = kw_atomic_get(&notes[i]);
    n = kw_atomic_get(&fw_runs);
    run_frames(5);
    for (i = 0; i < TRIGMOD_WHO; i++)
        MUST(kw_atomic_get(&notes[i]) == seen[i]);
    MUST(kw_atomic_get(&fw_runs) >= n + 5u);
    MUST(vsync.n_jobs == 1u && vsync.set == NULL && vsync.has_next == 0u && kw_mod_free_bytes() == before);
}

/* The module posts for the next frame; it goes after 0 to 5 frames.
 * 모듈은 다음 프레임에 작업을 등록하고 0~5프레임 뒤에 제거된다. */
static void scene(uint32_t n, uint32_t before)
{
    uint32_t f = kw_trig_frame(&vsync);

    MUST(load(SCENE) == KW_OK && first_frame == f + 1u && vsync.n_jobs == 3u);
    run_frames(n);
    MUST(notes[TRIGMOD_LUT] == (n > 0u) && (n == 0u || last[TRIGMOD_LUT] == f + 1u));
    MUST(notes[TRIGMOD_GAIN] == (n < 3u ? n : 3u) && (n == 0u || last[TRIGMOD_GAIN] == f + (n < 3u ? n : 3u)));
    MUST(kw_mod_unload("scene") == KW_OK);
    only_firmware(before);
    scenes++;
}

static void left(uint32_t n, uint32_t before)
{
    static const kw_trig_ent_t e = { fw_fn, NULL, 0, KW_TRIG_ISR, 0, 0 };
    kw_trig_t *own;

    MUST(load(LEFT) == KW_OK && vsync.n_jobs == 3u);
    own = kw_trig_find("own");
    MUST(own != NULL && kw_mod_base(own) != NULL);
    kw_trig_job_init(&j_own, &e, 1, 0);
    MUST(kw_trig_attach(own, &j_own, NULL) == KW_OK);
    run_frames(n);
    MUST(notes[TRIGMOD_LEFT] == n && notes[TRIGMOD_LIST] == 2u * n);
    MUST(kw_mod_unload("left") == KW_OK);
    MUST(kw_trig_find("own") == NULL && kw_trig_cancel(&j_own, NULL) == KW_TRIG_IDLE);
    only_firmware(before);
    lefts++;
}

/* Frames start all the time while the module comes and goes.
 * 모듈을 로드하고 제거하는 동안에도 프레임이 계속 시작된다. */
static void tick_frame(void *arg) { (void)arg; kw_arch_irq_pend(KW_DT_SOURCE_IRQ); }

static void busy(uint32_t before)
{
    static kw_timer_t timer;
    uint32_t i;

    kw_timer_init(&timer, tick_frame, NULL);
    MUST(kw_timer_start(&timer, 1, 1) == KW_OK);
    for (i = 0; i < 20u; i++) {
        uint32_t n;

        MUST(load(LEFT) == KW_OK);
        (void)kw_thread_sleep(i % 4u);
        MUST(kw_mod_unload("left") == KW_OK && vsync.n_jobs == 1u);
        n = notes[TRIGMOD_LEFT] + notes[TRIGMOD_LIST];
        (void)kw_thread_sleep(3);
        MUST(n == notes[TRIGMOD_LEFT] + notes[TRIGMOD_LIST] && (i % 4u < 3u || n != 0u));
        busy_rounds++;
    }
    MUST(kw_timer_stop(&timer) == KW_OK);
    (void)kw_thread_sleep(2);
    only_firmware(before);
}

static kw_thread_t host_thread;
static uint32_t host_stack[384] TEST_STACK;

static void host(void *arg)
{
    static const kw_trig_cfg_t open = { .name = "vsync", .max_hard = 4, .max_soft = 4, .max_jobs = 8 };
    static const kw_trig_cfg_t strict = { .name = "vsync", .max_hard = 4, .max_soft = 4, .max_jobs = 8, .flags = KW_TRIG_MOD_NO_ISR };
    uint32_t i, before = kw_mod_free_bytes();

    (void)arg;
    ready = 1;
    while (!go)
        (void)kw_thread_sleep(1);
    MUST(load(SCENE) == KW_ENOENT);                         /* no trigger of this name / 이 이름의 트리거가 없다 */
    begin(&open);
    MUST(kw_arch_irq_enable(KW_DT_SOURCE_IRQ, KW_DT_SOURCE_IRQ_PRIO) == KW_OK);
    run_frames(1);
    for (i = 0; i < 6u; i++) {
        scene(i, before);
        left(i, before);
    }
    busy(before);
    end();
    begin(&strict);                                         /* the ISR stage is the firmware's alone / ISR 단계는 펌웨어만 쓴다 */
    for (i = SCENE; i < FILES; i++) {
        MUST(load(i) == KW_EPERM && vsync.n_jobs == 1u && kw_trig_find("own") == NULL);
        refused++;
    }
    only_firmware(before);
    end();
    MUST(kw_atomic_get(&lates) == 0u);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_mod_init(__kw_code_free_start, (uint32_t)((uintptr_t)__kw_code_free_end - (uintptr_t)__kw_code_free_start)) == KW_OK);
    MUST(kw_thread_create(&host_thread, "host", host, NULL, host_stack, sizeof host_stack, 4, KW_AFFINITY_ANY) == KW_OK);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

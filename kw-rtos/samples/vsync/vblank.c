/* qemu_m3_c16, vertical blanking. Both paths prepare two planes beforehand.
 * vblank arms the display sequencer. vblank_cpu writes directly from the
 * hard stage of kw_trig. Only complete, on-time register sets go live.
 * 두 화면을 미리 준비한다. vblank는 장치에 명령을 예약하고 vblank_cpu는
 * kw_trig 하드 단계에서 쓴다. 기한 안에 완성된 설정만 화면에 반영한다. */
#include <kw/kw_trig.h>
#include <kw/kw_arch.h>
#include <kw/fmt.h>
#include "frame.h"

#ifndef VBLANK_RECOVERY
#define VBLANK_RECOVERY 0
#endif
#define FRAMES (VBLANK_RECOVERY ? 96u : 24u)
#ifndef VBLANK_QUEUE
#define VBLANK_QUEUE FRAMES
#endif
_Static_assert(!VBLANK_QUEUE || (VBLANK_QUEUE >= 2u && VBLANK_QUEUE <= FRAMES), "queue lookahead");
#define PROFILES (VBLANK_RECOVERY ? 4u : 5u)
_Static_assert(!VBLANK_RECOVERY || VBLANK_QUEUE == 2u, "two queued frames for recovery");
#define FAULTS 4u
#define WORDS 8u
#define CHECK(c) do { if (!(c)) stop(__LINE__); } while (0)

struct blank_regs {
    uint32_t hz, permille, window_ns, begin, shadow[WORDS], commit, active[WORDS];
    uint32_t applied, late, invalid, last_ns, worst_ns, worst_start_ns;
    uint32_t word_ns, enqueue;
};
_Static_assert(offsetof(struct blank_regs, commit) == 0x30, "COMMIT offset");
_Static_assert(offsetof(struct blank_regs, worst_start_ns) == 0x68, "timing offsets");

static volatile struct blank_regs *const blank = (void *)KW_DT_VBLANK_REG_BASE;
static const unsigned rates[] = { 120, 120, 240, 240, 240 };
static const unsigned widths[] = { 50, 100, 50, 100, 50 };   /* per mille / 천분율 */
static uint32_t pixels[2][128], settings[2][WORDS];
static uint32_t profile, target_edges[2], done[2], previous[2], selected, active_seq;
static kw_trig_t sync;
static volatile uint32_t workload;
static kw_thread_t controller, load;
static uint32_t stacks[2][384];
KW_USED uint32_t applied[PROFILES], late[PROFILES], invalid[PROFILES], held[PROFILES];
KW_USED uint32_t max_ns[PROFILES], begin_ns[PROFILES], budget_ns[PROFILES], margin_ns[PROFILES];
KW_USED uint32_t got[PROFILES], coalesced[PROFILES], captures[PROFILES], profiles_done;
static uint32_t masked[PROFILES], submitted;
KW_USED uint32_t irq_us[PROFILES], streamed[PROFILES];
KW_USED uint32_t inspected[PROFILES], skipped[PROFILES];

static void __attribute__((noreturn)) stop(uint32_t code)
{
    *(volatile uint32_t *)(KW_SOC_CONSOLE_ADDR + 4u) = code;
    for (;;)
        kw_arch_cpu_relax();
}

void kw_fatal_hook(int code, kw_thread_t *t)
{
    (void)t;
    stop(0xf000u + (uint32_t)code);
}

static void prepare(unsigned i)
{
    uint32_t *v = settings[i];
    unsigned p;
    for (p = 0; p < 128u; ++p)
        pixels[i][p] = i ? 0xff0030ffu : 0xff00ff30u;
    /* Base, stride, width, height, X, Y, pixel format and alpha.
     * 주소, 행 간격, 너비, 높이, X, Y, 픽셀 형식, 알파다. */
    v[0] = (uint32_t)(uintptr_t)pixels[i];
    v[1] = 16u * sizeof(uint32_t);
    v[2] = 16;
    v[3] = 8;
    v[4] = i * 4u;
    v[5] = i * 2u;
    v[6] = 1;
    v[7] = 255u - i * 32u;
}

/* The 24-frame script fits in the device's 32-command queue. In the last
 * run 8 * 26041 ns fits with 5 ns left. 8 * 26042 ns is 3 ns too long.
 * 24프레임을 32칸 큐에 등록한다. 마지막 시험은 마감 5ns 전과 3ns 후를 구별한다. */
static void arm_through(unsigned target)
{
    unsigned j, test = profile == FAULTS;
    while (submitted < target && submitted < FRAMES) {
        unsigned seq = ++submitted;
        blank->word_ns = test ? ((seq == 3u || seq == 7u) ? 26042u : 26041u) : 1000u;
        blank->begin = seq;
        for (j = 0; j < WORDS; ++j)
            if (!(test && seq == 5u && j == 7u))
                blank->shadow[j] = settings[(seq - 1u) & 1u][j];
        kw_arch_mb();
        blank->enqueue = seq;
    }
    if (target <= VBLANK_QUEUE)
        CHECK(!blank->applied && !display->front);
    else
        streamed[profile] = submitted - VBLANK_QUEUE - skipped[profile];
}

/* A live update can race this read. Only compare one stable sequence.
 * 읽는 동안 화면이 바뀌면 두 프레임의 설정을 섞어 비교하지 않는다. */
static void inspect(void)
{
    uint32_t seq = blank->commit;
    unsigned j, bad = display->front != blank->active[0];

    if (!seq)
        return;
    for (j = 0; j < WORDS; ++j)
        bad |= blank->active[j] != settings[(seq - 1u) & 1u][j];
    if (blank->commit == seq) {
        CHECK(!bad);
        CHECK(profile != FAULTS || (seq != 3u && seq != 5u && seq != 7u));
        inspected[profile]++;
    }
}

/* The hard stage is bounded. Only the last test deliberately delays it.
 * 하드 단계는 정해진 개수만 쓴다. 마지막 시험에서만 고의로 지연시킨다. */
static void program(const kw_trig_ctx_t *ctx, void *arg)
{
    unsigned test = profile == FAULTS, seq = previous[0], i;
    unsigned next = !selected;
    (void)ctx;
    (void)arg;
    if (VBLANK_QUEUE) {
        inspect();
        if (VBLANK_QUEUE < FRAMES) {
            /* Bound the IRQ work by the lookahead even if a long blackout
             * spans many frames. The hardware also checks races at ENQUEUE.
             * 여러 프레임을 놓쳐도 지난 명령은 건너뛰고 선행 예약 수만큼만 쓴다. */
            if (seq > submitted) {
                skipped[profile] += seq - submitted;
                submitted = seq;
            }
            arm_through(seq + VBLANK_QUEUE);
        }
        return;
    }
    blank->begin = seq;
    for (i = 0; i < WORDS; ++i) {
        if (test && seq == 3u && i == 4u)
            kw_arch_busy_wait(250);              /* 240 Hz / 5%: 208.333 us */
        if (!(test && seq == 5u && i == 7u))
            blank->shadow[i] = settings[next][i];
    }
    kw_arch_mb();
    blank->commit = test && seq == 7u ? seq - 1u : seq;
    if (blank->commit == seq) {
        CHECK(!(test && (seq == 3u || seq == 5u || seq == 7u)));
        selected = next;
        active_seq = seq;
    }
    /* Check the live bank even on rejection. Not a single field may leak.
     * 거절한 설정의 일부라도 표시 중인 레지스터로 새는지 확인한다. */
    CHECK(blank->commit == active_seq);
    for (i = 0; i < WORDS; ++i)
        CHECK(blank->active[i] == (active_seq ? settings[selected][i] : 0u));
    CHECK(display->front == blank->active[0]);
    inspected[profile]++;
}

static const kw_trig_cfg_t cfg = { .name = "vblank", .max_hard = 1, .max_jobs = 1 };
static const kw_trig_ent_t job = { .fn = program, .mode = KW_TRIG_ISR };
static const kw_trig_set_t update = { .ent = &job, .n_hard = 1 };

void kw_irq_dispatch(uint32_t line)
{
    unsigned ch = line == KW_DT_CAPTURE_IRQ;
    volatile struct frame_device *dev = ch ? capture : display;
    uint32_t count, seq;

    CHECK((ch || line == KW_DT_VSYNC_IRQ) && kw_arch_core_id() == line);
    count = dev->ack;
    if (!count)
        return;
    seq = dev->sequence;
    CHECK(seq == previous[ch] + count);
    previous[ch] = seq;
    if (!ch) {
        uint32_t delta = (uint32_t)kw_time_us() - dev->oldest_us;
        if (delta > irq_us[profile])
            irq_us[profile] = delta;
        kw_trig_fire(&sync);
        got[profile]++;
    }
    if (seq == target_edges[ch]) {
        kw_arch_mb();
        kw_arch_store(&done[ch], 1u);
    }
}

static void report(unsigned i)
{
    char buf[256];
    int k, n;

    applied[i] = blank->applied;
    late[i] = blank->late;
    invalid[i] = blank->invalid;
    held[i] = display->held;
    coalesced[i] = display->coalesced;
    captures[i] = capture->generated;
    max_ns[i] = blank->worst_ns;
    begin_ns[i] = blank->worst_start_ns;
    budget_ns[i] = blank->window_ns;
    CHECK(applied[i] + held[i] == FRAMES);
    CHECK(streamed[i] + skipped[i] == (VBLANK_QUEUE ? FRAMES - VBLANK_QUEUE : 0u));
    CHECK(applied[i] + late[i] + invalid[i] + skipped[i] == (VBLANK_QUEUE ? FRAMES : got[i]));
    if (VBLANK_RECOVERY) {
        /* A late retry and at least two missed edges. In MT more can be late.
         * 늦은 재시도 한 건과 건너뛴 두 건 이상이다. MT에서는 더 늦어질 수 있다. */
        CHECK(late[i] >= 1u && skipped[i] >= 2u && !invalid[i]);
        CHECK(masked[i] == 2u && held[i] == skipped[i] + late[i]);
        CHECK(blank->commit == 2u || blank->commit > 5u);
        CHECK(max_ns[i] == 8000u);
        inspect();
    } else if (VBLANK_QUEUE) {
        unsigned test = i == FAULTS;
        CHECK(applied[i] == FRAMES - 3u * test && masked[i] >= 2u);
        CHECK(late[i] == 2u * test && invalid[i] == test);
        CHECK(blank->commit == FRAMES && max_ns[i] == (test ? 208328u : 8000u));
        inspect();
    }
    CHECK(got[i] + coalesced[i] == FRAMES && captures[i] == target_edges[1]);
    CHECK(i == FAULTS || invalid[i] == 0);
    CHECK(max_ns[i] < budget_ns[i] && begin_ns[i] <= max_ns[i]);
    margin_ns[i] = applied[i] ? budget_ns[i] - max_ns[i] : 0;
    n = kw_snprintf(buf, sizeof buf,
                    "%s %s %u Hz %u%% window_ns=%u committed=%u/%u held=%u late=%u invalid=%u merged=%u "
                    "irq_us=%u begin_ns=%u max_ns=%u margin_ns=%u capture=%u\n",
                    VBLANK_QUEUE ? "Queued" : "CPU", i == FAULTS ? "Injected" : "VBlank",
                    rates[i], widths[i] / 10u, (unsigned)budget_ns[i],
                    (unsigned)applied[i], FRAMES, (unsigned)held[i], (unsigned)late[i], (unsigned)invalid[i],
                    (unsigned)coalesced[i], (unsigned)irq_us[i], (unsigned)begin_ns[i],
                    (unsigned)max_ns[i], (unsigned)margin_ns[i],
                    (unsigned)captures[i]);
    CHECK(n > 0 && (unsigned)n < sizeof buf);
    for (k = 0; k < n; ++k)
        *(volatile uint32_t *)KW_SOC_CONSOLE_ADDR = (uint8_t)buf[k];
}

static void run(void *arg)
{
    (void)arg;
    while (kw_cores_online() != 0xffffu)
        kw_arch_cpu_relax();
    CHECK(kw_arch_irq_enable(KW_DT_CAPTURE_IRQ, KW_DT_CAPTURE_IRQ_PRIO) == KW_OK);
    for (profile = 0; profile < PROFILES; ++profile) {
        display->remaining = 0;
        capture->remaining = 0;
        done[0] = done[1] = previous[0] = previous[1] = active_seq = 0;
        submitted = 0;
        selected = 1;
        target_edges[0] = FRAMES;
        target_edges[1] = FRAMES * 250u / rates[profile];
        blank->hz = rates[profile];
        blank->permille = widths[profile];
        CHECK(blank->window_ns == 1000000u * widths[profile] / rates[profile]);
        capture->period_us = 4000;
        if (VBLANK_QUEUE)
            arm_through(VBLANK_QUEUE);
        else
            CHECK(kw_arch_irq_enable(KW_DT_VSYNC_IRQ, KW_DT_VSYNC_IRQ_PRIO) == KW_OK);
        kw_arch_mb();
        capture->remaining = target_edges[1];
        display->remaining = FRAMES;
        if (VBLANK_QUEUE) {
            /* Delay the first interrupt through at least two updates.
             * 설정이 두 번 반영될 때까지 첫 VSYNC 인터럽트를 막아 둔다. */
            while (blank->applied < 2u)
                kw_arch_cpu_relax();
            CHECK(!got[profile] && blank->commit >= 2u);
            masked[profile] = blank->applied;
            if (VBLANK_RECOVERY) {
                /* The queue drained at frame 2. Retry frame 3 after frame 5
                 * and verify it cannot leak into the displayed bank.
                 * 두 번째 설정 후 큐가 비었다. 다섯 번째 경계 뒤에 세 번째를 다시
                 * 보내도 표시 중인 설정에 섞이면 안 된다. */
                while (display->generated < 5u)
                    kw_arch_cpu_relax();
                CHECK(blank->commit == 2u && !blank->enqueue);
                arm_through(3u);
                CHECK(blank->late == 1u && blank->commit == 2u && !blank->enqueue);
                inspect();
            }
            CHECK(kw_arch_irq_enable(KW_DT_VSYNC_IRQ, KW_DT_VSYNC_IRQ_PRIO) == KW_OK);
        }
        while (!kw_arch_load(&done[0]) || !kw_arch_load(&done[1]))
            kw_thread_sleep(1);
        kw_arch_mb();
        kw_arch_irq_disable(KW_DT_VSYNC_IRQ);
        kw_arch_irq_sync(KW_DT_VSYNC_IRQ);
        while (VBLANK_QUEUE && blank->enqueue)
            kw_arch_cpu_relax();
        report(profile);
        profiles_done++;
    }
    stop(0);
}

/* Keep CPU 3 busy even at the highest normal priority. The hard stage
 * runs in its IRQ without waiting for a scheduler tick.
 * 코어 3에서 최고 우선순위 작업을 계속 돌린다. 하드 단계는 틱을 기다리지 않는다. */
static void busy(void *arg)
{
    (void)arg;
    for (;;)
        workload = (workload << 1) ^ (workload >> 7) ^ 0x13579bdu;
}

int main(void)
{
    kw_kernel_init();
    prepare(0);
    prepare(1);
    CHECK(kw_trig_init(&sync, &cfg) == KW_OK);
    CHECK(kw_trig_set_swap(&sync, &update, NULL) == KW_OK);
    CHECK(kw_thread_create(&load, "busy", busy, NULL, stacks[1], sizeof stacks[1], 0, KW_CORE(KW_DT_VSYNC_IRQ)) == KW_OK);
    CHECK(kw_thread_create(&controller, "display", run, NULL, stacks[0], sizeof stacks[0], 1, KW_CORE(0)) == KW_OK);
    CHECK(kw_arch_start_secondaries() == 0xffffu);
    kw_kernel_start();
    return 0;
}

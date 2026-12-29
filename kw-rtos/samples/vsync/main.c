/* qemu_m3_c16: hand off a completed back buffer before the next boundary.
 * The device latches it independently of the IRQ. Only the renderer writes
 * pixels. A higher-priority busy thread competes on the same core.
 * 다음 VSYNC 전에 뒷 버퍼를 완성해 등록한다. 장치가 IRQ 처리와 독립적으로 교체한다.
 * 렌더러만 픽셀을 쓰며 같은 코어에서 우선순위가 높은 작업과 경쟁한다. */
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/fmt.h>
#include "devicetree_facts.h"

#define FRAMES 12u
#define CAPTURES 50u
#define DISPLAY_CPU 3u
#define CHECK(c) do { if (!(c)) stop(__LINE__); } while (0)
#ifndef FRAME_STALL
#define FRAME_STALL 0
#endif

/* Reading ack takes a snapshot of the oldest timestamp, sequence and front
 * address. New edges after the read belong to the next IRQ.
 * ack를 읽는 순간 가장 오래된 시각과 일련번호, 표시 중인 버퍼가 저장된다.
 * 그 뒤 발생한 이벤트는 다음 IRQ에서 확인한다. */
struct frame_device {
    uint32_t period_us, remaining, ack, oldest_us, sequence, shown, repeats;
    uint32_t next, generated, coalesced, front, held;
};
static volatile struct frame_device *const display = (void *)KW_DT_VSYNC_REG_BASE;
static volatile struct frame_device *const capture = (void *)KW_DT_CAPTURE_REG_BASE;
static uint32_t pixels[2][128], finished[2], stop_load;
static kw_thread_t renderer, load, controller;
static uint32_t stacks[3][320];
KW_USED uint32_t edges[2], handled[2], merged[2], max_us[2], repeated, swaps, grants, latched;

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

static void present(uint32_t *buffer, uint32_t frame)
{
    unsigned i;
    for (i = 0; i < 128; ++i)
        buffer[i] = frame ^ i;
    /* This M3 is coherent. Clean the back buffer first on a cached system.
     * 이 M3에는 데이터 캐시가 없다. 캐시를 쓰는 보드에서는 먼저 뒷 버퍼를 메모리에 반영한다. */
    kw_arch_mb();
    display->next = (uint32_t)(uintptr_t)buffer;
}

static void render(void *arg)
{
    uint32_t frame = 1;
    (void)arg;
    for (;;) {
        CHECK(kw_thread_notify_wait(1, KW_FOREVER, NULL) == KW_OK);
        /* Never write the active buffer or one already offered to scan-out.
         * 표시 중인 버퍼와 장치에 넘긴 버퍼는 건드리지 않는다. */
        if (!display->next) {
            uint32_t *front = (uint32_t *)(uintptr_t)display->front;
            present(pixels[front == pixels[0]], ++frame);
        }
        kw_thread_yield();
    }
}

void kw_irq_dispatch(uint32_t line)
{
    unsigned ch = line == KW_DT_CAPTURE_IRQ;
    volatile struct frame_device *dev = ch ? capture : display;
    uint32_t count, delta, seq;

    CHECK((ch || line == KW_DT_VSYNC_IRQ) && kw_arch_core_id() == line);
    count = dev->ack;
    if (!count)
        return;
    delta = (uint32_t)kw_time_us() - dev->oldest_us;
    if (delta > max_us[ch])
        max_us[ch] = delta;
    seq = dev->sequence;
    CHECK(seq == edges[ch] + count);
    edges[ch] = seq;
    handled[ch]++;
    merged[ch] += count - 1u;
    if (!ch) {
        uint32_t *front = (uint32_t *)(uintptr_t)dev->shown;
        repeated = dev->repeats;
        swaps = seq - repeated;
        CHECK(swaps && front == pixels[(swaps - 1u) & 1u]);
        CHECK(front[0] == swaps && front[127] == (swaps ^ 127u));
        /* Skip the fifth frame in the delayed-producer test.
         * 지연 시험에서만 다섯 번째 프레임을 준비하지 않는다. */
        if (seq < FRAMES && !(FRAME_STALL && seq == 4u)) {
            int rc;
            CHECK(kw_thread_notify(&renderer, 1) == KW_OK);
            rc = kw_thread_preempt_once(&renderer);
            if (rc == KW_OK)
                grants++;
            else
                CHECK(rc == KW_EBUSY || rc == KW_EAGAIN);
        }
    }
    if (seq == (ch ? CAPTURES : FRAMES)) {
        CHECK(seq == dev->generated && merged[ch] == dev->coalesced);
        CHECK(seq == handled[ch] + merged[ch]);
        kw_arch_mb();
        kw_arch_store(&finished[ch], 1);
    }
}

static void busy(void *arg)
{
    (void)arg;
    while (!kw_arch_load(&stop_load))
        kw_arch_cpu_relax();
}

static void report(unsigned ch)
{
    char buf[144];
    int i, n = kw_snprintf(buf, sizeof buf, "%s CPU %u edges=%u IRQs=%u merged=%u max_us=%u swaps=%u repeats=%u\n",
                            ch ? "Capture" : "VSYNC", ch ? 11u : DISPLAY_CPU, (unsigned)edges[ch],
                            (unsigned)handled[ch], (unsigned)merged[ch], (unsigned)max_us[ch],
                            ch ? 0u : (unsigned)swaps, ch ? 0u : (unsigned)repeated);
    CHECK(n > 0 && (unsigned)n < sizeof buf);
    for (i = 0; i < n; ++i)
        *(volatile uint32_t *)KW_SOC_CONSOLE_ADDR = (uint8_t)buf[i];
}

static void run(void *arg)
{
    (void)arg;
    while (kw_thread_state(&renderer) != KW_THREAD_BLOCKED)
        kw_arch_cpu_relax();
    CHECK(kw_thread_create(&load, "busy", busy, NULL, stacks[1], sizeof stacks[1], 1, KW_CORE(DISPLAY_CPU)) == KW_OK);
    display->period_us = 16667;
    capture->period_us = 4000;
    present(pixels[0], 1);
    if (FRAME_STALL) {
        /* Keep the IRQs disabled through the first VSYNC. The device must
         * still present the frame. Three or more capture edges accumulate.
         * 첫 VSYNC까지 두 IRQ를 막는다. 화면은 바뀌고 보조 이벤트는 세 건 이상 쌓여야 한다. */
        capture->remaining = CAPTURES;
        display->remaining = FRAMES;
        while (!display->generated)
            kw_arch_cpu_relax();
        CHECK(!handled[0] && display->front == (uint32_t)(uintptr_t)pixels[0]);
        latched = 1;
    }
    CHECK(kw_arch_irq_enable(KW_DT_VSYNC_IRQ, KW_DT_VSYNC_IRQ_PRIO) == KW_OK);
    CHECK(kw_arch_irq_enable(KW_DT_CAPTURE_IRQ, KW_DT_CAPTURE_IRQ_PRIO) == KW_OK);
    if (!FRAME_STALL) {
        capture->remaining = CAPTURES;
        display->remaining = FRAMES;
    }
    while (!kw_arch_load(&finished[0]) || !kw_arch_load(&finished[1]))
        kw_thread_sleep(1);
    kw_arch_mb();
    kw_arch_store(&stop_load, 1);
    report(0);
    report(1);
    stop(0);
}

int main(void)
{
    kw_kernel_init();
    CHECK(kw_thread_create(&renderer, "render", render, NULL, stacks[0], sizeof stacks[0], 5, KW_CORE(DISPLAY_CPU)) == KW_OK);
    CHECK(kw_thread_create(&controller, "display", run, NULL, stacks[2], sizeof stacks[2], 1, KW_CORE(0)) == KW_OK);
    CHECK(kw_arch_start_secondaries() == 0xffffu);
    kw_kernel_start();
    return 0;
}

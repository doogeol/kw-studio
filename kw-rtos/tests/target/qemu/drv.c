/* The driver core on the real kernel with real interrupt lines: probe at boot, an operation that is polled there
 * and one in a thread whose end comes as an interrupt while other threads run, time-out, two devices at once, suspend and resume, and a
 * line whose handler finds nothing to do. And what kw_dma_map() says about the memory of this image, whose code runs from RAM.
 * 실제 커널과 실제 인터럽트 라인에서 드라이버 코어를 시험한다. 부트 시 장치 탐색과 폴링으로 처리하는 연산, 다른 스레드들이
 * 실행되는 동안 인터럽트로 끝나는 스레드의 연산, 시간 초과, 두 장치 동시 사용, 일시 중지와 재개, 핸들러가 할 일이 없는 라인을
 * 검사한다. RAM에서 코드가 실행되는 이 이미지의 메모리에 대해 kw_dma_map()의 결과도 확인한다. */
#include "../kernel/test_image.h"
#include "devicetree_generated.h"
#include <kw/dma_map.h>
#include <kw/linker.h>
#include "qtimer.h"

#define ISER (*(volatile uint32_t *)0xE000E100u)
#define US   25u                                /* cycles of the timers in a microsecond / 1마이크로초당 타이머 사이클 수 */
#define DATA(dev) ((volatile struct qtimer_data *)(dev).data)

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, others, runs[2];

static kw_thread_t tmain, tother, tuser[2];
static uint32_t smain[256], sother[96], suser[2][160];
static const struct kw_device *const devs[2] = { &kw_dev_timer0, &kw_dev_timer1 };

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

static void other(void *arg)
{
    (void)arg;
    for (;;)
        others++;
}

static void user(void *arg)
{
    uint32_t n = (uint32_t)(uintptr_t)arg, i;

    for (i = 0; i < 100u; i++) {
        MUST(kw_test_run(devs[n], (37u + 11u * n + i) * US, 50000) == KW_OK);
        runs[n]++;
    }
}

/* 1: a device gets n bytes at the address, and it is this address.
 * 1이면 장치가 해당 주소의 n바이트에 접근할 수 있고 주소가 그대로다. */
static int mapped(uintptr_t at, uint32_t n, enum kw_dma_dir dir)
{
    uint32_t bus = 7u;
    int r = kw_dma_map((void *)at, n, dir, &bus);

    if (r == KW_OK)
        kw_dma_unmap((void *)at, n, dir, bus);
    MUST(r == KW_OK ? bus == at : r == KW_EINVAL && bus == 7u);
    return r == KW_OK;
}

static void dma_memory(void)
{
    static KW_DMA_BUF(buf, 64);
    const uint32_t a = KW_DMA_ALIGN;
    const uintptr_t code = (uintptr_t)__kw_image_start, end = KW_DMA_SIZE((uintptr_t)__kw_image_end);
    const uintptr_t data_end = KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE, code_end = KW_DT_CODE_RAM_BASE + KW_DT_CODE_RAM_SIZE;

    buf[0] = 0x5A;
    MUST(mapped((uintptr_t)buf, sizeof buf, KW_DMA_FROM_DEVICE) && mapped((uintptr_t)buf, sizeof buf, KW_DMA_BIDIRECTIONAL));
    MUST(!mapped((uintptr_t)buf + 1u, a, KW_DMA_TO_DEVICE) && !mapped((uintptr_t)buf, a + 1u, KW_DMA_TO_DEVICE));
    /* The program may be read, never written; what is free behind it may.
     * 프로그램은 읽을 수 있지만 쓸 수 없다. 그 뒤의 빈 공간에는 쓸 수 있다. */
    MUST(mapped(code + a, a, KW_DMA_TO_DEVICE) && mapped(end - a, a, KW_DMA_TO_DEVICE) && mapped(end, a, KW_DMA_FROM_DEVICE));
    MUST(!mapped(code, a, KW_DMA_FROM_DEVICE) && !mapped(code + a, a, KW_DMA_FROM_DEVICE) && !mapped(code + a, a, KW_DMA_BIDIRECTIONAL));
    MUST(!mapped(end - a, a, KW_DMA_FROM_DEVICE) && !mapped(end - a, 2u * a, KW_DMA_FROM_DEVICE));
    /* The ends of the RAMs, and what is none.
     * RAM의 끝과 RAM이 아닌 영역. */
    MUST(mapped(data_end - a, a, KW_DMA_TO_DEVICE) && !mapped(data_end - a, 2u * a, KW_DMA_TO_DEVICE) && !mapped(data_end, a, KW_DMA_TO_DEVICE));
    MUST(mapped(code_end - a, a, KW_DMA_TO_DEVICE) && !mapped(code_end - a, 2u * a, KW_DMA_TO_DEVICE));
    MUST(!mapped(KW_DT_TIMER0_REG_BASE, a, KW_DMA_TO_DEVICE) && !mapped((uintptr_t)buf, 0u - a, KW_DMA_TO_DEVICE));
    MUST(!mapped(0u - (uintptr_t)a, a, KW_DMA_TO_DEVICE) && !mapped(0u - (uintptr_t)a, 2u * a, KW_DMA_FROM_DEVICE));
    MUST(kw_dma_ram_ok((uint32_t)(uintptr_t)buf, 1u, KW_DMA_FROM_DEVICE) && !kw_dma_ram_ok((uint32_t)(uintptr_t)buf, 0u, KW_DMA_TO_DEVICE));
}

static uint32_t on(uint32_t line) { return (ISER >> line) & 1u; }

static void main_thread(void *arg)
{
    uint32_t before, i;

    (void)arg;
    MUST(kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_timer1) && on(8) && on(9));
    /* The thread blocks: another one runs until the handler wakes this one from the vector of the line.
     * 이 스레드가 블로킹되면 라인 벡터에서 핸들러가 이 스레드를 깨울 때까지 다른 스레드가 실행된다. */
    before = others;
    MUST(kw_test_run(&kw_dev_timer1, 3000u * US, 100000) == KW_OK);
    MUST(others != before && DATA(kw_dev_timer1)->irqs == 1u && DATA(kw_dev_timer1)->polls == 0u && kw_drv_irq_missed == 0u);
    /* A time-out, and the operation behind it is not ended by what is left of the first one.
     * 시간 초과된 첫 작업의 흔적이 다음 작업을 끝내지 않아야 한다. */
    MUST(kw_test_run(&kw_dev_timer1, 30000u * US, 2000) == KW_ETIMEOUT);
    MUST(kw_test_run(&kw_dev_timer1, 100u * US, 100000) == KW_OK && DATA(kw_dev_timer1)->irqs == 2u);
    /* Two devices, two threads, two lines.
     * 장치 두 개, 스레드 두 개, 라인 두 개. */
    for (i = 0; i < 2u; i++)
        MUST(kw_thread_create(&tuser[i], "user", user, (void *)(uintptr_t)i, suser[i], sizeof(suser[i]), 5, KW_AFFINITY_ANY) == KW_OK);
    for (i = 0; i < 2u; i++)
        MUST(kw_thread_join(&tuser[i], KW_FOREVER) == KW_OK);
    MUST(runs[0] == 100u && runs[1] == 100u && kw_drv_irq_missed == 0u && kw_irq_spurious == 0u);
    /* Suspended: the lines are off, a call is refused; afterwards everything works again.
     * 일시 중지하면 라인이 꺼지고 호출이 거부된다. 재개하면 다시 모두 동작한다. */
    MUST(kw_pm_suspend() == KW_OK && !on(8) && !on(9) && kw_test_run(&kw_dev_timer0, US, 1000) == KW_ENODEV);
    MUST(kw_pm_resume() == 0 && on(8) && on(9) && kw_test_run(&kw_dev_timer0, 100u * US, 100000) == KW_OK);
    /* A request that the handler does not serve: after KW_IRQ_IDLE_LIMIT runs the line goes off, and the system goes on.
     * 핸들러가 처리하지 않는 요청은 KW_IRQ_IDLE_LIMIT번 실행 뒤 라인이 꺼지며 시스템은 계속 동작한다. */
    DATA(kw_dev_timer1)->deaf = 1;
    MUST(kw_test_run(&kw_dev_timer1, 100u * US, 5000) == KW_ETIMEOUT);
    MUST(kw_irq_spurious == 1u && kw_irq_spurious_line == 9u && !on(9) && on(8));
    MUST(kw_test_run(&kw_dev_timer0, 100u * US, 100000) == KW_OK);
    dma_memory();
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    /* Boot context: interrupts masked, nothing schedules, so the end of the operation is polled.
     * 부트 문맥은 인터럽트가 마스킹되고 스케줄링이 없어 작업 종료를 폴링한다. */
    MUST(kw_dev_init(0) == 0 && kw_dev_is_ready(&kw_dev_timer0) && kw_dev_is_ready(&kw_dev_timer1));
    MUST(kw_test_run(&kw_dev_timer0, 200u * US, 100000) == KW_OK);
    MUST(DATA(kw_dev_timer0)->polls == 1u && DATA(kw_dev_timer0)->irqs == 0u);
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, KW_AFFINITY_ANY);
    (void)kw_thread_create(&tother, "other", other, NULL, sother, sizeof(sother), 9, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

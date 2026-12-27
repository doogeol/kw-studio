/* Cortex-M0 program for the instruction simulator: the class core of the DMA controllers and the driver of the DMA-330 as real
 * machine code, against the C model of the controller. The generator writes 32-bit operands at odd addresses, which a Cortex-M0
 * survives only as single bytes: this is where a compiler that joins them would be found.
 *
 * It starts one transfer, waits for it by polling, and compares the program that the driver has written with the bytes that the
 * manual gives for it. Which one depends on the hardware that test_dma_pl330_m0.py has built: a copy of 65,536 bytes if the
 * manager thread is secure, else 4,102 bytes from interface 3 in bursts of four.
 * test_main() returns 0, or the number of the line whose check failed.
 * 명령어 시뮬레이터용 Cortex-M0 프로그램이다. DMA 컨트롤러의 클래스 코어와 DMA-330 드라이버를 실제 기계어로 실행해 컨트롤러의
 * C 모델과 시험한다. 생성기는 홀수 주소에 32비트 피연산자를 쓴다. Cortex-M0에서는 한 바이트씩 써야 하므로 컴파일러가 쓰기를
 * 합치면 여기서 드러난다. 전송 하나를 시작해 폴링으로 기다린 뒤 드라이버가 작성한 프로그램을 매뉴얼의 바이트열과 비교한다.
 * test_dma_pl330_m0.py가 구성한 하드웨어에 따라 매니저 스레드가 보안 상태면 65,536바이트를 복사하고, 그 외에는 인터페이스
 * 3에서 4개씩 버스트로 4,102바이트를 옮긴다. test_main()은 0 또는 검사에 실패한 줄 번호를 반환한다. */
#include <string.h>
#include <kw/kw.h>
#include <kw/arch/arm/sysreg.h>
#include <kw/drivers/dma.h>
#include <kw/drv_arch.h>
#include <kw/reg.h>
#include "devicetree_generated.h"
#include "dma/pl330.h"

#define MUST(c) do { if (!(c)) return __LINE__; } while (0)
#define TIME_US (*(volatile uint32_t *)0x40002000u)     /* virtual microseconds, a register of the test bench
                                                         * 테스트 환경의 레지스터가 나타내는 가상 시간(마이크로초) */
#define CR0     (KW_DT_DMA0_REG_BASE + 0xE00u)          /* bit 2: the manager is non-secure
                                                         * 비트 2는 매니저가 비보안 상태임을 나타낸다. */

int test_main(void);

/* ---- what the kernel and the architecture layer give an image, for one thread and no interrupts ------------
 * ---- 스레드가 하나이고 인터럽트가 없을 때 커널과 아키텍처 계층이 이미지에 제공하는 기능 */
static uint32_t misuse;

uint32_t kw_spin_lock(kw_spinlock_t *l) { misuse += l->locked; l->locked = 1; return 0; }
void kw_spin_unlock(kw_spinlock_t *l, uint32_t key) { (void)key; misuse += !l->locked; l->locked = 0; }
uint32_t kw_irq_lock(void) { return 0; }
void kw_irq_unlock(uint32_t key) { (void)key; }
int kw_is_in_isr(void) { return 0; }
uint32_t kw_cores_online(void) { return 0; }            /* the scheduler never starts / 스케줄러를 시작하지 않는다. */
uint32_t kw_core_id(void) { return 0; }
kw_thread_t *kw_thread_self(void) { return NULL; }
kw_tick_t kw_tick_get(void) { return 0; }
int kw_thread_sleep(uint32_t ticks) { (void)ticks; misuse++; return KW_OK; }
void kw_mutex_init(kw_mutex_t *m) { (void)m; }
int kw_mutex_lock(kw_mutex_t *m, uint32_t timeout) { (void)m; (void)timeout; return KW_OK; }
int kw_mutex_unlock(kw_mutex_t *m) { (void)m; return KW_OK; }
int kw_arch_irq_enable(uint32_t line, uint32_t prio) { (void)line; (void)prio; return KW_OK; }     /* it stays off
     * 꺼진 채로 둔다. */
void kw_arch_irq_disable(uint32_t line) { (void)line; }
void kw_arch_irq_sync(uint32_t line) { (void)line; }
void kw_arch_irq_pend(uint32_t line) { (void)line; }
void kw_arch_busy_wait(uint32_t us)
{
    uint32_t t = TIME_US;

    while ((uint32_t)(TIME_US - t) < us) {
    }
}

/* ---- test --------------------------------------------------------------------------------------------------
 * ---- 테스트 */
const uint8_t *program;                 /* the test reads it when this program has ended / 프로그램이 끝나면 테스트가 읽는다. */
static uint32_t calls;
static int last;

static void done(void *arg, int status)
{
    misuse += arg != &calls;
    calls++;
    last = status;
}

int test_main(void)
{
    static const uint8_t copy[] = {
        0xBC, 2, 0, 0, 0, 0, 0xBC, 0, 0x00, 0x10, 0x00, 0x80, 0xBC, 2, 0x00, 0x20, 0x00, 0x80, 0xBC, 1, 0xF5, 0x41, 0x7D, 0x00,
        0x20, 3, 0x22, 0xFF, 0x04, 0x08, 0x3C, 2, 0x38, 6, 0x13, 0x34, 0, 0 };
    static const uint8_t receive[] = {
        0xBC, 2, 0, 0, 0, 0, 0xBC, 0, 0x00, 0x10, 0x00, 0x40, 0xBC, 2, 0x00, 0x30, 0x00, 0x80, 0xBC, 1, 0x30, 0x43, 0xCC, 0x00,
        0x35, 0x18, 0x20, 3, 0x22, 0xFF, 0x32, 0x18, 0x27, 0x18, 0x0B, 0x13, 0x3C, 6, 0x38, 10, 0x20, 0, 0x32, 0x18, 0x27, 0x18,
        0x0B, 0x13, 0x38, 6, 0x20, 1, 0x30, 0x18, 0x25, 0x18, 0x09, 0x13, 0x38, 6, 0x13, 0x34, 8, 0 };
    static const struct kw_dma_xfer xfer[2] = {
        { .src = 0x80001000u, .dst = 0x80002000u, .len = 65536u, .dir = KW_DMA_MEM_TO_MEM, .width = 4u },
        { .src = 0x40001000u, .dst = 0x80003000u, .len = 4102u, .dir = KW_DMA_DEV_TO_MEM, .width = 1u, .burst = 4u },
    };
    const struct kw_device *dev = &kw_dev_dma0;
    const uint32_t chan = (kw_reg_read32(CR0) >> 2) & 1u;
    uint32_t left = 1u;

    MUST(kw_dev_init(0) == KW_OK && kw_dev_init(1) == KW_OK && kw_dev_is_ready(dev));
    program = ((const struct pl330_data *)dev->data)->prog[chan];
    MUST(kw_dma_request(dev, chan, 3u, done, &calls) == KW_OK && kw_dma_burst(dev, 1u, 7u) == 4u);
    MUST(kw_dma_start(dev, chan, &xfer[chan]) == KW_OK);
    MUST(memcmp(program, chan ? receive : copy, chan ? sizeof receive : sizeof copy) == 0);
    MUST(kw_dma_status(dev, chan, &left) == KW_DMA_BUSY && left != 0u && calls == 0u);
    MUST(kw_dma_wait(dev, chan, 1000000u) == KW_OK && calls == 1u && last == KW_OK);
    left = 1u;
    MUST(kw_dma_stop(dev, chan, &left) == KW_OK && left == 0u);
    /* one that is stopped before it has moved anything: the peripheral has nothing more, or the first burst cannot be over
     * 아무것도 옮기기 전에 멈춘 경우다. 주변장치에 남은 것이 없거나 첫 버스트가 끝날 수 없다. */
    MUST(kw_dma_start(dev, chan, &xfer[chan]) == KW_OK && kw_dma_stop(dev, chan, &left) == KW_OK);
    MUST(left <= xfer[chan].len && (left & 3u) == (xfer[chan].len & 3u) && calls == 1u);
    MUST(kw_dma_release(dev, chan) == KW_OK && misuse == 0u);
    return 0;
}

/* The ways that a program goes most often, one after another, with nobody else at work: tests/emu/paths/test_paths.py follows
 * every instruction and compares cycles, bytes, jumps through pointers, locks and reads of device states with
 * budgets.tsv. A new path is a function here (or in module.c, which calls the same from a loadable module), a line in
 * the table and a row in budgets.tsv.
 * 프로그램이 가장 자주 거치는 경로를 다른 작업 없이 하나씩 실행한다. tests/emu/paths/test_paths.py가 각 명령어를 추적하고
 * 사이클 수, 바이트 수, 포인터를 통한 분기, 잠금, 장치 상태 읽기를 budgets.tsv와 비교한다. 경로를 추가하려면 여기 또는 로드
 * 가능한 모듈에서 같은 호출을 하는 module.c에 함수를 만들고 표와 budgets.tsv에 한 행씩 넣는다. */
#include "../kernel/test_image.h"
#include "devicetree_generated.h"
#include <kw/drv_os.h>
#include <kw/kw_export.h>
#include <kw/kw_module.h>
#include <kw/kw_trig.h>
#include <kw/dma_map.h>
#include <kw/drivers/clock.h>
#include <kw/drivers/dma.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/serial.h>
#include <kw/drivers/spi.h>
#include <kw/drivers/timer.h>
#include <kw/drivers/watchdog.h>
#include <kw/emmc.h>
#include <kw/storage.h>
#include <kw/typed.h>
#include "pathdev.h"
#include "pathmmc.h"
#include "paths.h"

#define DATA ((volatile struct pathdev_data *)kw_dev_path0.data)
#define EMMC ((volatile struct pathmmc_data *)kw_dev_emmc0.data)

/* The runner writes the module file and its length before the first instruction.
 * 실행기가 첫 명령 전에 모듈 파일과 길이를 쓴다. */
KW_USED KW_NOINIT uint8_t path_file[4096];
KW_USED KW_NOINIT uint32_t path_file_size;
/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED const struct path *path_rows[2];
KW_USED uint32_t path_counts[2];
KW_USED volatile uint32_t failed_row;
KW_USED volatile uint32_t path_line;

static KW_NOINIT uint8_t arena[4096] __attribute__((aligned(8)));
static kw_thread_t main_t, high_t, reader_t, tick_t;
static uint32_t main_stack[256], high_stack[128], reader_stack[192], tick_stack[128];
static volatile uint32_t started;               /* the devices are / 장치가 시작됐는지 나타낸다 */

static kw_spinlock_t lock;
static kw_atomic_t word, other;
static kw_sem_t sem, gate;
static kw_mutex_t mutex;
static kw_msgq_t queue;
static uint32_t queue_buf[4], in[4] = { 1, 2, 3, 4 }, out[4];
static uint32_t woken;

static const char text[] = "0123456789abcdef";
static uint8_t bytes[256];
static kw_flash_t selected_flash;
static const struct kw_device *selected_dev;
static uint32_t copy_from[16], copy_to[16];
static struct kw_dma_xfer copy = { .len = sizeof copy_to, .width = 4u };
static volatile uint32_t received;
static const struct kw_spi_config spi_cfg = { .hz = 52000000u, .bits = 8, .cs = 1 };       /* beside the flash, which is on line 0
     * 라인 0에 있는 플래시 옆 */
static const uint8_t spi_out[4] = { 0x9F };
static uint8_t spi_in[4];
static const struct kw_spi_buf spi_bufs[] = { { .tx = spi_out, .rx = spi_in, .len = 4 } };

/* The trigger. Its line of jobs holds up to JOBS of them; the last one is that of the measured call.
 * 트리거의 작업 대기열에는 최대 JOBS개가 들어가고 마지막 항목이 측정 대상 호출의 작업이다. */
#define JOBS 255u
static void none(const kw_trig_ctx_t *c, void *arg) { (void)c; (void)arg; }
static const kw_trig_cfg_t trig_cfg = { .max_hard = 10, .max_jobs = JOBS };
static const kw_trig_ent_t e_isr = { none, NULL, 0, KW_TRIG_ISR, 0, 0 };
static const kw_trig_ent_t trig_ent[] = {
    { none, NULL, 0, KW_TRIG_ISR, 0, 0 }, { none, NULL, 0, KW_TRIG_ISR, 0, 0 }, { none, NULL, 0, KW_TRIG_ISR, 0, 0 },
};
static const kw_trig_set_t trig_set = { trig_ent, 3, 0, 0 };
static kw_trig_t trig;
static kw_trig_job_t jobs[JOBS];
static uint32_t trig_due, trig_from;

/* How often each path runs. The way through the software lock of two cores depends on whose turn it is, and each operation
 * passes the turn on. A path may do that an odd number of times itself: with two runs both could start from the same state.
 * The longest run counts.
 * 각 경로의 실행 횟수다. 두 코어의 소프트웨어 잠금 경로는 누구 차례인지에 따라 다르고 연산마다 차례를 넘긴다. 경로 자체가 홀수
 * 번 차례를 넘기면 두 번 실행해도 같은 상태에서 시작할 수 있다. 가장 오래 걸린 실행을 기준으로 한다. */
#if KW_CFG_NUM_CORES > 1
#define TURNS 4u
#else
#define TURNS 1u
#endif

FATAL_ENDS_THE_RUN

/* ---- the calls -----------------------------------------------------------------------------------
 * 호출 */
PATH(run_irq_lock, uint32_t key = kw_irq_lock(); kw_irq_unlock(key))
PATH(run_spin, uint32_t key = kw_spin_lock(&lock); kw_spin_unlock(&lock, key))
PATH(run_self, __asm volatile("" : : "r"(kw_thread_self())))
PATH(run_atomic, (void)kw_atomic_inc(&word))
PATH(run_give, (void)kw_sem_give(&sem))
PATH(run_take, (void)kw_sem_take(&sem, KW_FOREVER))
PATH(run_mutex, (void)kw_mutex_lock(&mutex, KW_FOREVER); (void)kw_mutex_unlock(&mutex))
PATH(run_msgq, (void)kw_msgq_send(&queue, in, KW_FOREVER); (void)kw_msgq_recv(&queue, out, KW_FOREVER))
PATH(run_wake, (void)kw_sem_give(&gate))
PATH(run_device, (void)kw_path_set(&kw_dev_path0, 7))
PATH(run_line, __asm volatile("nop"))          /* the runner raises the line meanwhile
                                                * 그사이 실행기가 라인에 인터럽트를 발생시킨다 */
/* The classes. What a device behind them does in its own time is no part of it: the FIFO of the UART has room, and a byte on
 * the wires of SPI takes less than the CPU needs to look (devices.dtsi).
 * 클래스 호출을 측정한다. 장치 자체 동작 시간은 제외한다. UART의 FIFO에 여유가 있고 SPI 선로에서 한 바이트가 이동하는 시간이
 * CPU의 확인 시간보다 짧다(devices.dtsi). */
PATH(run_clock, (void)kw_clkdev_enable(&kw_dev_clkc, 7); (void)kw_clkdev_disable(&kw_dev_clkc, 7))
PATH(run_write1, (void)kw_serial_write(&kw_dev_uart0, text, 1))
PATH(run_write16, (void)kw_serial_write(&kw_dev_uart0, text, 16))
PATH(run_atomic16, (void)kw_serial_write_atomic(&kw_dev_uart0, text, 16))
PATH(run_byte, __asm volatile("nop"))           /* a byte arrives; the thread that waits for it runs and waits again
                                                 * 바이트 하나가 도착하면 대기 스레드가 실행된 뒤 다시 기다린다 */
PATH(run_spi, (void)kw_spi_transfer(&kw_dev_spi0, &spi_cfg, spi_bufs, 1))
PATH(run_spi_held, (void)kw_spi_transfer_held(&kw_dev_spi0, &spi_cfg, spi_bufs, 1))
PATH(run_flash16, (void)kw_flash_read(&kw_dev_nor0, 0x100000u, bytes, 16))
PATH(run_fixed16, (void)kw_flash_read(KW_HANDLE(NOR0), 0x100000u, bytes, 16))
PATH(run_raw16, (void)kw_flash_read(selected_dev, 0x100000u, bytes, 16))
PATH(run_slot16, (void)kw_flash_read(selected_flash, 0x100000u, bytes, 16))
PATH(run_flash256, (void)kw_flash_read(&kw_dev_nor0, 0x100000u, bytes, 256))
PATH(run_quad256, (void)kw_flash_read(&kw_dev_nor1, 0x100000u, bytes, 256))
PATH(run_part16, (void)kw_part_read(&kw_partitions[KW_PART_NOR_DATA], 0, bytes, 16))
PATH(run_emmc_read, (void)kw_emmc_read(&kw_dev_emmc0, KW_EMMC_AREA_USER, 100, bytes, 1))
PATH(run_emmc_write, (void)kw_emmc_write(&kw_dev_emmc0, KW_EMMC_AREA_USER, 100, bytes, 1))
PATH(run_emmc_64, (void)kw_emmc_read(&kw_dev_emmc0, KW_EMMC_AREA_USER, 100, bytes, 64))
PATH(run_feed, (void)kw_wdt_feed(&kw_dev_wdt0))
PATH(run_count, (void)kw_hwtimer_read(&kw_dev_tim0))
PATH(run_dma, (void)kw_dma_start(&kw_dev_dma0, 7, &copy))
/* The runner knows a path by its function, so each has one of its own; the comments keep the compiler from folding them.
 * 실행기가 함수로 경로를 구분하므로 경로마다 전용 함수를 둔다. 주석은 컴파일러가 함수들을 합치지 못하게 한다. */
PATH(run_post, __asm volatile("/* last */"); (void)kw_trig_post(&trig, &jobs[JOBS - 1u], trig_due, NULL))
PATH(run_post_64, __asm volatile("/* 64 */"); (void)kw_trig_post(&trig, &jobs[JOBS - 1u], trig_due, NULL))
PATH(run_post_255, __asm volatile("/* 255 */"); (void)kw_trig_post(&trig, &jobs[JOBS - 1u], trig_due, NULL))
PATH(run_cancel, (void)kw_trig_cancel(&jobs[JOBS - 1u], &trig_from))
/* The driver of path0 is the source: its handler ends before the return.
 * path0의 드라이버가 발생원이다. 복귀하기 전에 핸들러가 끝난다. */
PATH(run_nothing, __asm volatile("/* nothing */"); kw_arch_irq_pend(KW_DT_PATH0_IRQ))
PATH(run_frame, __asm volatile("/* frame */"); kw_arch_irq_pend(KW_DT_PATH0_IRQ))

/* ---- around them ---------------------------------------------------------------------------------
 * 호출 전후 처리 */
static void before_atomic(void) { kw_atomic_set(&word, 0); }
static int after_atomic(void) { return kw_atomic_get(&word) == 1u; }
static void before_give(void) { kw_sem_init(&sem, 0, 0); }
static void before_take(void) { kw_sem_init(&sem, 1, 0); }
static int after_give(void) { return sem.count == 1u; }
static int after_take(void) { return sem.count == 0u; }
static void before_mutex(void) { kw_mutex_init(&mutex); }
static int after_mutex(void) { return mutex.owner == NULL && kw_thread_self()->mutexes == 0u; }
static void before_msgq(void) { kw_msgq_init(&queue, queue_buf, sizeof(in), 1); }
static int after_msgq(void) { return out[0] == 1u && out[3] == 4u; }
static void before_wake(void) { woken = 0; }
static int after_wake(void) { return woken == 1u; }
static void before_device(void) { DATA->value = 0; }
static int after_device(void) { return DATA->value == 7u; }
static void before_line(void) { DATA->handled = 0; }
static int after_line(void) { return DATA->handled == 1u; }
static void before_byte(void) { received = 0; }
static int after_byte(void) { return received == 1u; }
/* The first transfer programs the controller for this device: that is not on the way of the others.
 * 첫 전송에서 이 장치에 맞게 컨트롤러를 설정한다. 이후 전송에서는 이 경로를 거치지 않는다. */
static void before_spi(void) { (void)kw_spi_transfer(&kw_dev_spi0, &spi_cfg, spi_bufs, 1); spi_in[1] = 0; }
static int after_spi(void) { return spi_in[1] == 0xEFu; }
static void before_held(void) { before_spi(); (void)!kw_spi_lock(&kw_dev_spi0); }
static int after_held(void) { kw_spi_unlock(&kw_dev_spi0); return spi_in[1] == 0xEFu; }
static void before_flash(void)
{
    (void)kw_flash_read(&kw_dev_nor0, 0, bytes, 1);     /* as before_spi() / before_spi()와 같다 */
    (void)kw_flash_read(&kw_dev_nor1, 0, bytes, 1);
    bytes[15] = bytes[255] = 0;
}
/* Resolve the name once, outside the measured read, just as an application does at startup.
 * 앱이 시작할 때처럼 이름은 한 번만 찾고 읽기에 걸리는 시간만 잰다. */
static void before_selected(void)
{
    selected_dev = kw_dev_find_class("nor0", KW_CLASS_FLASH);
    selected_flash = kw_flash_find("nor0");
    before_flash();
}
static int after_16(void) { return bytes[15] == 0xFFu && bytes[255] == 0u; }
static int after_256(void) { return bytes[15] == 0xFFu && bytes[255] == 0xFFu; }
static void before_emmc(void) { EMMC->commands = EMMC->moved = 0; }
static int after_emmc(void) { return EMMC->commands == 2u && EMMC->moved == 1u; }
static int after_emmc_64(void) { return EMMC->commands == 3u && EMMC->moved == 64u; }
static void before_dma(void) { copy_from[15] = 5; copy_to[15] = 0; }
static int after_dma(void)
{
    return kw_dma_wait(&kw_dev_dma0, 7, 1000) == KW_OK && kw_dma_stop(&kw_dev_dma0, 7, NULL) == KW_OK && copy_to[15] == 5u;
}
/* `others` jobs in the line, one per frame. The measured one goes behind them, or in front of the last one.
 * 대기열에 프레임마다 하나씩 `others`개의 작업이 있다. 측정할 작업은 모두의 뒤나 마지막 작업 앞에 넣는다. */
static void trig_line(uint32_t others, uint32_t in_front)
{
    uint32_t i, now = kw_trig_frame(&trig);

    for (i = 0; i < JOBS; i++)
        (void)kw_trig_cancel(&jobs[i], NULL);
    for (i = 0; i < others; i++) {
        kw_trig_job_init(&jobs[i], &e_isr, 0, 0);
        (void)!kw_trig_post(&trig, &jobs[i], now + 2u + 2u * i, NULL);
    }
    kw_trig_job_init(&jobs[JOBS - 1u], &e_isr, 0, 0);
    trig_due = now + 2u + 2u * others - (in_front != 0u ? 3u : 0u);
}
static void before_last(void) { trig_line(JOBS - 1u, 0); }
static void before_64(void) { trig_line(63, 1); }
static void before_255(void) { trig_line(JOBS - 1u, 1); }
static void before_cancel(void) { before_64(); (void)!kw_trig_post(&trig, &jobs[JOBS - 1u], trig_due, NULL); }
static int after_post(void)
{
    return jobs[JOBS - 1u].trig == &trig && jobs[JOBS - 1u].due == trig_due &&
           (jobs[JOBS - 1u].next == NULL || jobs[JOBS - 1u].next->next == NULL);
}
static int after_cancel(void) { return trig_from == trig_due && jobs[JOBS - 1u].trig == NULL && trig.n_jobs == 63u; }
/* A frame with nothing to do, and one with a list and 10 jobs that are attached.
 * 할 일이 없는 프레임 하나와 목록 및 작업 10개가 연결된 프레임 하나. */
static void before_nothing(void) { trig_line(0, 0); DATA->trig = &trig; trig_due = kw_trig_frame(&trig) + 1u; }
static void before_frame(void)
{
    uint32_t i;

    before_nothing();
    (void)kw_trig_set_swap(&trig, &trig_set, NULL);
    for (i = 0; i < 10u; i++) {
        kw_trig_job_init(&jobs[i], &e_isr, 1, 0);
        (void)!kw_trig_attach(&trig, &jobs[i], NULL);
    }
}
static int after_nothing(void) { DATA->trig = NULL; return kw_trig_done(&trig) == trig_due; }
static int after_frame(void)
{
    (void)kw_trig_set_swap(&trig, NULL, NULL);
    return after_nothing() && jobs[0].due == trig_due + 1u && jobs[9].due == trig_due + 1u;
}

static const struct path rows[] = {
    { "kw_irq_lock+unlock",     NULL,          run_irq_lock, NULL },
    { "kw_spin_lock+unlock",    NULL,          run_spin,     NULL },
    { "kw_thread_self",         NULL,          run_self,     NULL },
    { "kw_atomic_inc",          before_atomic, run_atomic,   after_atomic },
    { "kw_sem_give",            before_give,   run_give,     after_give },
    { "kw_sem_take",            before_take,   run_take,     after_take },
    { "kw_mutex_lock+unlock",   before_mutex,  run_mutex,    after_mutex },
    { "kw_msgq_send+recv 16 B", before_msgq,   run_msgq,     after_msgq },
    { "wake and back",          before_wake,   run_wake,     after_wake },
    { "one-jump class call",    before_device, run_device,   after_device },
    { "line to handler",        before_line,   run_line,     after_line },
    { "kw_clkdev_enable+disable",    NULL,          run_clock,    NULL },
    { "kw_serial_write 1 B",         path_wait_serial, run_write1,   NULL },
    { "kw_serial_write 16 B",        path_wait_serial, run_write16,  NULL },
    { "kw_serial_write_atomic 16 B", path_wait_serial, run_atomic16, NULL },
    { "byte to its reader and back", before_byte,   run_byte,     after_byte },
    { "kw_spi_transfer 4 B",         before_spi,    run_spi,      after_spi },
    { "kw_spi_transfer_held 4 B",    before_held,   run_spi_held, after_held },
    { "kw_flash_read 16 B",          before_flash,  run_flash16,  after_16 },
    { "kw_flash_read 16 B, fixed",   before_flash,  run_fixed16,  after_16 },
    { "kw_flash_read 16 B, pointer", before_selected, run_raw16,    after_16 },
    { "kw_flash_read 16 B, handle",  before_selected, run_slot16,   after_16 },
    { "kw_flash_read 256 B",         before_flash,  run_flash256, after_256 },
    { "kw_flash_read 256 B, quad",   before_flash,  run_quad256,  after_256 },
    { "kw_part_read 16 B",           before_flash,  run_part16,   after_16 },
    { "kw_emmc_read 1 block",        before_emmc,   run_emmc_read,  after_emmc },
    { "kw_emmc_write 1 block",       before_emmc,   run_emmc_write, after_emmc },
    { "kw_emmc_read 64 blocks",      before_emmc,   run_emmc_64,    after_emmc_64 },
    { "kw_wdt_feed",                 NULL,          run_feed,     NULL },
    { "kw_hwtimer_read",             NULL,          run_count,    NULL },
    { "kw_dma_start 64 B",           before_dma,    run_dma,      after_dma },
    { "kw_trig_post, last",          before_last,   run_post,     after_post },
    { "kw_trig_post, last but one of 64",  before_64,  run_post_64,  after_post },
    { "kw_trig_post, last but one of 255", before_255, run_post_255, after_post },
    { "kw_trig_cancel",              before_cancel, run_cancel,   after_cancel },
    { "frame, nothing due",          before_nothing, run_nothing, after_nothing },
    { "frame, 3 ISR and 10 jobs",    before_frame,  run_frame,    after_frame },
};

/* ---- what the module uses ------------------------------------------------------------------------
 * 모듈이 사용하는 기능 */
void path_add(const struct path *more, uint32_t count)
{
    path_rows[1] = more;
    path_counts[1] = count;
}

static int (*path_end)(uint32_t closed);
void path_at_end(int (*end)(uint32_t closed)) { path_end = end; }

/* No tick, so nothing that sleeps.
 * 틱이 없어 잠드는 작업은 쓰지 않는다. */
void path_wait_serial(void) { kw_drv_udelay(200); }

/* More urgent than the thread that measures: it runs as soon as the gate opens, and waits there again.
 * 측정 스레드보다 우선순위가 높아 게이트가 열리자마자 실행하고 다시 그곳에서 기다린다. */
static void high_thread(void *arg)
{
    (void)arg;
    for (;;) {
        (void)kw_sem_take(&gate, KW_FOREVER);
        woken++;
    }
}

/* The drivers sleep while they start their devices, but the image has no tick, so that nothing disturbs the paths. Until then
 * this thread, the least urgent one, makes the ticks.
 * 드라이버는 장치를 시작하는 동안 잠들지만 이 이미지는 측정 경로에 간섭이 없도록 틱을 끈다. 그때까지 우선순위가 가장 낮은 이
 * 스레드가 틱을 만든다. */
static void tick_thread(void *arg)
{
    uint32_t key;

    (void)arg;
    while (!started) {
        kw_drv_udelay(1000000u / KW_CFG_TICK_HZ);
        key = kw_irq_lock();
        kw_tick_isr();
        kw_irq_unlock(key);
    }
}

/* As high_thread(), but it waits for the UART.
 * high_thread()와 같지만 UART를 기다린다. */
static void reader_thread(void *arg)
{
    uint8_t byte;

    (void)arg;
    for (;;)
        if (kw_serial_read(&kw_dev_uart0, &byte, 1, KW_FOREVER) == 1)
            received++;
}

/* The runner measures from the entry of run() to its return.
 * 실행기는 run()의 진입부터 복귀까지 측정한다. */
KW_USED __attribute__((noinline, noclone)) void path_call(void (*run)(void))
{
    run();
    __asm volatile("" : : : "memory");
}

static void main_thread(void *arg)
{
    uint32_t t, i, turn;

    (void)arg;
    path_line = KW_DT_PATH0_IRQ;
    if (kw_dev_init(1) != 0 || kw_storage_attach() != KW_OK)   /* the first call on a partition would compare it with the chip
                                                                * 파티션의 첫 호출에서는 파티션과 칩을 비교한다 */
        finish(1);
    started = 1;
    (void)kw_thread_join(&tick_t, KW_FOREVER);          /* a thread that is ready is work for the scheduler
                                                         * 준비 상태의 스레드가 있으면 스케줄러가 할 일이 생긴다 */
    copy.burst = (uint8_t)kw_dma_burst(&kw_dev_dma0, 4, 8);
    if (kw_dma_map(copy_from, sizeof copy_from, KW_DMA_TO_DEVICE, &copy.src) != KW_OK ||
        kw_dma_map(copy_to, sizeof copy_to, KW_DMA_FROM_DEVICE, &copy.dst) != KW_OK ||
        kw_dma_request(&kw_dev_dma0, 7, 0, NULL, NULL) != KW_OK ||
        kw_thread_create(&reader_t, "reader", reader_thread, NULL, reader_stack, sizeof(reader_stack), 1, KW_CORE(0)) != KW_OK)
        finish(6);
    if (kw_trig_init(&trig, &trig_cfg) != KW_OK)
        finish(7);
    if (path_file_size != 0u &&
        (kw_mod_init(arena, sizeof(arena)) != KW_OK || kw_mod_load(path_file, path_file_size, 0, NULL) != KW_OK))
        finish(2);
    kw_thread_yield();                          /* the thread of the module adds its rows and waits: here, or ...
                                                 * 모듈 스레드가 자기 행을 추가하고 여기서 기다리거나 */
    kw_drv_udelay(2000);                        /* ... on another core, which has nothing to do then
                                                 * 그때 할 일이 없는 다른 코어에서 기다린다 */
    if (path_file_size != 0u && path_counts[1] == 0u)
        finish(3);
    path_rows[0] = rows;
    path_counts[0] = sizeof(rows) / sizeof(rows[0]);
    for (t = 0; t < 2u; t++)
        for (i = 0; i < path_counts[t] * TURNS; i++) {
            const struct path *p = &path_rows[t][i / TURNS];

            failed_row = 100u * t + i / TURNS + 1u;
            if (p->before != NULL)
                p->before();
            for (turn = i % TURNS; turn != 0u; turn--)
                (void)kw_atomic_inc(&other);
            path_call(p->run);
            if (p->after != NULL && !p->after())
                finish(4);
        }
    failed_row = 0;
    if (path_file_size != 0u && (path_end == NULL || path_end(KW_DT_SPI0_REG_BASE) != 0))         /* behind it nothing is written any more
         * 그 뒤에는 더 쓰지 않는다 */
        finish(8);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    if (kw_dev_init(0) != 0)
        finish(5);
    kw_sem_init(&gate, 0, 1);
    (void)kw_thread_create(&high_t, "high", high_thread, NULL, high_stack, sizeof(high_stack), 1, KW_CORE(0));
    (void)kw_thread_create(&main_t, "main", main_thread, NULL, main_stack, sizeof(main_stack), 3, KW_CORE(0));
    (void)kw_thread_create(&tick_t, "tick", tick_thread, NULL, tick_stack, sizeof(tick_stack), KW_PRIO_LOWEST - 1, KW_CORE(0));
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

/* ---- for the module -------------------------------------------------------------------------------
 * 모듈용 */
KW_EXPORT_HEADER(app, "paths.h");
KW_EXPORT_HEADER(app, "pathdev.h");
KW_EXPORT(app, path_add);
KW_EXPORT(app, path_at_end);
KW_EXPORT(app, path_wait_serial);
KW_EXPORT_THIN(app, kw_path_set);

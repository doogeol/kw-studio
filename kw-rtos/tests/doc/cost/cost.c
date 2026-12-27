/* Cycles of the call paths of the kernel, measured on scripts/kwemu by cost.py. The program marks the begin and the end of a
 * path with a store to an address where the runner listens; the runner takes the time and subtracts that of the marks. No
 * tick runs. Every path is called some times, and the runner takes the shortest.
 * cost.py가 scripts/kwemu에서 커널 호출 경로의 사이클 수를 잰다. 프로그램이 실행기가 감시하는 주소에 값을 써 경로의 시작과
 * 끝을 표시한다. 실행기는 측정 시간에서 표시 동작에 걸린 시간을 뺀다. 틱은 꺼 둔다. 경로마다 몇 번씩 호출해 가장 짧은 시간을
 * 택한다. */
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_atomic.h>
#include <kw/reg.h>
#include "../../target/test_host.h"
#include "cost.h"

#define MARK        0x40003000u
#define END         0x80u
#define TIMES       4
#define PATH(id, before, call) do { \
        for (int n_ = 0; n_ < TIMES; n_++) { \
            before; \
            kw_reg_write32(MARK, id); \
            call; \
            kw_reg_write32(MARK, (id) | END); \
        } \
    } while (0)

static kw_sem_t sem, wake, back;
static kw_mutex_t mutex;
static kw_evt_t evt;
static kw_msgq_t msgq;
static uint32_t msgq_buf[16], item[4];
static kw_queue_t queue;
static void *node[4];
static kw_pool_t pool;
static void *pool_mem[4][8];
static kw_heap_t heap;
static uint32_t heap_mem[64] __attribute__((aligned(8)));
static kw_stack_t stack;
static uintptr_t stack_buf[4];
static kw_spinlock_t lock;
static kw_timer_t timer;
static kw_atomic_t word;
static kw_thread_t main_thread, waiter;
static uint32_t main_stack[256] __attribute__((aligned(8))), waiter_stack[128] __attribute__((aligned(8)));
KW_USED volatile uint32_t sink;

static void waiter_main(void *arg)              /* more urgent than main: runs as soon as it is woken
                                                 * main보다 우선순위가 높아 깨우자마자 실행한다. */
{
    uint32_t id = (uint32_t)(uintptr_t)arg;

    for (;;) {
        (void)kw_sem_take(&wake, KW_FOREVER);
        kw_reg_write32(MARK, id | END);
        (void)kw_sem_give(&back);
    }
}

static void wake_up(uint32_t id, uint32_t core)
{
    (void)kw_thread_create(&waiter, "waiter", waiter_main, (void *)(uintptr_t)id, waiter_stack, sizeof waiter_stack, 1, KW_CORE(core));
    for (int n = 0; n < TIMES; n++) {
        while (kw_thread_state(&waiter) != KW_THREAD_BLOCKED) { }
        kw_reg_write32(MARK, id);
        (void)kw_sem_give(&wake);
        (void)kw_sem_take(&back, KW_FOREVER);
    }
    while (kw_thread_state(&waiter) != KW_THREAD_BLOCKED) { }
    (void)kw_thread_abort(&waiter);
    (void)kw_thread_join(&waiter, KW_FOREVER);
}

/* Two callers that differ in nothing but the way to the driver.
 * 드라이버에 접근하는 방식만 다른 두 호출자다. */
__attribute__((noipa)) static int call_direct(const struct kw_device *dev, uint32_t v) { return cost_drv_go(dev, v) + 1; }
__attribute__((noipa)) static int call_class(const struct kw_device *dev, uint32_t v) { return cost_go(dev, v) + 1; }

static void run(void *arg)
{
    const struct kw_device *dev = cost_dev;
    uint32_t key = 0;
    void *p = NULL;
    uintptr_t v;

    (void)arg;
    PATH(0, , );
    PATH(1, , sink = (uint32_t)kw_tick_get());
    PATH(2, , sink = (uint32_t)(uintptr_t)kw_thread_self());
    PATH(3, , key = kw_irq_lock(); kw_irq_unlock(key));
    PATH(4, , key = kw_spin_lock(&lock); kw_spin_unlock(&lock, key));
    PATH(5, , (void)kw_atomic_inc(&word));
    PATH(6, , (void)kw_sem_give(&sem));
    PATH(7, , (void)kw_sem_take(&sem, KW_FOREVER));
    PATH(8, , (void)kw_mutex_lock(&mutex, KW_FOREVER); (void)kw_mutex_unlock(&mutex));
    PATH(9, , (void)kw_evt_set(&evt, 1));
    PATH(10, , (void)kw_msgq_send(&msgq, item, KW_FOREVER));
    PATH(11, , (void)kw_msgq_recv(&msgq, item, KW_FOREVER));
    PATH(12, , kw_queue_append(&queue, &node[n_]));
    PATH(13, , p = kw_queue_get(&queue, KW_FOREVER));
    PATH(14, , p = kw_pool_alloc(&pool); kw_pool_free(&pool, p));
    PATH(15, , p = kw_heap_alloc(&heap, 32, KW_NO_WAIT); kw_heap_free(&heap, p));
    PATH(16, , (void)kw_stack_push(&stack, 1); (void)kw_stack_pop(&stack, &v, KW_FOREVER));
    PATH(17, , (void)kw_timer_start(&timer, 100, 0); (void)kw_timer_stop(&timer));
    PATH(18, , (void)kw_thread_notify(&main_thread, 1));
    PATH(20, , (void)call_direct(dev, 5));
    PATH(21, , (void)call_class(dev, 5));
    wake_up(30, 0);
#if KW_CFG_NUM_CORES > 1
    wake_up(31, 1);
#endif
    sink = (uint32_t)(uintptr_t)p;
    test_exit(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&sem, 0, 0);
    kw_sem_init(&wake, 0, 0);
    kw_sem_init(&back, 0, 0);
    kw_mutex_init(&mutex);
    kw_evt_init(&evt);
    kw_msgq_init(&msgq, msgq_buf, 16, 4);
    kw_queue_init(&queue);
    (void)kw_pool_init(&pool, pool_mem, sizeof pool_mem[0], 4);
    (void)kw_heap_init(&heap, heap_mem, sizeof heap_mem);
    kw_stack_init(&stack, stack_buf, 4);
    kw_timer_init(&timer, NULL, NULL);
    if (kw_thread_create(&main_thread, "main", run, NULL, main_stack, sizeof main_stack, 3, KW_CORE(0)) != KW_OK)
        test_exit(2);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

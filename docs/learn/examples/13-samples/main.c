#include <kw/kw.h>
#include <kw/device.h>
#include <kw/fmt.h>
#include "test_host.h"

enum { DATA = 1u, LOST = 2u };
struct sample { int value, isr; };
static struct sample slots[2];
static kw_msgq_t samples;
static kw_evt_t flags;
static kw_timer_t timer;
static kw_thread_t display;
static uint32_t stack[256];

static void measure(void *arg)
{
    (void)arg;
    static int next = 21;
    struct sample item = { next++, kw_is_in_isr() != 0 };
    int result = kw_msgq_send(&samples, &item, KW_NO_WAIT);
    if (result == KW_OK) {
        (void)kw_evt_set(&flags, DATA);
    } else if (result == KW_EAGAIN) {
        /* 큐가 가득 차면 이번 값을 버린다. 이 실습은 여기서 측정도 끝낸다. */
        (void)kw_timer_stop(&timer);
        (void)kw_evt_set(&flags, LOST);
    }
}

static void show(void *arg)
{
    (void)arg;
    uint32_t bits;
    struct sample a, b;
    if (kw_timer_start(&timer, KW_MS(5), KW_MS(5)) != KW_OK)
        test_exit(__LINE__);

    /* 일부러 값 하나를 놓칠 때까지 기다린다. */
    if (kw_evt_wait(&flags, DATA | LOST, KW_EVT_ALL | KW_EVT_CLEAR,
                    KW_MS(500), &bits) != KW_OK)
        test_exit(__LINE__);
    if (kw_evt_wait(&flags, DATA | LOST, KW_EVT_ANY, KW_NO_WAIT, NULL) != KW_EAGAIN)
        test_exit(__LINE__);
    if (kw_msgq_recv(&samples, &a, KW_NO_WAIT) != KW_OK ||
        kw_msgq_recv(&samples, &b, KW_NO_WAIT) != KW_OK)
        test_exit(__LINE__);

    uint32_t count = kw_timer_status_get(&timer);
    (void)kw_printf("만료=%lu회, 이벤트=0x%lx, 인터럽트에서 측정=%d\n",
                    (unsigned long)count, (unsigned long)bits, a.isr && b.isr);
    (void)kw_printf("꺼낸 값=%d, %d\n", a.value, b.value);
    test_exit(count == 3 && bits == (DATA | LOST) && a.isr && b.isr &&
              a.value == 21 && b.value == 22 ? 0 : __LINE__);
}

int main(void)
{
    kw_kernel_init();
    if (kw_dev_init(0) != 0)
        test_exit(__LINE__);
    if (kw_msgq_init(&samples, slots, sizeof slots[0], 2) != KW_OK)
        test_exit(__LINE__);
    kw_evt_init(&flags);
    kw_timer_init(&timer, measure, NULL);
    if (kw_thread_create(&display, "display", show, NULL, stack,
                         sizeof stack, 4, KW_AFFINITY_ANY) != KW_OK)
        test_exit(__LINE__);
    kw_kernel_start();
    return 0;
}

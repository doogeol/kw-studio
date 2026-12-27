#include <kw/kw.h>
#include <kw/device.h>
#include <kw/fmt.h>
#include "test_host.h"

static kw_thread_t writer, reader;
static uint32_t writer_stack[256], reader_stack[256];
static kw_sem_t ready;
static kw_mutex_t lock;
static int sample, observed;

static void read_sample(void *arg)
{
    (void)arg;
    if (kw_sem_take(&ready, KW_MS(500)) != KW_OK)
        test_exit(__LINE__);
    if (kw_mutex_lock(&lock, KW_MS(500)) != KW_OK)
        test_exit(__LINE__);
    observed = sample;
    if (kw_mutex_unlock(&lock) != KW_OK)
        test_exit(__LINE__);
}

static void write_sample(void *arg)
{
    (void)arg;
    kw_thread_info_t during, after;
    if (kw_mutex_lock(&lock, KW_FOREVER) != KW_OK)
        test_exit(__LINE__);

    sample = 20;
    /* 상속을 관찰하려고 일부러 잠금을 풀기 전에 읽는 쪽을 깨운다. */
    if (kw_sem_give(&ready) != KW_OK)
        test_exit(__LINE__);
    if (kw_thread_get_info(&writer, &during) != KW_OK)
        test_exit(__LINE__);
    sample += 5;
    if (kw_mutex_unlock(&lock) != KW_OK)
        test_exit(__LINE__);

    if (kw_thread_join(&reader, KW_MS(500)) != KW_OK ||
        kw_thread_get_info(&writer, &after) != KW_OK)
        test_exit(__LINE__);
    (void)kw_printf("쓰기 우선순위, 기본=%d, 읽기 대기 중=%d, 잠금 해제 뒤=%d\n",
                    during.base_prio, during.prio, after.prio);
    (void)kw_printf("읽은 값=%d\n", observed);
    test_exit(during.prio == 1 && after.prio == during.base_prio && observed == 25 ? 0 : __LINE__);
}

int main(void)
{
    kw_kernel_init();
    if (kw_dev_init(0) != 0)
        test_exit(__LINE__);
    kw_sem_init(&ready, 0, 1);
    kw_mutex_init(&lock);
    if (kw_thread_create(&writer, "writer", write_sample, NULL, writer_stack,
                         sizeof writer_stack, 4, KW_AFFINITY_ANY) != KW_OK)
        test_exit(__LINE__);
    if (kw_thread_create(&reader, "reader", read_sample, NULL, reader_stack,
                         sizeof reader_stack, 1, KW_AFFINITY_ANY) != KW_OK)
        test_exit(__LINE__);
    kw_kernel_start();
    return 0;
}

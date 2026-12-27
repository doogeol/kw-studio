/* A firmware that copies a block with every DMA controller it has, by every function of class dma that a consumer calls: one
 * program for three drivers, which differ in the numbers of the table only.
 * dma 클래스의 사용자용 함수 모두로 각 DMA 컨트롤러에서 블록을 복사하는 펌웨어다. 표의 숫자만 달리해 한 프로그램으로 세
 * 드라이버를 쓴다. */
#include <kw/kw.h>
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include "devicetree_generated.h"

/* The cells of a `dmas` entry.
 * `dmas` 항목의 셀. */
struct user {
    const struct kw_device *dev;
    uint8_t chan, req;
};
static const struct user users[] = {
    { &kw_dev_dma_a, 7u, 0u },          /* PL080: copies belong on the last channels / PL080에서는 복사에 마지막 채널들을 쓴다 */
    { &kw_dev_dma_b, 0u, 0u },
    { &kw_dev_dma_c, 7u, 15u },         /* DMA-250: the second cell is a priority / DMA-250에서는 두 번째 셀이 우선순위다 */
};

static uint32_t from[16] __attribute__((aligned(32))), to[16] __attribute__((aligned(32)));
KW_USED volatile int results[sizeof users / sizeof users[0]];   /* for a debugger / 디버거용 */
static volatile uint32_t ended;
static kw_thread_t thread;
static uint32_t stack[256];

static void done(void *arg, int status)
{
    (void)arg;
    (void)status;
    ended++;
}

static int copy(const struct user *u)
{
    struct kw_dma_xfer x = { .len = sizeof to, .width = 4u, .burst = (uint8_t)kw_dma_burst(u->dev, 4u, 8u) };
    uint32_t left = 0u;
    int r;

    if (kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &x.src) != KW_OK)
        return KW_EINVAL;
    r = kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &x.dst);
    if (r == KW_OK) {
        r = kw_dma_start(u->dev, u->chan, &x);
        if (r == KW_OK)
            r = kw_dma_wait(u->dev, u->chan, 1000u);
        if (kw_dma_status(u->dev, u->chan, NULL) == KW_DMA_BUSY || kw_dma_stop(u->dev, u->chan, &left) == KW_ETIMEOUT)
            return KW_ETIMEOUT;                 /* the buffers stay mapped / 버퍼 매핑을 유지한다 */
        kw_dma_unmap(to, sizeof to, KW_DMA_FROM_DEVICE, x.dst);
    }
    kw_dma_unmap(from, sizeof from, KW_DMA_TO_DEVICE, x.src);
    return r;
}

static void first(void *arg)
{
    uint32_t i;

    (void)arg;
    (void)kw_dev_init(1);
    for (i = 0; i < sizeof users / sizeof users[0]; i++) {
        results[i] = kw_dma_request(users[i].dev, users[i].chan, users[i].req, done, NULL);
        if (results[i] == KW_OK) {
            results[i] = copy(&users[i]);
            (void)kw_dma_release(users[i].dev, users[i].chan);
        }
    }
}

int main(void);
int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);
    (void)kw_thread_create(&thread, "first", first, NULL, stack, sizeof stack, 1, KW_AFFINITY_ANY);
    kw_kernel_start();
    return 0;
}

/* Some calls of paths.c from a loadable program.
 * 로드 가능한 프로그램에서 paths.c의 일부 호출을 실행한다. */
#include <kw/kw.h>
#include <kw/device.h>
#include <kw/drivers/dma.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/serial.h>
#include <kw/drivers/watchdog.h>
#include "pathdev.h"
#include "paths.h"

static kw_spinlock_t lock;
static kw_sem_t sem, never;
static kw_mutex_t mutex;
static const struct kw_device *dev, *uart, *flash, *wdt;
static uint8_t bytes[16];

PATH(run_spin, uint32_t key = kw_spin_lock(&lock); kw_spin_unlock(&lock, key))
PATH(run_give, (void)kw_sem_give(&sem))
PATH(run_mutex, (void)kw_mutex_lock(&mutex, KW_FOREVER); (void)kw_mutex_unlock(&mutex))
PATH(run_device, (void)kw_path_set(dev, 7))
PATH(run_write1, (void)kw_serial_write(uart, "0", 1))
PATH(run_write16, (void)kw_serial_write(uart, "0123456789abcdef", 16))
PATH(run_flash16, (void)kw_flash_read(flash, 0x100000u, bytes, 16))
PATH(run_feed, (void)kw_wdt_feed(wdt))

static const struct path rows[] = {
    { "kw_spin_lock+unlock, module",  NULL, run_spin,   NULL },
    { "kw_sem_give, module",          NULL, run_give,   NULL },
    { "kw_mutex_lock+unlock, module", NULL, run_mutex,  NULL },
    { "one-jump class call, module",  NULL, run_device, NULL },
    { "kw_serial_write 1 B, module",  path_wait_serial, run_write1,  NULL },
    { "kw_serial_write 16 B, module", path_wait_serial, run_write16, NULL },
    { "kw_flash_read 16 B, module",   NULL, run_flash16, NULL },
    { "kw_wdt_feed, module",          NULL, run_feed,    NULL },
};

/* Behind the measurements: what a program can find by dev->api and dev->drv does nothing for it (kw/drivers/dma.h, kw/drivers/spi.h),
 * neither with good addresses nor with a register of the SPI controller nor on the flash itself. 0, or what was not refused.
 * 측정 후 프로그램이 dev->api와 dev->drv로 찾은 함수가 아무 작업도 하지 않는지 확인한다(kw/drivers/dma.h, kw/drivers/spi.h).
 * 올바른 주소, SPI 컨트롤러 레지스터, 플래시 자체 모두 마찬가지다. 0 또는 거부되지 않은 항목을 반환한다. */
static int jump(uint32_t closed)
{
    const struct kw_device *dma = kw_dev_find("dma0");
    struct kw_dma_xfer x = { .src = (uint32_t)(uintptr_t)bytes, .dst = (uint32_t)(uintptr_t)bytes + 8u, .len = 8, .width = 4 };

    if (dma == NULL)
        return 1;
    if (KW_API(dma, struct kw_dma_ops)->start(dma, 7, &x, 2) != KW_EGUARD)
        return 2;
    x.dst = closed;
    if (KW_API(dma, struct kw_dma_ops)->start(dma, 7, &x, 2) != KW_EGUARD)
        return 3;
    if (KW_API(dma, struct kw_dma_ops)->stop(dma, 2040u, &x.src) != KW_EGUARD)
        return 6;
    if (dma->drv->probe(dma) != KW_EGUARD || flash->drv->probe(flash) != KW_EGUARD || flash->drv->suspend(flash) != KW_EGUARD)
        return 4;
    return kw_flash_read(flash, 0x100000u, bytes, 16) == KW_OK ? 0 : 5;
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    kw_sem_init(&sem, 0, 0);
    kw_sem_init(&never, 0, 0);
    kw_mutex_init(&mutex);
    dev = kw_dev_find("path0");
    uart = kw_dev_find("uart0");
    flash = kw_dev_find("nor0");
    wdt = kw_dev_find("wdt0");
    if (dev == NULL || uart == NULL || flash == NULL || wdt == NULL)
        return 1;
    path_at_end(jump);
    path_add(rows, sizeof(rows) / sizeof(rows[0]));
    (void)kw_sem_take(&never, KW_FOREVER);      /* the rows are in this module: it stays
                                                 * 행이 이 모듈 안에 있으므로 모듈을 유지한다 */
    return 0;
}

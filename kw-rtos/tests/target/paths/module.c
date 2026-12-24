/* Some calls of paths.c from a loadable program. */
#include <kw/kw.h>
#include <kw/device.h>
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
    path_add(rows, sizeof(rows) / sizeof(rows[0]));
    (void)kw_sem_take(&never, KW_FOREVER);      /* the rows are in this module: it stays */
    return 0;
}

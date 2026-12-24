/* Some calls of paths.c from a loadable program. */
#include <kw/kw.h>
#include <kw/device.h>
#include "pathdev.h"
#include "paths.h"

static kw_spinlock_t lock;
static kw_sem_t sem, never;
static kw_mutex_t mutex;
static const struct kw_device *dev;

PATH(run_spin, uint32_t key = kw_spin_lock(&lock); kw_spin_unlock(&lock, key))
PATH(run_give, (void)kw_sem_give(&sem))
PATH(run_mutex, (void)kw_mutex_lock(&mutex, KW_FOREVER); (void)kw_mutex_unlock(&mutex))
PATH(run_device, (void)kw_path_set(dev, 7))

static const struct path rows[] = {
    { "kw_spin_lock+unlock, module",  NULL, run_spin,   NULL },
    { "kw_sem_give, module",          NULL, run_give,   NULL },
    { "kw_mutex_lock+unlock, module", NULL, run_mutex,  NULL },
    { "one-jump class call, module",  NULL, run_device, NULL },
};

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    kw_sem_init(&sem, 0, 0);
    kw_sem_init(&never, 0, 0);
    kw_mutex_init(&mutex);
    dev = kw_dev_find("path0");
    if (dev == NULL)
        return 1;
    path_add(rows, sizeof(rows) / sizeof(rows[0]));
    (void)kw_sem_take(&never, KW_FOREVER);      /* the rows are in this module: it stays */
    return 0;
}

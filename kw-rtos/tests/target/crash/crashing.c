/* A program that leaves a file open with unwritten data, wants to be supervised, starts a thread and fails:
 * crashing [ms before that [syncs]]. After `syncs` updates of the directory the close in the unload finds its log anywhere between
 * empty and full: the full one needs the most stack. */
#include <stdlib.h>
#include <kw/app.h>
#include <kw/kw.h>
#include <kw/kw_fs.h>
#include <kw/supervise.h>

static kw_file_t file;
static kw_thread_t helper;
static uint32_t helper_stack[128];
static const uint8_t data[200] = { 1 };

static void help(void *arg)
{
    (void)arg;
    for (;;)
        (void)kw_thread_sleep(5);
}

int main(int argc, char **argv)
{
    int n = argc > 2 ? (int)strtol(argv[2], NULL, 0) : 0;

    if (kw_fs_open(kw_fs_root(), &file, "/open", KW_FS_O_RDWR | KW_FS_O_CREAT) != KW_OK)
        return 1;
    do {
        if (kw_fs_write(&file, data, sizeof(data)) != (int)sizeof(data) || (n > 0 && kw_fs_sync(&file) != KW_OK))
            return 1;
    } while (n-- > 0);
    if (kw_sup_register("crashing", 1000) < 0)
        return 2;
    if (kw_thread_create(&helper, "helper", help, NULL, helper_stack, sizeof(helper_stack), 6, KW_AFFINITY_ANY) != KW_OK)
        return 3;
    if (argc > 1)
        (void)kw_thread_sleep((uint32_t)strtol(argv[1], NULL, 0));
    __asm__ volatile("udf #7");
    return 4;
}

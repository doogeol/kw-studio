/* A file system on the eMMC of the board: partition "fs" of its devicetree.
 *
 * The thread mounts it, formats it at the very first start, counts the starts of the board in a file and shows the count with what
 * the device is. Then it adds a line to a log every second.
 *
 * Which controller the board has, where it is and how the card is divided stands in the devicetree: this file and its
 * CMakeLists.txt are the same for all of them. */
#include "devicetree_generated.h"
#include <kw/console.h>
#include <kw/device.h>
#include <kw/emmc.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_fs.h>
#include <kw/storage.h>

#ifdef KW_DT_PART_FS_DEVICE
#define LOG_MAX 4096                    /* bytes; then it begins anew */

static kw_fs_t fs;
static struct kw_part_blockdev disk;
static kw_file_t file;                  /* large, with a cache of 512 bytes: not on the stack */
static kw_thread_t thread;
/* littlefs needs about 1 KB, an eMMC call that has to initialise the device again 640 bytes, kw_dev_init(1) 950 bytes. */
static uint32_t stack[2048 / 4] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));

/* For a debugger, and for a board without a console. */
KW_USED int emmc_fs_result;             /* KW_OK, or the error that has ended the demo */
KW_USED uint32_t emmc_fs_starts, emmc_fs_lines;

static void print(const char *text, uint32_t n)
{
    char line[12];                      /* ten digits, the line feed, the 0 */
    uint32_t i = sizeof line;

    line[--i] = 0;
    line[--i] = '\n';
    do {
        line[--i] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n != 0u);
    kw_console_puts(text);
    kw_console_puts(line + i);
}

static int count_starts(void)
{
    int r = kw_fs_read_file(&fs, "/starts", &emmc_fs_starts, sizeof emmc_fs_starts);

    if (r != (int)sizeof emmc_fs_starts) {
        if (r < 0 && r != KW_ENOENT)
            return r;
        emmc_fs_starts = 0;
    }
    emmc_fs_starts++;
    return kw_fs_write_file(&fs, "/starts", &emmc_fs_starts, sizeof emmc_fs_starts);
}

static int add_line(void)
{
    static const char line[] = "one second more\n";
    static kw_fs_dirent_t log;          /* holds a name: not on the stack */
    int full = kw_fs_stat(&fs, "/log", &log) == KW_OK && log.size >= LOG_MAX;
    int r = kw_fs_open(&fs, &file, "/log", KW_FS_O_WRONLY | KW_FS_O_CREAT | (full ? KW_FS_O_TRUNC : KW_FS_O_APPEND)), end;

    if (r != KW_OK)
        return r;
    r = kw_fs_write(&file, line, sizeof line - 1u);
    end = kw_fs_close(&file);           /* here it is on the medium */
    return r < 0 ? r : end;
}

static int start(void)
{
    struct kw_emmc_info info;
    int r;

    (void)kw_dev_init(1);
    if (!kw_dev_is_ready(KW_DT_PART_FS_DEVICE))
        return kw_dev_error(KW_DT_PART_FS_DEVICE);      /* KW_ENODEV: no eMMC is fitted */
    r = kw_emmc_get_info(KW_DT_PART_FS_DEVICE, &info);
    if (r != KW_OK)
        return r;
    print("MiB: ", info.sec_count / 2048u);
    print("clock: ", info.clock_hz);
    print("lines: ", info.bus_width);
    r = kw_blockdev_from_partition(&kw_partitions[KW_PART_FS], &disk, 0);
    if (r == KW_OK)
        r = kw_fs_mount(&fs, &disk.bd, 1);
    if (r == KW_OK)
        r = count_starts();
    if (r == KW_OK)
        print("starts: ", emmc_fs_starts);
    return r;
}

static void demo(void *arg)
{
    (void)arg;
    emmc_fs_result = start();
    while (emmc_fs_result == KW_OK) {
        kw_thread_sleep(KW_MS(1000));
        emmc_fs_result = add_line();
        emmc_fs_lines++;
    }
    print("ended: -", (uint32_t)-emmc_fs_result);
}
#endif

int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);               /* the console, and what it needs */
    kw_console_puts("kw-rtos emmc_fs\n");
#ifdef KW_DT_PART_FS_DEVICE
    if (kw_thread_create(&thread, "demo", demo, NULL, stack, sizeof stack, KW_PRIO_LOWEST / 2, KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, &thread);
#else
    kw_console_puts("the board has no partition \"fs\"\n");   /* a derived board may have switched its eMMC off */
#endif
    (void)kw_arch_start_secondaries();  /* a core that does not answer is left out */
    kw_kernel_start();                  /* never returns */
    return 0;
}

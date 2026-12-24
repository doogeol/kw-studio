/* The same applications as program files: the runner puts them into the PSRAM of the machine (Arm DAI 0385D, table 3-1),
 * each as a word with the size and the file behind it, 64 KB apart. */
#include <kw/app.h>
#include <kw/blockdev.h>
#include <kw/drivers/serial.h>
#include <kw/kw_fs.h>
#include <kw/kw_module.h>
#include "../../kernel/test_image.h"

/* PSRAM: 16 MB, from the build; the runner puts the files there. */
#define FILE_AT(n) (PSRAM + 0x10000u * (n))

KW_USED volatile uint32_t failed_at, missing;
KW_USED volatile int32_t hello_code, quitter_code;

static kw_thread_t first;
static uint32_t first_stack[1024] TEST_STACK;
static uint8_t arena[16 * 1024] __attribute__((aligned(8)));
static uint8_t disk[32 * 512];
static kw_ramdisk_t ramdisk;
static kw_fs_t fs;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

static int load(uint32_t n, int argc, char *const argv[])
{
    kw_mod_loader_t ld;
    int r;

    kw_mod_load_begin(&ld);
    (void)kw_mod_load_write(&ld, (const void *)(FILE_AT(n) + 4u), *(const uint32_t *)FILE_AT(n));
    r = kw_mod_load_end(&ld, KW_MOD_COMMIT, argc, argv);
    if (r == KW_ENOSYM)
        missing = ld.miss;
    return r;
}

static uint32_t references(void) { return kw_console_dev()->state->refs; }

static void first_thread(void *arg)
{
    const uintptr_t lo = (uintptr_t)arena, hi = lo + sizeof arena;
    kw_fs_dirent_t st;
    uint32_t empty, before;
    int code = -1;

    (void)arg;
    MUST(kw_dev_init(1) == 0 && kw_mod_init(arena, sizeof arena) == KW_OK);
    kw_ramdisk_init(&ramdisk, disk, 512, 32);
    MUST(kw_fs_mount(&fs, &ramdisk.dev, 1) == KW_OK);
    kw_fs_set_root(&fs);
    empty = kw_mod_free_bytes();
    before = references();

    MUST(load(0, 0, NULL) == KW_OK && kw_mod_wait("hello", &code, KW_MS(1000)) == KW_OK);
    hello_code = code;
    MUST(load(1, 0, NULL) == KW_OK && kw_mod_wait("quitter", &code, KW_MS(1000)) == KW_OK);
    quitter_code = code;
    MUST(kw_mod_free_bytes() == empty && references() == before);

    /* Killed with all it holds: nothing of it is left. */
    MUST(load(2, 0, NULL) == KW_OK);
    (void)kw_thread_sleep(KW_MS(50));
    MUST(references() == before + 1u);
    MUST(kw_fs_stat(&fs, "/held", &st) == KW_OK && st.size == 0u);      /* open: its text is not in the file yet */
    MUST(kw_mod_unload("holder") == KW_OK);
    MUST(references() == before && kw_mod_free_bytes() == empty);
    MUST(kw_dev_purge(lo, hi) == 0u && kw_fs_purge(lo, hi) == 0u && kw_timer_purge_range(lo, hi) == 0u);
    MUST(kw_fs_stat(&fs, "/held", &st) == KW_OK && st.size == 4u);      /* closed, not only forgotten */
    MUST(kw_fs_unmount(&fs) == KW_OK);
    MUST(kw_serial_flush(kw_console_dev(), 1000) == KW_OK);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_dev_init(0) == 0);
    MUST(kw_thread_create(&first, "first", first_thread, NULL, first_stack, sizeof first_stack, 1, KW_AFFINITY_ANY) == KW_OK);
    kw_kernel_start();
    return 0;
}

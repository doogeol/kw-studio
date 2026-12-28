/* The same applications as program files: the runner puts them into the PSRAM of the machine (Arm DAI 0385D, table 3-1),
 * each as a word with the size and the file behind it, 64 KB apart.
 * 같은 애플리케이션을 프로그램 파일로 사용한다. 실행기가 장비의 PSRAM(Arm DAI 0385D, 표 3-1)에 64 KB 간격으로 크기를 담은 워드
 * 하나와 그 뒤에 파일을 넣는다. */
#include <kw/app.h>
#include <kw/blockdev.h>
#include <kw/drivers/serial.h>
#include <kw/kw_fault.h>
#include <kw/kw_fs.h>
#include <kw/kw_module.h>
#include "../../kernel/test_image.h"

#define ENDS 8u                 /* unloads of talker.c; native_apps.py knows the number
                                 * talker.c의 언로드 횟수다. native_apps.py가 이 수를 안다 */

/* PSRAM: 16 MB, from the build; the runner puts the files there.
 * 빌드에서 정한 PSRAM 16 MB에 실행기가 파일을 넣는다. */
#define FILE_AT(n) (PSRAM + 0x10000u * (n))

KW_USED volatile uint32_t failed_at, missing;
KW_USED volatile int32_t hello_code, quitter_code;

static kw_thread_t first, after;
static uint32_t first_stack[1024] TEST_STACK, after_stack[256] TEST_STACK;
static uint8_t arena[16 * 1024] __attribute__((aligned(8)));
static uint8_t disk[32 * 512];
static kw_ramdisk_t ramdisk;
static kw_fs_t fs;

FATAL_ENDS_THE_RUN
int kw_fault_hook(const kw_fault_info_t *info) { (void)info; return KW_FAULT_KILL_THREAD; }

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

static void print_line(void *arg) { MUST(kw_printf("%s\n", (const char *)arg) > 0); }

/* In a thread of its own: it would wait for ever if the line lock had died with a thread of the program.
 * 별도 스레드에서 실행한다. 프로그램 스레드가 종료될 때 줄 잠금도 사라졌다면 무한정 기다리게 된다. */
static void firmware_prints(const char *text)
{
    MUST(kw_thread_create(&after, "after", print_line, (void *)(uintptr_t)text, after_stack, sizeof after_stack, 1,
                          KW_AFFINITY_ANY) == KW_OK && kw_thread_join(&after, KW_MS(200)) == KW_OK);
}

static void first_thread(void *arg)
{
    const uintptr_t lo = (uintptr_t)arena, hi = lo + sizeof arena;
    kw_fs_dirent_t st;
    uint32_t empty, before, i;
    int code = -1;

    (void)arg;
    MUST(kw_dev_init(1) == 0 && kw_mod_init(arena, sizeof arena) == KW_OK);
    MUST(kw_ramdisk_init(&ramdisk, disk, sizeof disk, 512, 32) == KW_OK);
    MUST(kw_fs_format(&fs, &ramdisk.dev) == KW_OK && kw_fs_mount(&fs, &ramdisk.dev) == KW_OK);
    kw_fs_set_root(&fs);
    empty = kw_mod_free_bytes();
    before = references();

    MUST(load(0, 0, NULL) == KW_OK && kw_mod_wait("hello", &code, KW_MS(1000)) == KW_OK);
    hello_code = code;
    MUST(load(1, 0, NULL) == KW_OK && kw_mod_wait("quitter", &code, KW_MS(1000)) == KW_OK);
    quitter_code = code;
    MUST(kw_mod_free_bytes() == empty && references() == before);

    /* Killed with all it holds: nothing of it is left.
     * 자원을 모두 보유한 채 강제 종료해도 아무것도 남지 않는다. */
    MUST(load(2, 0, NULL) == KW_OK);
    (void)kw_thread_sleep(KW_MS(50));
    MUST(references() == before + 1u);
    MUST(kw_fs_stat(&fs, "/held", &st) == KW_OK && st.size == 0u);      /* open: its text is not in the file yet
         * 열려 있어 아직 텍스트가 파일에 반영되지 않았다 */
    MUST(kw_mod_unload("holder") == KW_OK);
    MUST(references() == before && kw_mod_free_bytes() == empty);
    MUST(kw_dev_purge(lo, hi) == 0u && kw_fs_purge(lo, hi) == 0u && kw_timer_purge_range(lo, hi) == 0u);
    MUST(kw_fs_stat(&fs, "/held", &st) == KW_OK && st.size == 4u);      /* closed, not only forgotten
         * 잊기만 한 것이 아니라 실제로 닫았다 */
    MUST(kw_fs_unmount(&fs) == KW_OK);

    /* Ended in the middle of a line: the line is written to its end, and the next one of the firmware comes out.
     * 줄 중간에서 종료돼도 끝까지 출력되고 이어서 펌웨어의 다음 줄이 나온다. */
    for (i = 0; i < ENDS; i++) {
        MUST(load(3, 0, NULL) == KW_OK);
        (void)kw_thread_sleep(3u + i);
        MUST(kw_mod_unload("talker") == KW_OK && kw_mod_free_bytes() == empty);
        firmware_prints("unloaded");
    }

    /* A fault in kw_printf(), alone and with two threads of another program that wait for the line.
     * 단독 실행 및 다른 프로그램의 두 스레드가 줄을 기다리는 상황에서 kw_printf() 안의 폴트를 시험한다. */
    for (i = 0; i < 2u; i++) {
        MUST(i == 0u || load(3, 0, NULL) == KW_OK);
        MUST(load(4, 0, NULL) == KW_OK);
        (void)kw_thread_sleep(10);
        MUST(kw_fault_count == i + 1u);
        firmware_prints("after the fault");
        MUST(kw_mod_unload("crasher") == KW_OK && (i == 0u || kw_mod_unload("talker") == KW_OK));
        MUST(kw_mod_free_bytes() == empty);
    }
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

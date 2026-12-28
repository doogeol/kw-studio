/* A firmware that fails on request (tests/emu/test_crash.py): a shell with one command for each way to end a run.
 * 요청에 따라 실패하는 펌웨어다(tests/emu/test_crash.py). 실행을 끝내는 방식마다 셸 명령을 하나씩 둔다. */
#include "../test_host.h"
#include <kw/boot.h>
#include <kw/console.h>
#include <kw/crash.h>
#include <kw/diag.h>
#include <kw/kw_fs.h>
#include <kw/kw_module.h>
#include <kw/kw_shell.h>
#include <kw/kw_work.h>
#include <kw/linker.h>
#include <kw/mline.h>
#include <kw/recovery.h>
#include <kw/serial_shell.h>
#include <kw/supervise.h>

#define DISK_BLOCK  512u
#define DISK_BLOCKS 16u

static kw_shell_t shell;
static uint32_t shell_stack[768];
static uint8_t disk_ram[DISK_BLOCK * DISK_BLOCKS] __attribute__((aligned(8)));
static kw_ramdisk_t disk;
static kw_fs_t fs;

/* The instruction whose address and line the record has to name, and the call that leads to it.
 * 기록에 주소와 줄 번호가 나와야 하는 명령어와 그곳에 이르는 호출. */
static __attribute__((noinline)) void undefined_instruction(void) { __asm__ volatile("udf #5"); }
static __attribute__((noinline)) int fails(volatile uint32_t *calls)
{
    undefined_instruction();
    return (int)++*calls;
}

static int cmd_undef(kw_shell_t *sh, int argc, char **argv)
{
    volatile uint32_t calls = 0;

    (void)sh;
    (void)argc;
    (void)argv;
    return fails(&calls);
}

/* late: a client that never checks in.
 * late는 한 번도 상태를 보고하지 않는 클라이언트다. */
static int cmd_late(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    (void)argc;
    (void)argv;
    return kw_sup_register("pump", 40) < 0 ? KW_EINVAL : KW_OK;
}

static int cmd_panic(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    (void)argc;
    (void)argv;
    kw_recovery_panic("no sensor", 0x55AA);
}

/* A block that is freed twice: the kernel calls kw_fatal_hook(3).
 * 블록을 두 번 해제하면 커널이 kw_fatal_hook(3)을 호출한다. */
static int cmd_twice(kw_shell_t *sh, int argc, char **argv)
{
    static uint32_t ram[64];
    static kw_heap_t heap;
    void *p;

    (void)sh;
    (void)argc;
    (void)argv;
    (void)kw_heap_init(&heap, ram, sizeof(ram));
    p = kw_heap_alloc(&heap, 16, KW_NO_WAIT);
    kw_heap_free(&heap, p);
    kw_heap_free(&heap, p);
    return KW_OK;
}

static int cmd_healthy(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    (void)argc;
    (void)argv;
    kw_crash_healthy();
    return KW_OK;
}

/* wait NAME: until that program has ended; its exit code as a machine line.
 * wait NAME은 해당 프로그램의 종료를 기다리고 종료 코드를 기계 판독용 줄로 출력한다. */
static int cmd_wait(kw_shell_t *sh, int argc, char **argv)
{
    struct kw_mline m;
    int code = 0, r = argc == 2 ? kw_mod_wait(argv[1], &code, 5000) : KW_EINVAL;

    kw_mline_begin(&m, 'Y');
    kw_mline_hex(&m, (uint32_t)r);
    kw_mline_hex(&m, (uint32_t)code);
    kw_shell_write(sh, m.buf, kw_mline_end(&m));
    return r;
}

/* left: what loaded modules have left behind: modules, bytes for modules, open files. Counting the files closes them, so it is
 * done only when no module is there; before that the number is ~0.
 * left는 로드된 모듈이 남긴 모듈 수, 모듈용 바이트 수, 열린 파일 수를 보여준다. 파일을 세면 닫히므로 모듈이 없을 때만 센다.
 * 그전에는 ~0이다. */
static int cmd_left(kw_shell_t *sh, int argc, char **argv)
{
    kw_mod_status_t st;
    struct kw_mline m;
    uint32_t modules = kw_mod_list(&st, 1);

    (void)argc;
    (void)argv;
    kw_mline_begin(&m, 'Z');
    kw_mline_hex(&m, modules);
    kw_mline_hex(&m, kw_mod_free_bytes());
    kw_mline_hex(&m, modules == 0u ? kw_fs_purge(0, UINTPTR_MAX) : ~0u);
    kw_shell_write(sh, m.buf, kw_mline_end(&m));
    return KW_OK;
}

static int cmd_quit(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    (void)argc;
    (void)argv;
    test_exit(0);
}

/* mount: in a thread, because a file system wants to block.
 * mount는 파일 시스템에서 블로킹할 수 있어야 하므로 스레드에서 실행한다. */
static int cmd_mount(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    (void)argc;
    (void)argv;
    if (kw_ramdisk_init(&disk, disk_ram, sizeof disk_ram, DISK_BLOCK, DISK_BLOCKS) != KW_OK ||
        kw_fs_format(&fs, &disk.dev) != KW_OK || kw_fs_mount(&fs, &disk.dev) != KW_OK)
        return KW_EIO;
    kw_fs_set_root(&fs);
    return kw_mod_shell_init(&fs);
}

static kw_shell_cmd_t commands[] = {
    { "undef", "", cmd_undef, NULL }, { "late", "", cmd_late, NULL }, { "panic", "", cmd_panic, NULL }, { "twice", "", cmd_twice, NULL },
    { "healthy", "", cmd_healthy, NULL }, { "wait", "", cmd_wait, NULL }, { "left", "", cmd_left, NULL }, { "quit", "", cmd_quit, NULL },
    { "mount", "", cmd_mount, NULL },
};

int main(void);
int main(void)
{
    uint8_t *arena = (uint8_t *)(((uintptr_t)__kw_code_free_start + 7u) & ~(uintptr_t)7u);
    kw_shell_io_t io;
    uint32_t i;

    kw_kernel_init();
    (void)kw_diag_init();
    if (kw_dev_init(0) != 0 || kw_shell_serial_io(&io, KW_DT_CONSOLE) != KW_OK || kw_sup_start(NULL, 10) != KW_OK)
        test_exit(0xE1);
    if (kw_mod_init(arena, (uint32_t)((uintptr_t)__kw_code_free_end - (uintptr_t)arena)) != KW_OK || kw_sys_workq_start() != KW_OK)
        test_exit(0xE2);
    kw_shell_init(&shell, &io);
    for (i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
        if (kw_shell_register(&commands[i]) != KW_OK)
            test_exit(0xE3);
    if (kw_shell_start(&shell, shell_stack, sizeof(shell_stack), 3) != KW_OK)
        test_exit(0xE4);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

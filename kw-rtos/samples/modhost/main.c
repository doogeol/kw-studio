/* modhost: a firmware image that takes loadable modules.
 *
 * Modules run in the code RAM behind the image. The firmware has a shell (insmod, rmmod, lsmod; put, load, run and the other
 * commands for files) and a file system on a RAM disk; at the start it loads what is stored in /mod.
 *
 * The console of this sample is memory, so that it needs no driver: whoever runs the image, a debugger or a simulator, writes
 * characters to console_in[] and reads shell_out[]. The emu_* functions are for a simulator that calls single functions of the
 * firmware and starts no scheduler.
 * modhost는 로드 가능한 모듈을 받는 펌웨어 이미지다. 모듈은 이미지 뒤의 코드 RAM에서 실행한다. 펌웨어에는 셸(insmod, rmmod,
 * lsmod와 파일용 put, load, run 등)과 RAM 디스크의 파일 시스템이 있다. 시작할 때 /mod에 저장된 내용을 로드한다. 이 샘플은
 * 드라이버 없이 쓰도록 메모리를 콘솔로 쓴다. 이미지를 실행하는 디버거나 시뮬레이터가 console_in[]에 문자를 쓰고
 * shell_out[]에서 읽는다. emu_* 함수는 스케줄러를 시작하지 않고 펌웨어 함수를 하나씩 호출하는 시뮬레이터용이다. */
#include <string.h>
#include <kw/device.h>
#include <kw/kw.h>
#include <kw/kw_export.h>
#include <kw/kw_fs.h>
#include <kw/kw_module.h>
#include <kw/kw_shell.h>
#include <kw/linker.h>
#include "modhost.h"

/* ---- functions for modules ----------------------------------------------
 * 모듈용 함수 */
KW_EXPORT_HEADER(app, "modhost.h");

static const demo_ops_t *device;
static int last_report;

int demo_dev_register(const demo_ops_t *ops)
{
    if (device)
        return KW_EBUSY;
    device = ops;
    return KW_OK;
}
KW_EXPORT(app, demo_dev_register);

void demo_dev_unregister(const demo_ops_t *ops)
{
    if (device == ops)
        device = NULL;
}
KW_EXPORT(app, demo_dev_unregister);

void demo_report(int value) { last_report = value; }
KW_EXPORT(app, demo_report);

/* ---- console ------------------------------------------------------------
 * 콘솔 */
/* Input: write console_in[console_in_put % sizeof console_in], then add 1 to console_in_put; console_in_got follows. Output:
 * the first shell_out_len characters of shell_out; set the length to 0 to go on when it is full, what does not fit is lost.
 * 입력은 console_in[console_in_put % sizeof console_in]에 쓴 뒤 console_in_put에 1을 더한다. console_in_got이 뒤따라간다.
 * 출력은 shell_out의 앞 shell_out_len자다. 가득 차면 길이를 0으로 설정해 계속한다. 들어가지 못한 부분은 사라진다. */
uint8_t console_in[256];
volatile uint32_t console_in_put, console_in_got;
char shell_out[4096];
volatile uint32_t shell_out_len;

static int console_getc(void *ctx, uint32_t timeout)
{
    uint32_t start = kw_tick_get();
    int c;

    (void)ctx;
    while (console_in_got == console_in_put) {
        if (timeout != KW_FOREVER && kw_tick_get() - start >= timeout)
            return -1;
        (void)kw_thread_sleep(1);
    }
    c = console_in[console_in_got % sizeof console_in];
    console_in_got++;
    return c;
}

static void console_putc(void *ctx, char c)
{
    uint32_t n = shell_out_len;

    (void)ctx;
    if (n < sizeof shell_out) {
        shell_out[n] = c;
        shell_out_len = n + 1;
    }
}

static kw_shell_t shell;
static const kw_shell_io_t console = { console_getc, console_putc, NULL };

/* ---- files --------------------------------------------------------------
 * 파일 */
/* The disk is the data RAM that the image leaves free, at most 24 KiB. The start does not clear it, so it keeps its files over
 * a reset like the flash that a product would use here.
 * 이미지가 쓰고 남긴 데이터 RAM 중 최대 24 KiB를 디스크로 쓴다. 시작할 때 지우지 않으므로 실제 제품에서 여기에 쓸 플래시처럼
 * 리셋해도 파일이 남는다. */
#define DISK_BLOCK  512u
#define DISK_BLOCKS 48u
#define DISK_LEAST  8u              /* blocks: less is no use as a disk / 블록 수다. 이보다 적으면 디스크로 쓸 수 없다. */

static kw_ramdisk_t disk;
static kw_fs_t fs;

/* fresh != 0: start with a blank disk.
 * fresh != 0이면 빈 디스크로 시작한다. */
static int mount_disk(int fresh)
{
    uint8_t *mem = (uint8_t *)(((uintptr_t)__kw_data_free_start + 7u) & ~(uintptr_t)7u);
    uint32_t blocks = ((uintptr_t)__kw_data_free_end - (uintptr_t)mem) / DISK_BLOCK;

    if (blocks > DISK_BLOCKS)
        blocks = DISK_BLOCKS;
    if (blocks < DISK_LEAST)
        return KW_ENOMEM;
    if (fresh)
        memset(mem, 0xFF, blocks * DISK_BLOCK);
    if (kw_ramdisk_init(&disk, mem, (uint32_t)((uintptr_t)__kw_data_free_end - (uintptr_t)mem), DISK_BLOCK, blocks) != KW_OK)
        return KW_EIO;
    if (kw_fs_mount(&fs, &disk.dev) != KW_OK &&     /* RAM that holds no disk yet: nothing is lost by formatting it
                                                     * 아직 디스크가 없는 RAM이므로 포맷해도 잃을 것이 없다. */
        (kw_fs_format(&fs, &disk.dev) != KW_OK || kw_fs_mount(&fs, &disk.dev) != KW_OK))
        return KW_EIO;
    kw_fs_set_root(&fs);                    /* what a module gets from kw_fs_root() / 모듈이 kw_fs_root()에서 받는 값 */
    (void)kw_fs_shell_init(&fs);
    return kw_mod_shell_init(&fs);
}

/* One line per stored module that this firmware refuses; the others are loaded all the same.
 * 펌웨어가 거부한 저장 모듈마다 한 줄씩 출력한다. 나머지는 그대로 로드한다. */
static void refused(void *ctx, const char *path, int error, uint32_t key)
{
    kw_shell_printf((kw_shell_t *)ctx, "%s: %s", path, kw_err_text(error));
    if (key)
        kw_shell_printf((kw_shell_t *)ctx, " 0x%08x", key);
    kw_shell_puts((kw_shell_t *)ctx, "\n");
}

/* ---- for a simulator without scheduler ----------------------------------
 * 스케줄러 없는 시뮬레이터용 */
static uint32_t boot(uint32_t arena_offset)
{
    uint8_t *arena = __kw_code_free_start + arena_offset;

    kw_kernel_init();
    (void)kw_mod_init(arena, (uint32_t)((uintptr_t)__kw_code_free_end - (uintptr_t)arena));
    return kw_mod_free_bytes();
}

/* Starts the firmware again without the start code: whatever was loaded is gone.
 * 시작 코드 없이 펌웨어를 다시 시작한다. 로드한 것은 모두 사라진다. */
uint32_t emu_boot(uint32_t arena_offset)
{
    kw_mod_status_t st;

    while (kw_mod_list(&st, 1) != 0 && kw_mod_unload(st.name) == KW_OK)
        ;
    device = NULL;
    last_report = 0;
    return boot(arena_offset);
}

int emu_insmod(const void *file, uint32_t size, int argc, char *const argv[])
{
    return kw_mod_load(file, size, argc, argv);
}

/* The same with the file in pieces of `chunk` bytes.
 * 파일을 `chunk`바이트씩 나눠 같은 작업을 한다. */
int emu_insmod_chunked(const uint8_t *file, uint32_t size, uint32_t chunk)
{
    kw_mod_loader_t ld;
    uint32_t off;

    kw_mod_load_begin(&ld);
    for (off = 0; off < size; off += chunk)
        (void)kw_mod_load_write(&ld, file + off, size - off < chunk ? size - off : chunk);
    return kw_mod_load_end(&ld, KW_MOD_COMMIT, 0, NULL);
}

int emu_rmmod(const char *name) { return kw_mod_unload(name); }
uint32_t emu_lsmod(kw_mod_status_t *buf, uint32_t max) { return kw_mod_list(buf, max); }
int emu_ref(const void *addr, int delta) { return kw_mod_ref(addr, delta); }
uint32_t emu_free_bytes(void) { return kw_mod_free_bytes(); }
int emu_dev_present(void) { return device != NULL; }
int emu_dev_call(int op, int arg) { return device ? device->call(op, arg) : -999; }
int emu_dev_name_char(int i) { return device ? device->name[i] : -999; }
int emu_last_report(void) { return last_report; }

/* Saved context of a thread, so that the simulator can run the thread of a program.
 * 시뮬레이터가 프로그램의 스레드를 실행할 수 있도록 저장한 스레드 문맥 */
void *emu_thread_sp(const char *name)
{
    static kw_thread_info_t list[8];
    uint32_t n = kw_thread_list(list, 8), i;

    for (i = 0; i < n; i++)
        if (strcmp(list[i].name, name) == 0)
            return list[i].thread->sp;
    return NULL;
}

void emu_shell_init(void)
{
    shell_out_len = 0;
    kw_shell_init(&shell, &console);
    (void)kw_mod_shell_init(NULL);
}

int emu_fs_init(int fresh) { return mount_disk(fresh) == KW_OK ? 0 : -1; }

int emu_fs_autoload(void) { return kw_fs_load_modules(&fs, "/mod", refused, &shell); }

void emu_shell_feed(const char *data, uint32_t len)
{
    shell_out_len = 0;
    while (len--)
        kw_shell_feed(&shell, *data++);
}

/* Nothing in the image calls them, so main() refers to this list: the linker would drop them.
 * 이미지 안에서 호출하는 곳이 없어 링커가 제거하지 않도록 main()에서 이 목록을 참조한다. */
static void (*const emu_functions[])(void) = {
    (void (*)(void))emu_boot, (void (*)(void))emu_insmod, (void (*)(void))emu_insmod_chunked, (void (*)(void))emu_rmmod,
    (void (*)(void))emu_lsmod, (void (*)(void))emu_ref, (void (*)(void))emu_free_bytes, (void (*)(void))emu_dev_present,
    (void (*)(void))emu_dev_call, (void (*)(void))emu_dev_name_char, (void (*)(void))emu_last_report,
    (void (*)(void))emu_thread_sp, (void (*)(void))emu_shell_init, (void (*)(void))emu_fs_init,
    (void (*)(void))emu_fs_autoload, (void (*)(void))emu_shell_feed,
};

/* ---- start --------------------------------------------------------------
 * 시작 */
static kw_thread_t startup;
static uint32_t startup_stack[512];
static uint32_t shell_stack[512];

/* Devices, files and init() of a driver module may block, so a thread brings them up. The shell takes commands when all that is
 * stored in /mod has been loaded.
 * 장치, 파일과 드라이버 모듈의 init()이 대기할 수 있어 스레드에서 시작한다. /mod에 저장된 것을 모두 로드한 뒤 셸이 명령을
 * 받는다. */
static void startup_main(void *arg)
{
    int r;

    (void)arg;
    (void)kw_dev_init(1);
    r = mount_disk(0);
    kw_shell_init(&shell, &console);
    if (r == KW_OK)
        r = emu_fs_autoload();              /* negative: there is no /mod yet, so nothing to load
                                             * 음수면 아직 /mod가 없어 로드할 것이 없다. */
    else
        kw_shell_printf(&shell, "no disk: %s\n", kw_err_text(r));
    if (r > 0)
        kw_shell_feed(&shell, '\r');        /* a prompt behind the list of refused files
                                             * 거부한 파일 목록 뒤에 표시할 프롬프트 */
    if (kw_shell_start(&shell, shell_stack, sizeof shell_stack, KW_PRIO_LOWEST / 2) != KW_OK)
        kw_fatal_hook(2, &startup);
}

int main(void)
{
    __asm__ volatile("" : : "r"(emu_functions));
    (void)boot(0);
    (void)kw_dev_init(0);
    if (kw_thread_create(&startup, "startup", startup_main, NULL, startup_stack, sizeof startup_stack, 1,
                         KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, &startup);
    kw_kernel_start();
    return 0;
}

/* modhost: a firmware image that accepts loadable modules.
 *
 * The firmware stays as it is; modules built against this exact image are
 * loaded into `module_arena` at run time. The emu_* functions are the entry
 * points the emulator test drives; on real hardware the same calls would sit
 * behind a shell or a download protocol (insmod / rmmod / lsmod). */
#include <string.h>
#include "kw/kw.h"
#include "kw/kw_module.h"
#include "kw/kw_shell.h"
#include "kw/kw_fs.h"
#include "kw/linker.h"
#include "kw_board.h"
#include "modhost.h"

/* The build ID is not stored in the image: the linker defines this symbol
 * AT the ID value (see CMakeLists.txt), so embedding it cannot move any code. */
extern const char kw_build_id_sym[];
#define KERNEL_BUILD_ID ((uint32_t)(uintptr_t)kw_build_id_sym)

static uint8_t module_arena[24 * 1024] __attribute__((aligned(8)));

/* ---- services for modules ---------------------------------------------- */
static const demo_ops_t *device;
static int last_report;

int demo_dev_register(const demo_ops_t *ops)
{
    if (device)
        return KW_EBUSY;
    device = ops;
    return KW_OK;
}

void demo_dev_unregister(const demo_ops_t *ops)
{
    if (device == ops)
        device = NULL;
}

void demo_report(int value) { last_report = value; }

/* ---- single-core board glue -------------------------------------------- */
uint32_t kw_board_core_id(void) { return 0; }
void kw_board_ipi_send(uint32_t core) { (void)core; }

/* ---- entry points ------------------------------------------------------ */
uint32_t emu_boot(uint32_t arena_offset)
{
    device = NULL;
    last_report = 0;
    kw_kernel_init();
    (void)kw_mod_init(module_arena + arena_offset,
                      sizeof(module_arena) - arena_offset, KERNEL_BUILD_ID);
    return kw_mod_free_bytes();
}

int emu_insmod(const void *file, uint32_t size, void *arg)
{
    return kw_mod_load(file, size, arg);
}

/* Same, with the image arriving in small pieces. */
int emu_insmod_chunked(const uint8_t *file, uint32_t size, uint32_t chunk)
{
    kw_mod_loader_t ld;
    uint32_t off;

    kw_mod_load_begin(&ld);
    for (off = 0; off < size; off += chunk)
        (void)kw_mod_load_write(&ld, file + off,
                                size - off < chunk ? size - off : chunk);
    return kw_mod_load_end(&ld, 1, NULL);
}

int emu_rmmod(const char *name) { return kw_mod_unload(name); }
uint32_t emu_lsmod(kw_mod_status_t *buf, uint32_t max) { return kw_mod_list(buf, max); }
int emu_get(const char *name) { return kw_mod_get(name); }
int emu_put(const char *name) { return kw_mod_put(name); }
uint32_t emu_free_bytes(void) { return kw_mod_free_bytes(); }
int emu_dev_present(void) { return device != NULL; }
int emu_dev_call(int op, int arg) { return device ? device->call(op, arg) : -999; }
int emu_dev_name_char(int i) { return device ? device->name[i] : -999; }
int emu_last_report(void) { return last_report; }

/* Saved context of a thread, so the emulator can run an app's thread. */
void *emu_thread_sp(const char *name)
{
    static kw_thread_info_t list[8];
    uint32_t n = kw_thread_list(list, 8), i;
    for (i = 0; i < n; i++)
        if (strcmp(list[i].name, name) == 0)
            return list[i].thread->sp;
    return NULL;
}

/* ---- shell ------------------------------------------------------------- */
/* Output is collected in a buffer here; on a board, putc/getc would be the
 * UART and the shell would run in its own thread (kw_shell_start). */
static kw_shell_t shell;
KW_USED char shell_out[4096];     /* read by the emulator test */
uint32_t shell_out_len;

static void shell_putc(void *ctx, char c)
{
    (void)ctx;
    if (shell_out_len < sizeof(shell_out))
        shell_out[shell_out_len++] = c;
}

/* A RAM disk stands in for the SPI flash here. On a board, fill in a
 * kw_spinor_t with your SPI functions and mount &nor.dev instead. */
static uint8_t disk_mem[48 * 512];
static kw_ramdisk_t disk;
static kw_fs_t fs;

void emu_shell_init(void)
{
    kw_shell_io_t io = { NULL, shell_putc, NULL };
    shell_out_len = 0;
    kw_shell_init(&shell, &io);
}

/* fresh != 0: start from a blank (erased) disk. Otherwise the disk content
 * is kept, like flash across a reboot. Returns the mount result. */
int emu_fs_init(int fresh)
{
    if (fresh)
        memset(disk_mem, 0xFF, sizeof(disk_mem));
    kw_ramdisk_init(&disk, disk_mem, 512, 48);
    if (kw_fs_mount(&fs, &disk.dev, 1) != KW_OK)
        return -1;
    (void)kw_fs_shell_init(&fs);
    return 0;
}

/* Boot-time autoload of every module stored in /mod. */
int emu_fs_autoload(void) { return kw_fs_load_modules(&fs, "/mod"); }

void emu_shell_feed(const char *data, uint32_t len)
{
    shell_out_len = 0;
    while (len--)
        kw_shell_feed(&shell, *data++);
}

int main(void)
{
    (void)emu_boot(0);
    kw_kernel_start();
    return 0;
}

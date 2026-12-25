/* kw-rtos loadable modules: file format 2, macros for module sources, loader and registry.
 *
 * A module file (.kwm) is a small relocatable binary, not an ELF. It is linked at address 0, runs at any address, and
 * names the firmware symbols it uses by 32-bit keys that the loader looks up in the export table of the firmware
 * (kw/kw_export.h). A key covers the name of the symbol and its C declaration with the structures it uses, so a module
 * keeps loading into rebuilt firmware as long as what it uses is unchanged.
 *
 *   KW_MOD_DRIVER  resident module: init() at load, exit() at unload.
 *   KW_MOD_APP     program: main(argc, argv) runs in a thread of its own.
 *
 * Modules are built with kw_add_module() (cmake/module.cmake).
 *
 * Of the functions below a module can call kw_mod_ref(), kw_mod_list(), kw_mod_free_bytes() and, by the name
 * kw_app_exit(), kw_mod_exit(). All others are for the firmware: no thread of a module may be inside the loader.
 *
 * The loader checks every field of a file before it uses it, and runs nothing of a file whose CRC-32 is wrong. The CRC
 * finds damage, not intent: there is no signature, so whoever can write a module file can run code. */
#ifndef KW_MODULE_H
#define KW_MODULE_H

#include <kw/kw.h>
#include <kw/cpu_kind.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- file format 2, little endian ------------------------------------------------------------------ */
/* kw_mod_header_t, char name[KW_MOD_NAME_LEN], the image, the fix-up units (16 bits each), and the CRC-32 of all of that.
 * A unit: bits 0 to 14 are the index of a 32-bit word of the image. Bit 15 clear: the current addend, at first the
 * load address, is added to the word. Bit 15 set: the word holds the key of an import; the address of the export
 * becomes the current addend and the value of the word. Bit 0 of the word clear: a weak import, address 0 if the
 * firmware does not have it. */
#define KW_MOD_ABI          2u          /* byte 2 of the file */
#define KW_MOD_NAME_LEN     16          /* 1 to 15 characters, padded with NUL */
#define KW_MOD_HDR_SIZE     24u         /* bytes of kw_mod_header_t */
#define KW_MOD_MAX_WORDS    0x8000u     /* limit of image_words: 128 KiB */
#define KW_MOD_NO_EXIT      0xFFFFu     /* kw_mod_header_t.exit: the driver cannot be unloaded */
#define KW_MOD_PRIO_DEFAULT 0xFFu       /* priority of a program that leaves it to KW_CFG_MOD_APP_PRIO of the firmware */
#define KW_MOD_MIN_STACK    256u        /* least stack of a program, bytes */
#define KW_MOD_CRC_GOOD     0x2144DF1Cu /* kw_crc32() of a whole valid file, its own CRC included */

/* Type of a module: KW_MOD_DRIVER stays until it is unloaded, KW_MOD_APP ends with its main thread. */
enum { KW_MOD_DRIVER = 1, KW_MOD_APP = 2 };

/* The first 24 bytes of a module file. */
typedef struct kw_mod_header {
    uint8_t  magic[2];      /* 'K', 'W' */
    uint8_t  abi;           /* KW_MOD_ABI */
    uint8_t  cpu;           /* KW_CPU_KIND_xxx of kw/cpu_kind.h; must be that of the firmware */
    uint16_t image_words;   /* size of the image / 4: 1 to KW_MOD_MAX_WORDS */
    uint16_t text_words;    /* leading part of it that is not written after loading */
    uint16_t bss_words;     /* zeroed words behind the image in memory */
    uint16_t unit_count;    /* number of fix-up units */
    uint16_t entry;         /* init() or main(): offset in the image / 2, without the Thumb bit */
    uint16_t exit;          /* exit() of a driver: offset / 2, or KW_MOD_NO_EXIT */
    uint16_t stack_words;   /* program: size of its stack / 4, a multiple of 4; driver: 0 */
    uint8_t  type;          /* KW_MOD_DRIVER or KW_MOD_APP */
    uint8_t  prio;          /* program: thread priority or KW_MOD_PRIO_DEFAULT; driver: 0 */
    uint16_t version;       /* only reported, by kw_mod_list() */
    uint8_t  align;         /* log2 of the alignment of the image in memory: 3, 4 or 5 */
    uint8_t  flags;         /* 0. An older firmware must refuse a file that means more by it */
} kw_mod_header_t;

/* ---- for the source of a module -------------------------------------------------------------------- */
/* What a module says about itself. The packer reads it from section .kwm.info; it is not in the loaded image. */
typedef struct kw_mod_info {
    char name[KW_MOD_NAME_LEN];             /* 1 to 15 characters */
    uint32_t version;                       /* 0 to 65535 */
    uint16_t type;                          /* KW_MOD_DRIVER or KW_MOD_APP */
    uint16_t prio;                          /* program: priority of its main thread */
    uint32_t stack_size;                    /* program: bytes, a multiple of 16, at least KW_MOD_MIN_STACK */
    int (*init)(void);                      /* driver */
    void (*exit)(void);                     /* driver: 0 = cannot be unloaded */
    int (*main)(int argc, char **argv);     /* program */
} kw_mod_info_t;

/* KW_MODULE("name", version, init, exit); at file scope, once: this module is a driver.
 *   int init(void)     runs in the thread that loads the module. 0: loaded; a negative KW_E... value: the load fails with
 *                      it. What it has registered or started by then is removed by the loader.
 *   void exit(void)    runs in the thread that unloads it: gives back what init() took and stops timers, work and
 *                      hardware. 0 instead of a function: the module stays until the next reset.
 * Neither may unload its own module or wait for it. */
#define KW_MODULE(name_, version_, init_, exit_) \
    const kw_mod_info_t kwm_info \
    __attribute__((used, section(".kwm.info"))) = { \
        name_, version_, KW_MOD_DRIVER, 0, 0, init_, exit_, 0 }

/* KW_APP("name", version, main, stack_size, prio); at file scope, once: this module is a program. The same line in a source
 * that includes kw/app.h also makes an application of the firmware.
 *   int main(int argc, char **argv)   its thread; argv[0] is the name of the module, argv[argc] is NULL. The return value,
 *                      or that of kw_app_exit(), is the exit code. When it ends, the other threads of the program are ended.
 *   stack_size         bytes, a multiple of 16, at least KW_MOD_MIN_STACK
 *   prio               a constant below KW_CFG_PRIO_LEVELS, or KW_MOD_PRIO_DEFAULT
 * A program can do without it: with a plain main() these values are arguments of kw_add_module(). */
#ifdef KW_MODULE_BUILD
#define KW_APP(name_, version_, main_, stack_size_, prio_) \
    _Static_assert(sizeof(name_) > 1 && sizeof(name_) <= KW_MOD_NAME_LEN, "KW_APP: a name has 1 to 15 characters"); \
    _Static_assert((prio_) == KW_MOD_PRIO_DEFAULT || ((prio_) >= 0 && (prio_) < KW_CFG_PRIO_LEVELS), \
                   "KW_APP: the firmware has no such priority"); \
    const kw_mod_info_t kwm_info \
    __attribute__((used, section(".kwm.info"))) = { \
        name_, version_, KW_MOD_APP, prio_, stack_size_, 0, 0, main_ }
#endif

/* KW_IMPORTED(fn): non-zero if the firmware provides the function fn, which the module declares with
 * __attribute__((weak)): it then loads without it, too. The portable form of `if (fn)`. */
#define KW_IMPORTED(fn) \
    (__extension__({ extern void *const __kwi_##fn __attribute__((weak)); \
                     __kwi_##fn != (void *)0; }))

/* Portable access to a variable of the firmware: KW_IMPORT_DATA(int, fw_var); at file scope, then KW_DATA(fw_var) wherever
 * `fw_var` would be written. On Arm a plain `extern int fw_var;` works as well; on RISC-V the packer refuses it. */
#define KW_IMPORT_DATA(type, sym)   extern type *const __kwi_##sym
#define KW_DATA(sym)                (*__kwi_##sym)

/* The address that the firmware itself has for the imported function `fn`, for use in code; in an initialiser write plain
 * `fn`. On RISC-V the packer refuses plain `&fn` in code. */
#if defined(__riscv)
#define KW_IMPORT_ADDR(fn) \
    (__extension__({ extern void *const __kwi_##fn; (__typeof__(&fn))(uintptr_t)__kwi_##fn; }))
#else
#define KW_IMPORT_ADDR(fn)          (&(fn))
#endif

/* ---- loader and registry --------------------------------------------------------------------------- */
/* kw_mod_status_t.state.
 *   LIVE     loaded; a program runs
 *   EXITED   a program whose main thread has ended; it stays until somebody has read its exit code
 *   STUCK    unloaded, but something of it may still run: its memory is kept until kw_mod_reap() or kw_mod_unload() can
 *            free it
 *   BUSY     a thread is loading or unloading it right now */
enum { KW_MOD_STATE_LIVE = 1, KW_MOD_STATE_EXITED = 2, KW_MOD_STATE_STUCK = 3, KW_MOD_STATE_BUSY = 4 };

/* Exit code of a program whose main thread ended without returning from main() or calling kw_app_exit(). */
#define KW_MOD_KILLED       (-128)

/* One module in the list of kw_mod_list(). */
typedef struct kw_mod_status {
    char name[KW_MOD_NAME_LEN];
    void *base;             /* address of the image */
    uint32_t size;          /* bytes of its block: registry entry, image, bss; of a program also thread and stack */
    int32_t exit_code;      /* program: result of main() or kw_app_exit(); KW_MOD_KILLED until then */
    uint16_t version;       /* of the file */
    uint16_t refs;          /* pins: kw_mod_ref(), threads in kw_mod_wait() */
    uint8_t type;           /* KW_MOD_DRIVER or KW_MOD_APP */
    uint8_t state;          /* KW_MOD_STATE_xxx */
} kw_mod_status_t;

/* Give the loader its RAM. Every module gets one block of it, for its image, bss, stack and bookkeeping.
 *   mem, size   bytes; the region must be writable and executable, and belongs to the loader from now on. NULL and 0, with
 *               KW_CFG_SYS_HEAP: the block of each module comes from the system heap, and there is no fixed share of the
 *               RAM for modules; all RAM of that heap must be executable then
 * KW_OK; KW_EBUSY: modules are loaded; KW_EINVAL: the region is too small. Boot or thread context, after kw_kernel_init(),
 * before every other call and while no load is in progress. */
int kw_mod_init(void *mem, uint32_t size);

/* State of one load in progress. The caller owns it and may read `miss`; the other fields are private. */
struct kw_mod;
typedef struct kw_mod_loader {
    kw_mod_header_t hdr;
    struct kw_mod *mod;     /* block being filled; NULL before the header is complete */
    uint32_t pos;           /* bytes of the file consumed */
    uint32_t crc;           /* of these bytes */
    uint32_t cur;           /* current addend of the fix-up units */
    uint32_t miss;          /* key of the first import that this firmware does not have, or 0 */
    int16_t error;          /* the first error; it stays */
    uint8_t half;           /* low byte of a unit that is split over two pieces */
} kw_mod_loader_t;

/* Streaming load, for files that arrive in pieces: the file is never stored, every byte goes to its final place.
 * kw_mod_load_begin(), kw_mod_load_write() for the pieces in their order, kw_mod_load_end(). Several loads may be in
 * progress at once, each with a loader object of its own.
 *
 * Prepare `ld`, whatever it held. Any context. */
void kw_mod_load_begin(kw_mod_loader_t *ld);

/* The next `len` bytes of the file, any number. KW_OK or the first error, see kw_mod_load_end(), which must be called in
 * either case; after an error the data is ignored. The call that completes the header takes the memory of the module and
 * answers KW_ENOMEM if there is none: it releases nothing, so call kw_mod_reap() before the load if programs that have ended
 * are to make room. It does not wait. Thread context. */
int kw_mod_load_write(kw_mod_loader_t *ld, const void *data, uint32_t len);

/* Flags of kw_mod_load_end(). */
#define KW_MOD_COMMIT   1u  /* start the module; without it the load is abandoned */
#define KW_MOD_DETACH   2u  /* program: nobody will call kw_mod_wait(); kw_mod_reap() releases it when it has ended */

/* End a load: check the file and start the module. `ld` is used up afterwards.
 *   flags        KW_MOD_COMMIT, with KW_MOD_DETACH or without
 *   argc, argv   arguments of a program behind its name, copied to its stack; argv may be NULL if argc is 0
 * KW_OK: the module is LIVE. Otherwise nothing of it stays loaded, except as noted for init():
 *   KW_ENOEXEC   not a module file, truncated or damaged
 *   KW_EVERSION  built for another CPU kind or module format
 *   KW_ENOSYM    undamaged, but it needs a symbol that this firmware does not export with that declaration; ld->miss is
 *                the key, which `kwmod.py info` and the key files of the firmware list
 *   KW_ENOMEM    no block of that size is free
 *   KW_EEXIST    a module of this name is loaded
 *   KW_EINVAL    abandoned; the arguments do not fit the stack, or leave less than the firmware needs for a thread
 *                (KW_ARCH_STACK_MIN_WORDS: with FPU and stack guard more than KW_MOD_MIN_STACK); the firmware has no
 *                such priority; init() returned a positive value
 *   other        the negative value of init(). If something that the failed init() started cannot be ended, the block stays
 *                listed as STUCK
 * A program is LIVE before main() starts, even if main() runs before this call returns; it cannot be unloaded until then.
 * Thread context, no lock is held while init() runs. A module whose loading thread is killed in this call cannot be unloaded
 * before the next reset; the same holds for kw_mod_unload(). */
int kw_mod_load_end(kw_mod_loader_t *ld, uint32_t flags, int argc, char *const argv[]);

/* kw_mod_reap(), then the three calls above for a complete file of `size` bytes in memory, with KW_MOD_COMMIT. The file is
 * not needed afterwards. */
int kw_mod_load(const void *file, uint32_t size, int argc, char *const argv[]);

/* Unload the module `name`. A driver: its device drivers are unregistered, then exit() is called; a program: its threads
 * are ended. Then everything that still leads into its block is removed: device drivers, callbacks, timers, jobs and lists of
 * triggers, work, shell commands, threads, device references, open files. The same goes for the blocks that it has from
 * kw_malloc(), which gives it no more from here on. Then all its memory is freed.
 *   KW_EINVAL    no such module, or the caller is a thread of it
 *   KW_EBUSY     it is pinned, or being loaded or unloaded, or a driver without exit(), or one of its devices is in use.
 *                Nothing has changed. Or a thread has the lock of the class of a device longer than
 *                KW_CFG_MOD_KILL_WAIT_MS: the module stays, its devices have stopped (kw_driver_unregister()); call again
 *   KW_ETIMEOUT  a thread, a work handler or a function of a trigger of it did not end within KW_CFG_MOD_KILL_WAIT_MS, for
 *                example because the thread holds a mutex. The module is STUCK: call again later
 * Thread context. */
int kw_mod_unload(const char *name);

/* The same for the module whose block starts at `base` (kw_mod_base()), which the caller has pinned once with
 * kw_mod_ref(base, 1), so that the block cannot be released and used again meanwhile. This call gives the pin back, whatever
 * the result. For the recovery after a crash (kw/recovery.h).
 * A program is ended although somebody waits for it: its threads are ended, and kw_mod_wait() stores KW_MOD_KILLED. Results
 * of kw_mod_unload(); KW_EBUSY also if another pin was not given back within KW_CFG_MOD_KILL_WAIT_MS. Thread context. */
int kw_mod_unload_base(const void *base);

/* Wait until the program `name` has ended, and release it.
 *   code      receives its exit code; may be NULL
 *   timeout   ticks, KW_NO_WAIT or KW_FOREVER
 * KW_OK; KW_EINVAL: no such program, or the caller is a thread of it; KW_ETIMEOUT; KW_EAGAIN: it still runs (KW_NO_WAIT).
 * If the call that loads it has not returned yet, kw_mod_reap() releases it later.
 * Several threads may wait, and all get the code. While somebody waits the program is pinned: a waiting thread must not be
 * killed. Thread context. */
int kw_mod_wait(const char *name, int *code, uint32_t timeout);

/* Copy the state of the loaded modules, newest first, at most `max`. Returns the number of entries written to `buf`. Any
 * context; interrupts are masked meanwhile. */
uint32_t kw_mod_list(kw_mod_status_t *buf, uint32_t max);

/* Release detached programs that have ended, and try once more to release every STUCK block. A block in which the calling
 * thread lives is left alone. kw_mod_load(), kw_fs_load_module() and the shell command insmod call it first, and the shell
 * before each prompt. Thread context; it may wait KW_CFG_MOD_KILL_WAIT_MS per program. */
void kw_mod_reap(void);

/* Pin (delta 1) or unpin (delta -1) the module whose memory contains `addr`. A pinned module is neither unloaded nor
 * released: for code of the firmware that uses an object or a function of a module without being registered with anybody.
 * KW_OK; KW_EINVAL: `addr` is not in the memory of a module, there is no pin to remove, or another delta; KW_EBUSY: the module is starting
 * or going, or has 65535 pins. Any context. */
int kw_mod_ref(const void *addr, int delta);

/* Address of the block of the module whose memory contains `addr`, or NULL. It identifies a module: the purge functions get
 * the same address as `lo`. It is a multiple of 8, and the answer is the same from before init() until the block is freed,
 * whatever the state of the module. Any context. */
const void *kw_mod_base(const void *addr);

/* The block of the module that the thread belongs to: its object or its stack lies in the memory of the module, the blocks of
 * kw_malloc() included. NULL: a thread of the firmware. The entry function does not tell: the main thread of a program starts
 * in the loader. Any context. */
const void *kw_mod_thread_base(const kw_thread_t *t);

/* End the calling thread. In the main thread of a program, `code` becomes the exit code of the program, which ends with this
 * thread; in any other thread, only that thread ends and `code` is not looked at. Modules call it by the name kw_app_exit()
 * (kw/app.h). Does not return. Thread context. */
void kw_mod_exit(int code);

/* Bytes that are free for modules; one block may get less. Any context. */
uint32_t kw_mod_free_bytes(void);
#if KW_CFG_MEM_STATS
/* The heap made of the memory that kw_mod_init() was given, for kw_heap_marks(). NULL before that call, and when modules live
 * in the system heap. For the firmware only: nobody else may allocate there. Any context. */
kw_heap_t *kw_mod_arena(void);
#endif

/* ---- modules in files (KW_CFG_FS) ------------------------------------------------------------------ */
struct kw_fs;
/* Called for a file that could not be loaded.
 *   ctx     from the caller of kw_fs_load_modules()
 *   path    of the file, only valid during the call
 *   error   KW_E... value of the file system or of the loader
 *   key     the missing import if error is KW_ENOSYM, else 0 */
typedef void (*kw_mod_report_fn)(void *ctx, const char *path, int error, uint32_t key);

/* Load the module file `path`, as the calls above do. kw_mod_reap() runs before the file is opened.
 *   flags, argc, argv   see kw_mod_load_end()
 *   key                 receives the missing import for KW_ENOSYM, else 0; may be NULL
 * KW_OK, or the error of the file system or of the loader. Thread context; the file object is on the caller's stack
 * (KW_CFG_FS_CACHE and about 250 bytes). */
int kw_fs_load_module(struct kw_fs *fs, const char *path, uint32_t flags, int argc, char *const argv[], uint32_t *key);

/* Load every *.kwm of the directory `dir`, for example at start-up; programs are started detached, without arguments. A
 * file that is refused does not stop the others.
 *   report, ctx   report(ctx, ...) is called for each refused file; report may be NULL
 * Nothing is loaded, and the result is 0, when the request for this start says KW_BOOT_REQ_NO_MODULES (kw/boot.h) or
 * kw_recovery_level() is not KW_RECOVERY_NORMAL (kw/recovery.h): a loaded module may be why the system does not stay up.
 * Returns the number of refused files, or a negative KW_E... value if the directory cannot be read. Thread context; about 200
 * bytes and 2 * KW_CFG_FS_NAME_MAX of stack more than kw_fs_load_module(). */
int kw_fs_load_modules(struct kw_fs *fs, const char *dir, kw_mod_report_fn report, void *ctx);

/* ---- shell commands (KW_CFG_SHELL) ----------------------------------------------------------------- */
/* Add the shell commands insmod, rmmod and lsmod and, with a file system, load and run.
 *   fs   where `load` and `run` find their files, or NULL
 * It may be called again, for example when the file system has been mounted: only the missing commands are added. KW_OK, or
 * KW_EEXIST: the name of a command is taken; those before it are there. Thread or boot context, one caller at a time. */
int kw_mod_shell_init(struct kw_fs *fs);

#ifdef __cplusplus
}
#endif
#endif /* KW_MODULE_H */

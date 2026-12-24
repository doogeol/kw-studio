/* kw-rtos loadable modules.
 *
 * A module is a small relocatable binary (.kwm), not an ELF: a 32-byte
 * header, the code+data image, and a table of 16-bit relocation entries.
 * It is built against ONE kernel image and calls kernel functions at their
 * fixed addresses, so it carries no symbol names. The kernel build ID in the
 * header must match the running kernel or the module is refused.
 * The module itself can be loaded at any RAM address.
 *
 *   KW_MOD_DRIVER  resident module: init() at load (insmod), exit() at
 *                  unload (rmmod); stays loaded in between.
 *   KW_MOD_APP     application: main() runs in its own thread; the module
 *                  is released after main() returns.
 *
 * Build modules with scripts/kwmod_v1.py (see README). */
#ifndef KW_MODULE_H
#define KW_MODULE_H

#include "kw/kw.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KW_MOD_MAGIC   0x314D574Bu      /* "KWM1" */
#define KW_MOD_NAME_LEN 16

enum { KW_MOD_DRIVER = 1, KW_MOD_APP = 2 };
enum { KW_MOD_STATE_LIVE = 1, KW_MOD_STATE_EXITED };

/* File header (little endian). */
typedef struct kw_mod_header {
    uint32_t magic;
    uint32_t build_id;      /* kernel image this module was linked against */
    uint32_t image_size;    /* bytes of code+data that follow the header */
    uint32_t bss_size;      /* zero-filled bytes after the image in memory */
    uint32_t reloc_count;   /* 16-bit entries after the image */
    uint32_t info_off;      /* offset of kw_mod_info_t inside the image */
    uint32_t total_size;    /* whole file */
    uint32_t crc32;         /* of the whole file, with this field as 0 */
} kw_mod_header_t;

/* Function pointers are 32-bit words in the file format. */
#if UINTPTR_MAX == 0xFFFFFFFFu
#define KW_MOD_FN(ret, name, args) ret (*name) args
#else
#define KW_MOD_FN(ret, name, args) uint32_t name
#endif

/* Module description, placed inside the module image by KW_MODULE/KW_APP. */
typedef struct kw_mod_info {
    char name[KW_MOD_NAME_LEN];
    uint32_t version;
    uint16_t type;          /* KW_MOD_DRIVER / KW_MOD_APP */
    uint16_t prio;          /* app thread priority */
    uint32_t stack_size;    /* app thread stack, bytes */
    KW_MOD_FN(int, init, (void));       /* driver: 0 = ok, else load fails */
    KW_MOD_FN(void, exit, (void));      /* driver: may be NULL (cannot unload) */
    KW_MOD_FN(int, main, (void *arg));  /* app */
} kw_mod_info_t;

/* ---- for module source files ------------------------------------------- */
#define KW_MODULE(name_, version_, init_, exit_) \
    const kw_mod_info_t kwm_info \
    __attribute__((used, section(".kwm.info"))) = { \
        name_, version_, KW_MOD_DRIVER, 0, 0, init_, exit_, 0 }

/* prio_: priority of the thread that runs main_, a constant below KW_CFG_PRIO_LEVELS of the firmware. */
#define KW_APP(name_, version_, main_, stack_size_, prio_) \
    _Static_assert((prio_) >= 0 && (prio_) < KW_CFG_PRIO_LEVELS, "KW_APP: the firmware has no such priority"); \
    const kw_mod_info_t kwm_info \
    __attribute__((used, section(".kwm.info"))) = { \
        name_, version_, KW_MOD_APP, prio_, stack_size_, 0, 0, main_ }

/* ---- kernel side ------------------------------------------------------- */
typedef struct kw_mod_status {
    char name[KW_MOD_NAME_LEN];
    uint32_t version;
    uint8_t type, state;
    uint32_t refs;
    void *base;             /* load address */
    uint32_t size;          /* bytes of RAM used by code+data+bss */
    int exit_code;          /* app: return value of main() once exited */
} kw_mod_status_t;

/* Give the loader its RAM (modules, app stacks and bookkeeping live here)
 * and the build ID of the running kernel. */
int kw_mod_init(void *mem, uint32_t size, uint32_t build_id);

/* insmod / run: load a complete .kwm image held in memory. `arg` is passed
 * to an app's main(). Thread context. Errors: KW_ENOEXEC (not a module or
 * corrupt), KW_EVERSION (built for another kernel image), KW_ENOMEM,
 * KW_EEXIST (name already loaded), or the non-zero value init() returned. */
int kw_mod_load(const void *file, uint32_t size, void *arg);

/* Streaming load, for images arriving in pieces (UART, radio, flash): the
 * file is never stored; bytes go straight to their final place. */
typedef struct kw_mod_loader {
    kw_mod_header_t hdr;
    uint32_t got;           /* file bytes consumed so far */
    uint32_t crc;
    uint8_t *base;
    uint8_t half;           /* pending low byte of a split reloc entry */
    int error;
} kw_mod_loader_t;
void kw_mod_load_begin(kw_mod_loader_t *ld);
int kw_mod_load_write(kw_mod_loader_t *ld, const void *data, uint32_t len);
/* Finish (start the module) or, with commit == 0, abandon the load. */
int kw_mod_load_end(kw_mod_loader_t *ld, int commit, void *arg);

/* rmmod: drivers get exit() called; a running app is aborted. KW_EBUSY if
 * the module is referenced or has no exit(). */
int kw_mod_unload(const char *name);
/* lsmod: snapshot of loaded modules; returns the number written. */
uint32_t kw_mod_list(kw_mod_status_t *buf, uint32_t max);
/* Pin a module so it cannot be unloaded while something uses it. */
int kw_mod_get(const char *name);
int kw_mod_put(const char *name);
/* Free apps whose main() has returned (also done by load/unload/list). */
void kw_mod_reap(void);
uint32_t kw_mod_free_bytes(void);

#ifdef __cplusplus
}
#endif
#endif /* KW_MODULE_H */

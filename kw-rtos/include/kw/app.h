/* kw-rtos: an application.
 *
 * One source, two ways to build it, no #if:
 *   - listed in SOURCES of kw_add_image(): part of the firmware, started by kw_apps_start();
 *   - SOURCES of kw_add_module(): a program file (.kwm) that the loader starts.
 *
 * The application calls the kernel (kw/kw.h), the classes of devices (kw/drivers/<class>.h), the file system (kw/kw_fs.h) and
 * the print functions (kw/fmt.h) directly. A result code is the return value; kw_err_text() has its text.
 *
 * It gives back what it took before it ends: device references, open files, timers, threads. For a loaded program the unload
 * does that again as a net under a kill or a fault; behind an application of the firmware nobody cleans up. A program that
 * may be killed at any moment locks with a kw_sem_t: a kw_mutex_t that a killed thread holds keeps the program loaded.
 *
 * samples/native/hello.c is a complete one. */
#ifndef KW_APP_H
#define KW_APP_H

#include <stdint.h>
#include <kw/device.h>
#include <kw/fmt.h>
#include <kw/kw.h>
#include <kw/kw_err.h>
#ifdef KW_MODULE_BUILD
#include <kw/kw_module.h>           /* KW_APP() of a program file: the record that the packer reads */
#else
#include <kw/kw_atomic.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* KW_APP("name", version, main, stack_size, prio); at file scope, once per source file: the application of this file.
 *   name         1 to 15 characters; it is argv[0]
 *   version      0 to 65535, shown by the loader
 *   main         int main(int argc, char **argv), under any name; may be static. argv[argc] is NULL. What it returns is the
 *                exit code
 *   stack_size   bytes for its thread: a multiple of 16, 256 to 65520. On a Cortex-M3 a thread that does nothing but
 *                call kw_printf() uses 320 of them, the saved registers included: 512 is a small stack for one that prints
 *   prio         a constant from 0, the highest, to KW_CFG_PRIO_LEVELS - 1
 * In a firmware: a thread object, the stack and a constant record of 24 bytes; argc is 1. In a program file: what the loader
 * needs to make them, and the arguments come from kw_mod_load() or the shell. */
#ifndef KW_MODULE_BUILD
#define KW_APP(name_, version_, main_, stack_size_, prio_) \
    _Static_assert(sizeof(name_) > 1 && sizeof(name_) <= 16, "KW_APP: a name has 1 to 15 characters"); \
    _Static_assert((version_) >= 0 && (version_) <= 65535, "KW_APP: a version is 0 to 65535"); \
    _Static_assert((prio_) >= 0 && (prio_) < KW_CFG_PRIO_LEVELS, "KW_APP: the firmware has no such priority"); \
    _Static_assert((stack_size_) >= 256 && (stack_size_) <= 65520 && (stack_size_) % 16 == 0, \
                   "KW_APP: a stack has 256 to 65520 bytes, a multiple of 16"); \
    static kw_thread_t kw_app_thread_; \
    static kw_atomic_t kw_app_result_; \
    static uint32_t kw_app_stack_[(stack_size_) / 4] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN))); \
    static const struct kw_app kw_app_ __attribute__((used, section(KW_APP_SECTION))) = { \
        name_, main_, &kw_app_thread_, kw_app_stack_, &kw_app_result_, stack_size_, prio_ }

/* What KW_APP() of a firmware makes; arch/common/image.ld.in puts the records of an image behind each other. For
 * kernel/kw_app.c only. */
struct kw_app {
    const char *name;
    int (*main)(int argc, char **argv);
    kw_thread_t *thread;
    uint32_t *stack;
    kw_atomic_t *result;            /* exit code ^ KW_APP_RUNNING: 0 until the application has ended */
    uint16_t stack_size;            /* bytes */
    uint8_t prio;
};
#if defined(__APPLE__)              /* host tests: the linker of the host finds the ends of a section with such a name */
#define KW_APP_SECTION "__DATA,kw_apps"
#elif KW_CFG_SIM_BUS
#define KW_APP_SECTION "kw_apps"
#else
#define KW_APP_SECTION ".kw_apps"
#endif

/* Starts every KW_APP() of the image, each in a thread of its own that may run on any core, in the order of the link. Returns
 * how many, or the first error of kw_thread_create(); the applications before that one run. Called once, from the first
 * thread, when kw_dev_init(1) is done. An image that does not call it does not contain it. */
int kw_apps_start(void);

/* Exit code of the application `name` of the firmware; KW_APP_RUNNING until it has ended, also before it was started, and
 * for ever if a fault or kw_thread_abort() has ended its thread; KW_ENOENT: the image has no such application. Any context. For a program file: kw_mod_wait(). */
int32_t kw_app_result(const char *name);
#define KW_APP_RUNNING INT32_MAX    /* no exit code */
#endif

/* Ends the calling thread. In the main thread of an application it is `return code` from any depth of calls; in another
 * thread of it, only that thread ends and `code` is not looked at. The caller holds no mutex. Does not return. Thread. */
void kw_app_exit(int code) __attribute__((noreturn));

#ifdef __cplusplus
}
#endif
#endif /* KW_APP_H */

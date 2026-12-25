/* kw-rtos log: messages of a running firmware, stored in a ring and output later by the system work queue.
 *
 *     KW_LOG_WRN("uart%u: %u bytes lost", index, count);
 *
 * KW_LOG_ERR(), KW_LOG_WRN(), KW_LOG_INF(), KW_LOG_DBG(): record a message. The first argument is a string literal in the form
 * of printf WITHOUT a line feed. 0 to 7 arguments follow, each an integer or a pointer of at most 32 bits; a wider one is a
 * compile error. The conversions are %d %i %u %x %X %c %p %s %%, with NO length modifier: an argument of type long or
 * unsigned long, which int32_t and uint32_t are on some compilers, is checked as int or unsigned, so one spelling compiles
 * for target and host. %s is only for a string that lives as long as the image: the chip stores the pointer. The compiler
 * checks the arguments against the format.
 *
 * A call above the limit of the file compiles to nothing. Any other costs a function call and 8 + 4 x arguments bytes of the
 * ring. The limit is the smaller of KW_CFG_LOG_LEVEL and KW_LOG_LEVEL, which a source may define before this include. In a
 * module the limit is KW_LOG_LEVEL alone, default 0, and the texts are loaded with the module.
 *
 * Context: any, on any core, also with interrupts masked or a spinlock held; it takes the log's own spinlock only, never the
 * kernel lock, and never blocks. NOT in a fault handler, in a handler more urgent than KW_CFG_KERNEL_IRQ_PRIO, in kernel/ or
 * in arch/. With KW_CFG_LOG_SYNC the call also outputs, where kw_drv_can_block() is 1. */
#ifndef KW_LOG_H
#define KW_LOG_H

#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KW_LOG_ERR_LEVEL 1u         /* something failed */
#define KW_LOG_WRN_LEVEL 2u         /* unexpected, handled */
#define KW_LOG_INF_LEVEL 3u         /* state changes worth a line */
#define KW_LOG_DBG_LEVEL 4u         /* for the developer */

/* Address of the string section that is not loaded: a format word in [base, base + 1 MiB) is a dictionary number. */
#define KW_LOG_DICT_BASE ((uintptr_t)KW_CFG_LOG_DICT_BASE)
/* Formats that are numbers. */
#define KW_LOG_FMT_GONE  1u         /* the string no longer exists: its module was unloaded, also before a warm reset */
#define KW_LOG_FMT_BOOT  2u         /* start marker; arguments: kw_build_word(), reset reason */

/* The limit of this file. */
#ifdef KW_MODULE_BUILD
#ifndef KW_LOG_LEVEL
#define KW_LOG_LEVEL 0
#endif
#define KW_LOG_LIMIT ((unsigned)(KW_LOG_LEVEL))
#elif defined(KW_LOG_LEVEL)
#define KW_LOG_LIMIT ((unsigned)((KW_LOG_LEVEL) < KW_CFG_LOG_LEVEL ? (KW_LOG_LEVEL) : KW_CFG_LOG_LEVEL))
#else
#define KW_LOG_LIMIT ((unsigned)KW_CFG_LOG_LEVEL)
#endif

/* Where the texts go: into the section that is not loaded, or beside the other constants. The object format of a host may
 * have no such section names. */
#if KW_CFG_LOG_TEXT || defined(KW_MODULE_BUILD) || KW_CFG_SIM_BUS
#define KW_LOG_STR_ATTR
#else
#define KW_LOG_STR_ATTR __attribute__((section(".kw_logstr")))
#endif

#if KW_CFG_LOG_LEVEL > 0 || defined(KW_MODULE_BUILD)
#define KW_LOG_ERR(...) KW_LOG_CALL(KW_LOG_ERR_LEVEL, __VA_ARGS__)  /* record an error; see the head of this file */
#define KW_LOG_WRN(...) KW_LOG_CALL(KW_LOG_WRN_LEVEL, __VA_ARGS__)  /* ... a warning */
#define KW_LOG_INF(...) KW_LOG_CALL(KW_LOG_INF_LEVEL, __VA_ARGS__)  /* ... information */
#define KW_LOG_DBG(...) KW_LOG_CALL(KW_LOG_DBG_LEVEL, __VA_ARGS__)  /* ... something for the developer */
#else
/* No code, no text; the arguments are still checked and count as used. */
#define KW_LOG_ERR(...) KW_LOG_NONE(__VA_ARGS__)
#define KW_LOG_WRN(...) KW_LOG_NONE(__VA_ARGS__)
#define KW_LOG_INF(...) KW_LOG_NONE(__VA_ARGS__)
#define KW_LOG_DBG(...) KW_LOG_NONE(__VA_ARGS__)
#endif

/* ---- private to the macros above ------------------------------------------------------------------ */
/* N: number of arguments. W: an argument as it is stored; one that is wider than a word is an array of negative size. A: an
 * argument as the format check sees it. K<n>, C<n>: all of them, checked or stored. */
#define KW_LOG_N_(a1, a2, a3, a4, a5, a6, a7, n, ...) n
#define KW_LOG_N(...)   KW_LOG_N_(__VA_ARGS__ __VA_OPT__(,) 7, 6, 5, 4, 3, 2, 1, 0)
#define KW_LOG_W(x)     ((uintptr_t)(x) + 0u * sizeof(char[sizeof(0 ? (x) : (x)) <= sizeof(uintptr_t) ? 1 : -1]))
#define KW_LOG_A(x)     _Generic((x), long: (int)(uintptr_t)(x), unsigned long: (unsigned)(uintptr_t)(x), default: (x))
#define KW_LOG_K0()
#define KW_LOG_K1(a) , KW_LOG_A(a)
#define KW_LOG_K2(a, b) , KW_LOG_A(a), KW_LOG_A(b)
#define KW_LOG_K3(a, b, c) , KW_LOG_A(a), KW_LOG_A(b), KW_LOG_A(c)
#define KW_LOG_K4(a, b, c, d) , KW_LOG_A(a), KW_LOG_A(b), KW_LOG_A(c), KW_LOG_A(d)
#define KW_LOG_K5(a, b, c, d, e) , KW_LOG_A(a), KW_LOG_A(b), KW_LOG_A(c), KW_LOG_A(d), KW_LOG_A(e)
#define KW_LOG_K6(a, b, c, d, e, f) , KW_LOG_A(a), KW_LOG_A(b), KW_LOG_A(c), KW_LOG_A(d), KW_LOG_A(e), KW_LOG_A(f)
#define KW_LOG_K7(a, b, c, d, e, f, g) , KW_LOG_A(a), KW_LOG_A(b), KW_LOG_A(c), KW_LOG_A(d), KW_LOG_A(e), KW_LOG_A(f), KW_LOG_A(g)
#define KW_LOG_C0()
#define KW_LOG_C1(a) , KW_LOG_W(a)
#define KW_LOG_C2(a, b) , KW_LOG_W(a), KW_LOG_W(b)
#define KW_LOG_C3(a, b, c) , KW_LOG_W(a), KW_LOG_W(b), KW_LOG_W(c)
#define KW_LOG_C4(a, b, c, d) , KW_LOG_W(a), KW_LOG_W(b), KW_LOG_W(c), KW_LOG_W(d)
#define KW_LOG_C5(a, b, c, d, e) , KW_LOG_W(a), KW_LOG_W(b), KW_LOG_W(c), KW_LOG_W(d), KW_LOG_W(e)
#define KW_LOG_C6(a, b, c, d, e, f) , KW_LOG_W(a), KW_LOG_W(b), KW_LOG_W(c), KW_LOG_W(d), KW_LOG_W(e), KW_LOG_W(f)
#define KW_LOG_C7(a, b, c, d, e, f, g) , KW_LOG_W(a), KW_LOG_W(b), KW_LOG_W(c), KW_LOG_W(d), KW_LOG_W(e), KW_LOG_W(f), KW_LOG_W(g)
#define KW_LOG_CAT_(a, b) a##b
#define KW_LOG_CAT(a, b)  KW_LOG_CAT_(a, b)
#define KW_LOG_CALL(level, fmt, ...) do { \
    if ((level) <= KW_LOG_LIMIT) { \
        static const char kw_log_fmt_[] KW_LOG_STR_ATTR = fmt; \
        if (0) { kw_log_check(fmt KW_LOG_CAT(KW_LOG_K, KW_LOG_N(__VA_ARGS__))(__VA_ARGS__)); } \
        kw_log_write(kw_log_fmt_, ((level) << 4) | KW_LOG_N(__VA_ARGS__) \
                     KW_LOG_CAT(KW_LOG_C, KW_LOG_N(__VA_ARGS__))(__VA_ARGS__)); \
    } } while (0)
#define KW_LOG_NONE(fmt, ...) do { \
    if (0) { kw_log_check(fmt KW_LOG_CAT(KW_LOG_K, KW_LOG_N(__VA_ARGS__))(__VA_ARGS__)); } } while (0)
static inline void kw_log_check(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static inline void kw_log_check(const char *fmt, ...) { (void)fmt; }

/* ---- functions ------------------------------------------------------------------------------------- */
#if KW_CFG_LOG_LEVEL > 0 || defined(KW_MODULE_BUILD)
/* The one entry behind the macros; use those. fmt: the text or its number. meta: level << 4 | number of arguments, which
 * follow as uintptr_t. The record is dropped when its level is above the run-time level. Contexts as the macros. */
void kw_log_write(const char *fmt, uint32_t meta, ...);
#endif

#if KW_CFG_LOG_LEVEL > 0
/* Run-time level, 0 to KW_CFG_LOG_LEVEL: records above it are dropped. 0 until kw_diag_init() has run. A plain byte that
 * anybody may write. Any context. */
extern uint8_t kw_log_level;
/* Outputs the records that were not output yet, in this context. Returns the number of records; 0 also when another context
 * is doing it or kw_log_can_output() is 0, and then the records stay for later. The system work queue calls it after
 * kw_log_kick(), and what is stored during the output is left to its next run; without KW_CFG_WORKQ the application calls
 * it, and it goes on until nothing waits. Blocks as kw_log_output() does. Thread, or boot once the console is ready. */
uint32_t kw_log_flush(void);
/* For the kernel only, in the tick handler of every core and where a core is about to sleep: if records wait, output is
 * possible and no flush is on its way, it hands the flush to the system work queue. No lock of the caller held. Does nothing
 * without KW_CFG_WORKQ. Tick handler or idle thread. */
void kw_log_kick(void);
/* Gives every record that is in the ring at the time of the call, oldest first, as a `$KH` line to out(ctx, line, bytes): the
 * history, with KW_CFG_LOG_KEEP also that of the run before a warm reset. Consumes nothing; a record that is overwritten
 * meanwhile is left out. Returns the number of lines. Of two threads that do it at once one waits while the other reads a
 * record. Thread; may sleep. */
uint32_t kw_log_dump(void (*out)(void *ctx, const char *line, uint32_t len), void *ctx);
/* Weak: where lines go. Default: kw_serial_write_atomic() on the console, nothing without one. Called by kw_log_flush()
 * alone, in its context, one whole line of `len` bytes per call; it may block. */
void kw_log_output(const char *line, uint32_t len);
/* Weak: 1 when kw_log_output() can work now, else 0. Default: the console device is ready, 0 without a console; so firmware
 * without one that brings its own kw_log_output() brings this function, too. Called by kw_log_flush() and kw_log_kick(): any
 * context; it must not block and must not take a lock. */
int kw_log_can_output(void);
/* For the kernel only: `thread`, a kw_thread_t, has ended and is off its core. If that was in the middle of kw_log_flush() or
 * kw_log_dump(), others can output again. The kernel lock may be held. Any context. */
void kw_log_thread_gone(const void *thread);
#if KW_CFG_MODULES
/* For the module loader, the last call before the memory [lo, hi) of a module is freed: formats that lie there become
 * KW_LOG_FMT_GONE. It returns when a flush that took a record before has put its line out and a dump that did has read the
 * text: nobody reads the range from then on. The threads of the module have ended. Thread; may sleep. */
void kw_log_purge_range(uintptr_t lo, uintptr_t hi);
#endif
#else
static inline uint32_t kw_log_flush(void) { return 0u; }
static inline void kw_log_kick(void) { }
static inline uint32_t kw_log_dump(void (*out)(void *ctx, const char *line, uint32_t len), void *ctx)
{
    (void)out;
    (void)ctx;
    return 0u;
}
static inline void kw_log_purge_range(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_LOG_H */

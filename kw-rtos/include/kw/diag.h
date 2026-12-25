/* kw-rtos: the one call that starts log, crash record, recovery and their shell commands. */
#ifndef KW_DIAG_H
#define KW_DIAG_H

#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

#if KW_CFG_LOG_LEVEL > 0 || KW_CFG_CRASH_RECORD || KW_CFG_DIAG_SHELL || KW_CFG_XFER
/* Once, in main(), after kw_kernel_init() and before kw_dev_init(0): brings the count of abnormal starts up to date and fixes
 * the recovery level, prepares the ring of the log with a start marker, sets the run-time level of the log to
 * KW_CFG_LOG_LEVEL and registers the shell commands. Returns kw_recovery_level(), 0 without KW_CFG_RECOVERY. Messages from
 * here on are stored; they are output once the kernel runs, the console is ready and kw_sys_workq_start() has been called,
 * before or after this. Without any of the options it is empty. Boot, core 0. */
uint32_t kw_diag_init(void);
#else
static inline uint32_t kw_diag_init(void) { return 0u; }
#endif

/* ---- memory in the command status (KW_CFG_MEM_STATS) ---- */
/* Kinds of a line $KS,mem: a heap, a message queue, the memory of loadable modules. */
#define KW_DIAG_MEM_HEAP    1u
#define KW_DIAG_MEM_QUEUE   2u
#define KW_DIAG_MEM_MODULES 3u
struct kw_heap;
struct kw_msgq;
/* Says that a heap or a queue is of interest. Static storage of the caller, one for each object; the fields are private. */
struct kw_diag_mark {
    struct kw_diag_mark *next;
    uint32_t kind;
    void *object;
};
#if KW_CFG_MEM_STATS && KW_CFG_DIAG_SHELL
/* The command status shows the object from now on: its size, what is free (heap) or used (queue) now, and the least or the most
 * so far. The system heap and the memory given to kw_mod_init() are shown without a call. For objects of the firmware that
 * stay for ever: there is no way back, so a module must not call it. mark: not in use for another object; a second call with
 * the same mark does nothing. The object may be initialised later if its storage is zero until then. Thread or boot. */
void kw_diag_watch_heap(struct kw_diag_mark *mark, struct kw_heap *heap);
void kw_diag_watch_queue(struct kw_diag_mark *mark, struct kw_msgq *queue);
#else
static inline void kw_diag_watch_heap(struct kw_diag_mark *mark, struct kw_heap *heap) { (void)mark; (void)heap; }
static inline void kw_diag_watch_queue(struct kw_diag_mark *mark, struct kw_msgq *queue) { (void)mark; (void)queue; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_DIAG_H */

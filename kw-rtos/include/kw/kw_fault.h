/* kw-rtos CPU fault reporting.
 *
 * The port's fault handlers (HardFault, MemManage, BusFault, UsageFault on
 * Cortex-M) collect a kw_fault_info_t and pass it to kw_fault_handle().
 * The application decides what happens next by overriding kw_fault_hook();
 * by default the system halts. */
#ifndef KW_FAULT_H
#define KW_FAULT_H

#include "kw/kw.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { KW_FAULT_HARD = 3, KW_FAULT_MEM = 4, KW_FAULT_BUS = 5, KW_FAULT_USAGE = 6 };
enum {
    KW_FAULT_HALT = 0,          /* stop this core (default) */
    KW_FAULT_KILL_THREAD        /* terminate the faulting thread, keep running */
};

typedef struct kw_fault_info {
    uint32_t r0, r1, r2, r3, r12, lr, pc, xpsr;     /* at the fault, if frame_valid */
    uint32_t sp;                /* stack pointer before the exception */
    uint32_t cfsr, hfsr, mmfar, bfar;               /* fault status registers */
    uint32_t exc_return;
    kw_thread_t *thread;        /* thread that was running, NULL in early boot */
    uint8_t vector;             /* KW_FAULT_HARD ... */
    uint8_t core;
    uint8_t frame_valid;        /* 0: the registers could not be saved */
    uint8_t from_thread;        /* 1: thread code, 0: an interrupt handler */
    uint8_t stack_overflow;     /* the thread ran out of stack */
    uint8_t recoverable;        /* killing the thread is possible */
} kw_fault_info_t;

/* Decide what to do. Weak: override it to log, save to flash, reset...
 * KW_FAULT_KILL_THREAD is honoured only if info->recoverable. Mutexes the
 * thread holds stay locked. Runs in the fault handler: no blocking calls. */
int kw_fault_hook(const kw_fault_info_t *info);

/* Short description of the cause, e.g. "data access violation". */
const char *kw_fault_reason(const kw_fault_info_t *info);
/* Human-readable dump through a character output function. */
void kw_fault_print(const kw_fault_info_t *info, void (*putc)(void *ctx, char c),
                    void *ctx);

/* Most recent fault and the number of faults since boot. */
extern kw_fault_info_t kw_last_fault;
extern uint32_t kw_fault_count;

/* For ports: finish the record (stack overflow, recoverability), store it
 * and return the action to take. */
int kw_fault_handle(kw_fault_info_t *info, int in_critical_section);

#ifdef __cplusplus
}
#endif
#endif /* KW_FAULT_H */

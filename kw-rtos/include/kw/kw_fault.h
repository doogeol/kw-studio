/* kw-rtos CPU fault reporting.
 *
 * The architecture's fault handlers (HardFault, MemManage, BusFault, UsageFault on
 * Cortex-M) collect a kw_fault_info_t and pass it to kw_fault_handle().
 * The application decides what happens next by overriding kw_fault_hook();
 * by default the system halts. */
#ifndef KW_FAULT_H
#define KW_FAULT_H

#include <kw/kw.h>

#ifdef __cplusplus
extern "C" {
#endif

/* kw_fault_info_t.vector on Arm: the exception number. ARMv6-M knows KW_FAULT_HARD only. */
enum { KW_FAULT_HARD = 3, KW_FAULT_MEM = 4, KW_FAULT_BUS = 5, KW_FAULT_USAGE = 6 };
/* What kw_fault_hook() asks for. */
enum {
    KW_FAULT_HALT = 0,          /* stop this core (default) */
    KW_FAULT_KILL_THREAD        /* terminate the faulting thread, keep running */
};

/* The record of a fault. The registers belong to the architecture; pc, sp and the members from `thread` on are the same
 * everywhere. */
#if defined(__riscv)
typedef struct kw_fault_info {
    uint32_t ra, a[8], pc;      /* at the fault */
    uint32_t sp;                /* stack pointer before the trap */
    uint32_t mcause, mtval, mstatus;
    kw_thread_t *thread;        /* thread that was running, NULL in early boot */
    uint8_t vector;             /* low 8 bits of mcause */
    uint8_t core;
    uint8_t frame_valid;        /* always 1: the trap entry does not check sp */
    uint8_t from_thread;        /* 1: thread code, 0: an interrupt handler */
    uint8_t stack_overflow;     /* the thread ran out of stack */
    uint8_t recoverable;        /* killing the thread is possible */
    char name[KW_THREAD_NAME_LEN];  /* copy of the thread's name: `thread` may be gone later */
} kw_fault_info_t;
#else   /* Arm and the simulation */
typedef struct kw_fault_info {
    uint32_t r0, r1, r2, r3, r12, lr, pc, xpsr;     /* at the fault, if frame_valid */
    uint32_t sp;                /* stack pointer before the exception; of a thread whose registers did not fit when it
                                 * was switched away, the one that the switch needed */
    uint32_t cfsr, hfsr, mmfar, bfar;               /* fault status registers; 0 on ARMv6-M, which has none */
    uint32_t exc_return;
    kw_thread_t *thread;        /* thread that was running, NULL in early boot */
    uint8_t vector;             /* KW_FAULT_HARD ... */
    uint8_t core;
    uint8_t frame_valid;        /* 0: the registers could not be saved */
    uint8_t from_thread;        /* 1: thread code, 0: an interrupt handler */
    uint8_t stack_overflow;     /* the thread ran out of stack */
    uint8_t recoverable;        /* killing the thread is possible */
    char name[KW_THREAD_NAME_LEN];  /* copy of the thread's name: `thread` may be gone later */
} kw_fault_info_t;
#endif

/* Decide what to do. Weak: override it to log, save to flash, reset...
 * KW_FAULT_KILL_THREAD is honoured only if info->recoverable. Mutexes the
 * thread holds stay locked, except the line lock of the print functions
 * (kw_fault_end_thread()). Runs in the fault handler: no blocking calls. */
int kw_fault_hook(const kw_fault_info_t *info);
/* Called for a thread that is removed after a fault, behind kw_fault_hook(). Weak and empty; the serial class has one that
 * gives the line lock back (kw/fmt.h): a bad pointer behind "%s" is found while the thread holds it, and without this
 * every other thread that prints would wait for ever. Not for applications. Fault handler. */
void kw_fault_end_thread(kw_thread_t *t);

/* Short description of the cause, e.g. "data access violation"; on ARMv6-M, which does not report causes, "hard fault"
 * or "stack overflow". Any context. */
const char *kw_fault_reason(const kw_fault_info_t *info);
/* Human-readable dump through a character output function: `putc` gets `ctx` and one character. It uses no kernel call,
 * so it may run in kw_fault_hook() if putc may. Any context. */
void kw_fault_print(const kw_fault_info_t *info, void (*putc)(void *ctx, char c),
                    void *ctx);

/* Most recent fault and the number of faults since boot. Written before kw_fault_hook() is called. */
extern kw_fault_info_t kw_last_fault;
extern uint32_t kw_fault_count;

/* For the architecture: finishes the record (stack overflow, recoverability, name), stores it, asks kw_fault_hook() and
 * returns the action to take: KW_FAULT_KILL_THREAD only if the record is recoverable. `in_critical_section`: non-zero if
 * the interrupts were masked at the fault. Fault handler. */
int kw_fault_handle(kw_fault_info_t *info, int in_critical_section);

#ifdef __cplusplus
}
#endif
#endif /* KW_FAULT_H */

/* kw-rtos CPU fault reporting: the policy. See kw/kw_fault.h. Collecting the record, naming the cause and printing it
 * belong to the architecture. */
#include "kw_internal.h"
#include <kw/kw_fault.h>
#if KW_CFG_CRASH_RECORD
#include <kw/crash.h>
#endif

kw_fault_info_t kw_last_fault;
uint32_t kw_fault_count;

__attribute__((weak)) int kw_fault_hook(const kw_fault_info_t *info)
{
    (void)info;
    return KW_FAULT_HALT;
}

__attribute__((weak)) void kw_fault_end_thread(kw_thread_t *t) { (void)t; }

int kw_fault_handle(kw_fault_info_t *f, int in_critical_section)
{
    kw_thread_t *t = f->thread;
    int action;

    /* Out of stack: the stack pointer or the faulting address is at or
     * below the bottom of the thread's stack (within a little margin), or the
     * registers did not fit between the stack pointer and the bottom. */
    f->stack_overflow = 0;
    if (t && t->stack_base && f->from_thread) {
        uint32_t base = (uint32_t)(uintptr_t)t->stack_base;
        uint32_t top = base + t->stack_size;
        uint32_t addr;
        int addr_low = kw_arch_fault_data_addr(f, &addr) && addr >= base - 256u && addr < base + KW_ARCH_STACK_GUARD_END;
        if (f->sp < base + 64u || f->sp > top || addr_low || !f->frame_valid)
            f->stack_overflow = 1;
    }
    /* A thread can be removed only if it was running thread code outside
     * any kernel critical section: otherwise kernel state may be half
     * updated or a lock held. */
    f->recoverable = (uint8_t)(f->from_thread && t && t->stack_base &&
                               !in_critical_section && !kw_smp_calling(t));
    kw_copy_name(f->name, t ? t->name : NULL);
    kw_last_fault = *f;
    kw_fault_count++;
#if KW_CFG_CRASH_RECORD
    kw_crash_capture_fault(f);          /* before the hook, which may not return */
#endif
    action = kw_fault_hook(f);
    if (action != KW_FAULT_KILL_THREAD || !f->recoverable)
        return KW_FAULT_HALT;
    /* An overflow that has run over the magic word is dealt with: kw_sched_swap() must not stop the core for it when
     * it takes the thread out. Written only if it is wrong: a stack guard makes it read-only, and then it is right. */
    if (t->stack_base[0] != KW_STACK_MAGIC)
        t->stack_base[0] = KW_STACK_MAGIC;
    kw_fault_end_thread(t);             /* recoverable: the thread is in no critical section, so the locks may be taken */
    return KW_FAULT_KILL_THREAD;
}

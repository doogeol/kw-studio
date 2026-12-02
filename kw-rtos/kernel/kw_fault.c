/* kw-rtos CPU fault reporting: portable part. See kw/kw_fault.h. */
#include "kw/kw_fault.h"

kw_fault_info_t kw_last_fault;
uint32_t kw_fault_count;

/* ARMv7-M Configurable Fault Status Register bits. */
#define CFSR_IACCVIOL   (1u << 0)
#define CFSR_DACCVIOL   (1u << 1)
#define CFSR_MUNSTKERR  (1u << 3)
#define CFSR_MSTKERR    (1u << 4)
#define CFSR_MMARVALID  (1u << 7)
#define CFSR_IBUSERR    (1u << 8)
#define CFSR_PRECISERR  (1u << 9)
#define CFSR_IMPRECISERR (1u << 10)
#define CFSR_UNSTKERR   (1u << 11)
#define CFSR_STKERR     (1u << 12)
#define CFSR_UNDEFINSTR (1u << 16)
#define CFSR_INVSTATE   (1u << 17)
#define CFSR_INVPC      (1u << 18)
#define CFSR_NOCP       (1u << 19)
#define CFSR_UNALIGNED  (1u << 24)
#define CFSR_DIVBYZERO  (1u << 25)

__attribute__((weak)) int kw_fault_hook(const kw_fault_info_t *info)
{
    (void)info;
    return KW_FAULT_HALT;
}

const char *kw_fault_reason(const kw_fault_info_t *f)
{
    uint32_t c = f->cfsr;

    if (f->stack_overflow)       return "stack overflow";
    if (c & CFSR_IACCVIOL)       return "execution from a protected address";
    if (c & CFSR_DACCVIOL)       return "data access violation";
    if (c & (CFSR_MSTKERR | CFSR_STKERR))     return "fault while saving registers (bad stack pointer)";
    if (c & (CFSR_MUNSTKERR | CFSR_UNSTKERR)) return "fault while restoring registers (corrupt stack)";
    if (c & CFSR_IBUSERR)        return "bus error fetching an instruction";
    if (c & CFSR_PRECISERR)      return "bus error at a data address";
    if (c & CFSR_IMPRECISERR)    return "bus error (address unknown)";
    if (c & CFSR_UNDEFINSTR)     return "undefined instruction";
    if (c & CFSR_INVSTATE)       return "invalid state (jump to a non-Thumb address?)";
    if (c & CFSR_INVPC)          return "invalid exception return";
    if (c & CFSR_NOCP)           return "coprocessor (FPU) not available";
    if (c & CFSR_UNALIGNED)      return "unaligned access";
    if (c & CFSR_DIVBYZERO)      return "division by zero";
    return "unknown";
}

int kw_fault_handle(kw_fault_info_t *f, int in_critical_section)
{
    kw_thread_t *t = f->thread;
    int action;

    /* Out of stack: the stack pointer or the faulting address is at or
     * below the bottom of the thread's stack (within a little margin). */
    f->stack_overflow = 0;
    if (t && t->stack_base && f->from_thread) {
        uint32_t base = (uint32_t)(uintptr_t)t->stack_base;
        uint32_t top = base + t->stack_size;
        int addr_low = (f->cfsr & CFSR_MMARVALID) && f->mmfar >= base - 256u &&
                       f->mmfar < base + 64u;
        if (f->sp < base + 64u || f->sp > top || addr_low)
            f->stack_overflow = 1;
    }
    /* A thread can be removed only if it was running thread code outside
     * any kernel critical section: otherwise kernel state may be half
     * updated or a lock held. */
    f->recoverable = (uint8_t)(f->from_thread && t && t->stack_base &&
                               !in_critical_section);
    kw_last_fault = *f;
    kw_fault_count++;
    action = kw_fault_hook(f);
    return (action == KW_FAULT_KILL_THREAD && f->recoverable)
               ? KW_FAULT_KILL_THREAD : KW_FAULT_HALT;
}

/* ---- printing ---------------------------------------------------------- */
struct out {
    void (*putc)(void *ctx, char c);
    void *ctx;
};

static void puts_(const struct out *o, const char *s)
{
    while (*s)
        o->putc(o->ctx, *s++);
}

static void hex(const struct out *o, const char *label, uint32_t v)
{
    int i;
    puts_(o, label);
    for (i = 28; i >= 0; i -= 4)
        o->putc(o->ctx, "0123456789abcdef"[(v >> i) & 15u]);
}

void kw_fault_print(const kw_fault_info_t *f, void (*putc)(void *ctx, char c),
                    void *ctx)
{
    static const char *const vec[] = { "HardFault", "MemManage", "BusFault",
                                       "UsageFault" };
    struct out o;

    o.putc = putc;
    o.ctx = ctx;
    puts_(&o, "\r\n*** ");
    puts_(&o, (f->vector >= 3 && f->vector <= 6) ? vec[f->vector - 3] : "Fault");
    puts_(&o, ": ");
    puts_(&o, kw_fault_reason(f));
    puts_(&o, "\r\n  thread ");
    puts_(&o, f->thread && f->thread->name ? f->thread->name
              : (f->from_thread ? "?" : "(interrupt handler)"));
    puts_(&o, "  core ");
    putc(ctx, (char)('0' + f->core / 10));
    putc(ctx, (char)('0' + f->core % 10));
    puts_(&o, f->recoverable ? "  (thread can be killed)" : "  (not recoverable)");
    if (f->frame_valid) {
        hex(&o, "\r\n  pc ", f->pc);
        hex(&o, "  lr ", f->lr);
        hex(&o, "  sp ", f->sp);
        hex(&o, "  psr ", f->xpsr);
        hex(&o, "\r\n  r0 ", f->r0);
        hex(&o, "  r1 ", f->r1);
        hex(&o, "  r2 ", f->r2);
        hex(&o, "  r3 ", f->r3);
        hex(&o, "  r12 ", f->r12);
    } else {
        hex(&o, "\r\n  registers not saved; sp ", f->sp);
    }
    hex(&o, "\r\n  cfsr ", f->cfsr);
    hex(&o, "  hfsr ", f->hfsr);
    if (f->cfsr & CFSR_MMARVALID)
        hex(&o, "  address ", f->mmfar);
    else if (f->cfsr & (1u << 15))
        hex(&o, "  address ", f->bfar);
    puts_(&o, "\r\n");
}

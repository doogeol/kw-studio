/* kw-rtos, RV32: collects the fault record, removes a killed thread, names the cause and prints it. See kw/kw_fault.h.
 * Never compiled for the target: a compiler front end has checked it. */
#include "kw_internal.h"
#include <kw/kw_fault.h>

int kw_arch_fault_data_addr(const kw_fault_info_t *f, uint32_t *addr)
{
    if (f->mcause < 4u || f->mcause > 7u || !f->mtval)          /* loads and stores; 0: the hart does not report it */
        return 0;
    *addr = f->mtval;
    return 1;
}

/* No kw_atomic_* before kw_fault_handle() has found the fault recoverable. */
void kw_rv_fault(uint32_t mcause, uint32_t *frame)
{
    struct kw_rv_hart *h = kw_rv_hart();
    kw_fault_info_t f;
    uint32_t i;

    for (i = 0; i < sizeof(f); i++)
        ((volatile uint8_t *)&f)[i] = 0;
    f.ra = frame[KW_RV_F_RA / 4];
    for (i = 0; i < 8; i++)
        f.a[i] = frame[KW_RV_F_A0 / 4 + i];
    f.pc = frame[KW_RV_F_MEPC / 4];
    f.sp = (uint32_t)(uintptr_t)frame + KW_RV_FRAME;
    f.mcause = mcause;
    f.mtval = kw_riscv_csr_read(mtval);
    f.mstatus = frame[KW_RV_F_MSTATUS / 4];
    f.thread = kw_cpu_current(kw_cpu_ptr(h->core));
    f.vector = (uint8_t)mcause;
    f.core = h->core;
    f.frame_valid = 1;
    f.from_thread = h->nest == 1u;                              /* this trap is the only one in flight */

    if (kw_fault_handle(&f, !(f.mstatus & KW_RISCV_MSTATUS_MPIE)) == KW_FAULT_KILL_THREAD) {   /* MPIE 0: it was masked */
        (void)kw_thread_abort(f.thread);                        /* DEAD; pends the switch: the trap exit leaves the */
        return;                                                 /* thread, and nobody loads its frame again */
    }
    kw_fatal_hook(4, f.thread);
    for (;;) { }
}

const char *kw_fault_reason(const kw_fault_info_t *f)
{
    static const char *const text[8] = {
        "instruction address misaligned", "instruction access fault", "illegal instruction", "breakpoint",
        "load address misaligned", "load access fault", "store address misaligned", "store access fault" };

    return f->stack_overflow ? "stack overflow" : f->mcause < 8u ? text[f->mcause] : "unknown trap";
}

/* ---- printing ---------------------------------------------------------------------------------------- */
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

void kw_fault_print(const kw_fault_info_t *f, void (*putc)(void *ctx, char c), void *ctx)
{
    struct out o;

    o.putc = putc;
    o.ctx = ctx;
    puts_(&o, "\r\n*** Fault: ");
    puts_(&o, kw_fault_reason(f));
    puts_(&o, "\r\n  thread ");
    puts_(&o, f->name[0] ? f->name : f->from_thread ? "?" : "(interrupt handler)");
    puts_(&o, "  core ");
    putc(ctx, (char)('0' + f->core / 10));
    putc(ctx, (char)('0' + f->core % 10));
    puts_(&o, f->recoverable ? "  (thread can be killed)" : "  (not recoverable)");
    hex(&o, "\r\n  pc ", f->pc);
    hex(&o, "  ra ", f->ra);
    hex(&o, "  sp ", f->sp);
    hex(&o, "\r\n  a0 ", f->a[0]);
    hex(&o, "  a1 ", f->a[1]);
    hex(&o, "  a2 ", f->a[2]);
    hex(&o, "  a3 ", f->a[3]);
    hex(&o, "\r\n  mcause ", f->mcause);
    hex(&o, "  mtval ", f->mtval);
    hex(&o, "  mstatus ", f->mstatus);
    puts_(&o, "\r\n");
}

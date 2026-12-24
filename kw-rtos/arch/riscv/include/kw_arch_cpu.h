/* kw-rtos port: RV32 machine mode.
 *
 * Not a port yet: only what the portable sources need so that a compiler can parse them for this CPU
 * (state FRONT END ONLY of scripts/kwbuild.py). Step F4 brings the port. */
#ifndef KW_ARCH_CPU_H
#define KW_ARCH_CPU_H

#include <stdint.h>
#include "kw/kw_config.h"

struct kw_thread;
typedef uint32_t kw_key_t;

/* Masks the interrupts of the calling core. Returns the former state for kw_arch_irq_restore(). Any context. */
static inline kw_key_t kw_arch_irq_save(void)
{
    kw_key_t key;

    __asm__ volatile("csrrci %0, mstatus, 8" : "=r"(key) : : "memory");    /* bit 3: MIE */
    return key;
}

/* Unmasks the interrupts again if they were enabled at the kw_arch_irq_save() that returned `key`. */
static inline void kw_arch_irq_restore(kw_key_t key)
{
    __asm__ volatile("csrs mstatus, %0" : : "r"(key & 8u) : "memory");
}

static inline void kw_arch_cpu_relax(void) { __asm__ volatile("nop"); }

uint32_t kw_arch_core_id(void);
int kw_arch_in_isr(void);
void kw_arch_pend_switch(void);
void kw_arch_ipi(uint32_t core);
void kw_arch_idle(void);
void kw_arch_busy_wait(uint32_t usec);
uint32_t kw_arch_cycles_local(void);
uint64_t kw_arch_cycles_to_us(uint64_t cycles);
uint64_t kw_arch_time_us(void);
/* Tickless. */
uint64_t kw_arch_clock_ticks(void);
void kw_arch_alarm_set(uint64_t tick);
void kw_arch_clock_skip(uint32_t ticks);
void *kw_arch_stack_init(struct kw_thread *t, void *stack_top);
void kw_arch_start(struct kw_thread *idle);

#endif /* KW_ARCH_CPU_H */

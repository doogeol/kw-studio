/* kw-rom: what differs between CPU architectures and is C: Cortex-M. */
#ifndef KW_ARCH_H
#define KW_ARCH_H
#include <kw/reg.h>

/* kw_arch_reset(): asks for a reset of the whole system. It may return: the caller waits for the reset. */
#ifdef KW_HOST_TEST
void host_reset(void) __attribute__((noreturn));        /* tests/harness/bus.c: records the request, leaves by longjmp */
#define kw_arch_reset() host_reset()
#else
static inline void kw_arch_reset(void)
{
    __asm volatile ("dsb" : : : "memory");      /* first the failure signal of the board must have reached its device */
    wr32(0xE000ED0Cu, 0x05FA0004u);     /* AIRCR = VECTKEY | SYSRESETREQ */
}
#endif
#endif

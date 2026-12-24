/* kw-bl1, Cortex-M: what the C code needs from the architecture. kw/bl1.h includes this file behind <kw_soc.h>. */
#ifndef KW_ARCH_H
#define KW_ARCH_H
#include <kw/reg.h>

/* kw_arch_reset(): asks for a reset of the whole system; the caller waits for it in an endless loop. The request to the ROM
 * (contract 5.3) was written to RAM just before: a CPU with a store buffer has to empty it first, hence the barrier. A chip
 * where AIRCR does not reset the whole system names soc_reset() in its kw_soc.h. */
#if defined KW_HOST_TEST
void host_reset(void) __attribute__((noreturn));        /* records the request, leaves by longjmp */
#define kw_arch_reset() host_reset()
#elif defined soc_reset
#define kw_arch_reset() soc_reset()
#else
#define kw_arch_reset() do { \
        __asm__ volatile ("dsb" : : : "memory"); \
        wr32(0xE000ED0Cu, 0x05FA0004u);     /* AIRCR = VECTKEY | SYSRESETREQ */ \
    } while (0)
#endif
#endif

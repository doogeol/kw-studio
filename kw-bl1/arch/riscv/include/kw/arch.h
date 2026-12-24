/* kw-bl1, RISC-V: DRAFT, never compiled. What the C code needs from the architecture. kw/bl1.h includes this file behind
 * <kw_soc.h>. */
#ifndef KW_ARCH_H
#define KW_ARCH_H
#include <kw/reg.h>

/* kw_arch_reset(): asks for a reset of the whole system; the caller waits for it in an endless loop. RISC-V has no register
 * for it that BL1 could know, so every chip names soc_reset() in its kw_soc.h. The request to the ROM (contract 5.3) was
 * written to RAM just before: soc_reset() begins with a fence. */
#if defined KW_HOST_TEST
void host_reset(void) __attribute__((noreturn));        /* records the request, leaves by longjmp */
#define kw_arch_reset() host_reset()
#elif defined soc_reset
#define kw_arch_reset() soc_reset()
#else
#error "a RISC-V chip names its reset request: soc_reset() in kw_soc.h"
#endif
#endif

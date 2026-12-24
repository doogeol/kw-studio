/* kw-rom: what differs between CPU architectures and is C: RV32. DRAFT, never compiled. */
#ifndef KW_ARCH_H
#define KW_ARCH_H
#include <kw_soc.h>

/* kw_arch_reset(): asks for a reset of the whole system. It may return: the caller waits for the reset. A RISC-V core has no
 * such request of its own. */
#ifndef soc_reset
#error "a RISC-V SoC names its reset request: soc_reset() in kw_soc.h"
#endif
#define kw_arch_reset() soc_reset()
#endif

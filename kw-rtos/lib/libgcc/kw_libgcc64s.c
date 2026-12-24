/* The signed 64-bit division of Arm for modules: beside the unsigned one 616 bytes more on Cortex-M0 (it brings
 * __gnu_ldivmod_helper and __divdi3), 160 more on Cortex-M3. */
#include <kw/kw_export.h>

KW_EXPORT_ATTR(libgcc64s, __aeabi_ldivmod, __aeabi_ldivmod, "nodecl");

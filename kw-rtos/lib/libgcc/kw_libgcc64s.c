/* The signed 64-bit division of Arm for modules: beside the unsigned one 616 bytes more on Cortex-M0 (it brings
 * __gnu_ldivmod_helper and __divdi3), 160 more on Cortex-M3.
 * 모듈용 Arm 부호 있는 64비트 나눗셈이다. 부호 없는 나눗셈 외에 Cortex-M0에서는 __gnu_ldivmod_helper와 __divdi3가 들어와
 * 616바이트, Cortex-M3에서는 160바이트가 더 든다. */
#include <kw/kw_export.h>

KW_EXPORT_ATTR(libgcc64s, __aeabi_ldivmod, __aeabi_ldivmod, "nodecl");

/* Export lines of the compiler helpers that an ARMv6-M image contains anyway: a module that divides or switches uses
 * those of the firmware instead of bringing copies. ARMv7-M divides and switches without helpers.
 *
 * The helpers have no prototype in C (nodecl). Every function of a libgcc member must be exported with the others:
 * a module that needs one that is missing would link the member with copies of all. scripts/kwmod.py checks it. */
#include <kw/kw_export.h>

#if defined(__ARM_ARCH_6M__)
KW_EXPORT_ATTR(libgcc, __aeabi_uidiv, __aeabi_uidiv, "nodecl");
KW_EXPORT_ATTR(libgcc, __aeabi_uidivmod, __aeabi_uidivmod, "nodecl");
KW_EXPORT_ATTR(libgcc, __aeabi_idiv, __aeabi_idiv, "nodecl");
KW_EXPORT_ATTR(libgcc, __aeabi_idivmod, __aeabi_idivmod, "nodecl");
KW_EXPORT_ATTR(libgcc, __aeabi_lmul, __aeabi_lmul, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_sqi, __gnu_thumb1_case_sqi, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_uqi, __gnu_thumb1_case_uqi, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_shi, __gnu_thumb1_case_shi, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_uhi, __gnu_thumb1_case_uhi, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_si, __gnu_thumb1_case_si, "nodecl");
#endif

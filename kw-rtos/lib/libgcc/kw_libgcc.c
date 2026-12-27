/* Export lines of the compiler helpers that an ARMv6-M image contains anyway: a module that divides or switches uses
 * those of the firmware instead of bringing copies. ARMv7-M divides and switches without helpers.
 *
 * The helpers have no prototype in C (nodecl). Every function of a libgcc member must be exported with the others:
 * a module that needs one that is missing would link the member with copies of all. scripts/kwmod.py checks it.
 * ARMv6-M 이미지에 이미 있는 컴파일러 보조 함수의 내보내기 행이다. 나눗셈이나 분기를 하는 모듈은 사본을 가져오지 않고 펌웨어
 * 함수를 쓴다. ARMv7-M은 보조 함수 없이 나눗셈과 분기를 한다. 보조 함수에는 C 원형이 없다(nodecl). libgcc 멤버의 함수들은 모두
 * 함께 내보내야 한다. 빠진 함수가 필요한 모듈이 해당 멤버를 링크하면 모든 함수의 사본이 들어오기 때문이다. scripts/kwmod.py가
 * 검사한다. */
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

/* PLACEHOLDER chip "kwref_arm": the hook functions this chip implements, for C only.
 *
 * A hook exists only if it is named here by a macro of its own name; everything else gets the default of include/kw/bl1.h,
 * which also says what each hook has to do. A derived chip without a kw_soc.h of its own uses this file.
 * 가상 칩 "kwref_arm"이 구현하는 C 전용 훅 함수다. 여기에 같은 이름의 매크로로 지정한 훅만 존재한다. 나머지는
 * include/kw/bl1.h의 기본값을 쓰며 각 훅의 역할도 거기에 설명되어 있다. 자체 kw_soc.h가 없는 파생 칩은 이 파일을 쓴다. */
#ifndef KW_SOC_KWREF_ARM_H
#define KW_SOC_KWREF_ARM_H
#include <stdint.h>

void kwref_arm_fixups(uint32_t rom);
#define soc_fixups(rom) kwref_arm_fixups(rom)
#endif

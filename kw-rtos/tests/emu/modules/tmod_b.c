#include "tmod.h"
uint32_t tmod_switch(uint32_t x)        /* a dense switch: on ARMv6-M a branch to __gnu_thumb1_case_uqi()
                                         * 값이 촘촘한 switch다. ARMv6-M에서는 __gnu_thumb1_case_uqi()로 분기한다. */
{
    switch (x) {
    case 0: return 11;
    case 1: return 22;
    case 2: return x + 40;
    case 3: return x * 7;
    case 4: return 0x5555;
    case 5: return x << 9;
    case 6: return 77;
    default: return 99;
    }
}
struct tmod_big tmod_make(uint32_t seed)
{
    struct tmod_big b = { { 0 } };
    b.v[0] = seed;
    b.v[63] = seed * 3u;
    return b;
}
uint32_t tmod_sum(const struct tmod_big *p)
{
    struct tmod_big c = *p;
    uint32_t i, s = 0;
    for (i = 0; i < 64; i++)
        s += c.v[i];
    return s;
}

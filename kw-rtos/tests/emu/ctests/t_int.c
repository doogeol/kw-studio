/* Integer torture: every operator over every integer type, on edge values and on random values.
 * One checksum line per type and operator.  Built with -fwrapv, so signed overflow wraps.
 * 모든 정수 타입과 연산자를 경곗값과 난숫값으로 집중 검사한다. 타입과 연산자 조합마다 체크섬 한 줄을 출력한다. -fwrapv로
 * 빌드해 부호 있는 정수가 넘치면 값이 순환한다. */
#include "out.h"

#define NEDGE 24
#define NRAND (QUICK ? 8 : 24)
#define NVAL (NEDGE + NRAND)

static const uint64_t edge[NEDGE] = {
    0, 1, 2, 3, 7, 8, 0x7F, 0x80, 0xFF, 0x100, 0x7FFF, 0x8000, 0xFFFF, 0x10000,
    0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x100000000, 0x7FFFFFFFFFFFFFFF, 0x8000000000000000,
    0xFFFFFFFFFFFFFFFF, 0x123456789ABCDEF0, 0xAAAAAAAAAAAAAAAA, 0x5555555555555555,
};
static uint64_t val[NVAL];

/* One function per type and operator: the operands come from val[], so nothing folds at compile time.
 * 타입과 연산자 조합마다 함수를 하나 둔다. 피연산자를 val[]에서 가져와 컴파일 시 상수로 계산할 수 없다. */
#define OP(T, name, op, expr)                                               \
    static NOINLINE void name##_##op(void)                                  \
    {                                                                       \
        uint32_t h = 0x811C9DC5;                                            \
        for (int i = 0; i < NVAL; i++)                                      \
            for (int j = 0; j < NVAL; j++) {                                \
                T a = (T)val[i], b = (T)val[j];                             \
                unsigned s = (unsigned)(val[j] >> 3) % (8 * sizeof(T));     \
                (void)b; (void)s;                                           \
                h = mix64(h, (uint64_t)(T)(expr));                          \
            }                                                               \
        out_kv(#name "." #op, h);                                           \
    }

#define TYPE(T, U, name, MIN)                                                       \
    OP(T, name, add, a + b)                                                         \
    OP(T, name, sub, a - b)                                                         \
    OP(T, name, mul, a * b)                                                         \
    OP(T, name, and, a & b)                                                         \
    OP(T, name, or, a | b)                                                          \
    OP(T, name, xor, a ^ b)                                                         \
    OP(T, name, not, ~a)                                                            \
    OP(T, name, neg, -a)                                                            \
    OP(T, name, shl, (U)a << s)                                                     \
    OP(T, name, shr, a >> s)                                                        \
    OP(T, name, lt, a < b)                                                          \
    OP(T, name, le, a <= b)                                                         \
    OP(T, name, eq, a == b)                                                         \
    OP(T, name, ne, a != b)                                                         \
    OP(T, name, gt, a > b)                                                          \
    OP(T, name, ge, a >= b)                                                         \
    OP(T, name, land, a && b)                                                       \
    OP(T, name, lor, a || b)                                                        \
    OP(T, name, lnot, !a)                                                           \
    OP(T, name, sel, a > b ? a - b : b - a)                                         \
    OP(T, name, div, b == 0 || (a == (T)(MIN) && b == (T)-1) ? 0 : a / b)           \
    OP(T, name, mod, b == 0 || (a == (T)(MIN) && b == (T)-1) ? 0 : a % b)           \
    OP(T, name, inc, (T)(a + 1) > a ? a + 1 : a - 1)                                \
    OP(T, name, mix, (T)((a ^ (T)((U)b << 1)) + (T)(a >> 1)) * (T)3 - b)            \
    OP(T, name, to8, (T)(int8_t)a + (T)(uint8_t)b)                                  \
    OP(T, name, to16, (T)(int16_t)a + (T)(uint16_t)b)                               \
    OP(T, name, to32, (T)(int32_t)a + (T)(uint32_t)b)                               \
    OP(T, name, to64, (T)((int64_t)a * 3 + (int64_t)((uint64_t)b >> 1)))            \
    static void name##_all(void)                                                    \
    {                                                                               \
        name##_add(); name##_sub(); name##_mul(); name##_and(); name##_or(); name##_xor();     \
        name##_not(); name##_neg(); name##_shl(); name##_shr(); name##_lt(); name##_le();      \
        name##_eq(); name##_ne(); name##_gt(); name##_ge(); name##_land(); name##_lor();       \
        name##_lnot(); name##_sel(); name##_div(); name##_mod(); name##_inc(); name##_mix();   \
        name##_to8(); name##_to16(); name##_to32(); name##_to64();                             \
    }

TYPE(uint8_t, uint8_t, u8, 0)
TYPE(int8_t, uint8_t, s8, -128)
TYPE(uint16_t, uint16_t, u16, 0)
TYPE(int16_t, uint16_t, s16, -32768)
TYPE(uint32_t, uint32_t, u32, 0)
TYPE(int32_t, uint32_t, s32, -2147483647 - 1)
TYPE(uint64_t, uint64_t, u64, 0)
TYPE(int64_t, uint64_t, s64, -9223372036854775807LL - 1)

int test_main(void)
{
    uint32_t seed = opaque(0x2545F491);
    for (int i = 0; i < NEDGE; i++)
        val[i] = opaque64(edge[i]);
    for (int i = NEDGE; i < NVAL; i++) {
        uint64_t high = rnd(&seed);
        uint64_t low = rnd(&seed);
        val[i] = (high << 32 | low) >> (rnd(&seed) % 48);           /* random values of every magnitude / 다양한 크기의 난숫값 */
    }
    u8_all(); s8_all(); u16_all(); s16_all(); u32_all(); s32_all(); u64_all(); s64_all();
    return 0;
}

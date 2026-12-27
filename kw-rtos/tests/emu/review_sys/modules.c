/* Two versions of a "loadable module": position independent functions of different size and shape that are copied to
 * the same RAM address one after the other.  Each has a call inside (BL), a loop, a literal and a switch.
 * 크기와 형태가 다른 위치 독립 함수를 같은 RAM 주소에 차례로 복사해 "로드 가능한 모듈" 두 버전을 만든다. 각각 내부 호출(BL),
 * 루프, 리터럴, switch가 있다. */
#include <stdint.h>

#define KEEP __attribute__((used, noinline))

#define MODULE(tag, mul, add, rounds, op)                                               \
    __attribute__((section(".mod_" #tag ".2"))) KEEP static uint32_t helper_##tag(uint32_t x) \
    {                                                                                   \
        return (x ^ (x >> 7)) * mul + add;                                              \
    }                                                                                   \
    __attribute__((section(".mod_" #tag ".1"))) KEEP uint32_t entry_##tag(uint32_t x)   \
    {                                                                                   \
        for (uint32_t i = 0; i < rounds; i++)                                           \
            x = helper_##tag(x op i);                                                   \
        return x;                                                                       \
    }

MODULE(a, 0x01000193u, 0x1234567u, 5, +)
MODULE(b, 33u, 7u, 9, ^)
MODULE(c, 0x9E3779B1u, 0x55u, 3, -)

/* The copy loops of a module loader: by bytes, halfwords and words.
 * 모듈 로더의 바이트, 하프워드, 워드 단위 복사 루프다. */
KEEP void copy8(volatile uint8_t *to, const uint8_t *from, uint32_t size)
{
    for (uint32_t i = 0; i < size; i++)
        to[i] = from[i];
}

KEEP void copy16(volatile uint16_t *to, const uint16_t *from, uint32_t size)
{
    for (uint32_t i = 0; i < size / 2; i++)
        to[i] = from[i];
}

KEEP void copy32(volatile uint32_t *to, const uint32_t *from, uint32_t size)
{
    for (uint32_t i = 0; i < size / 4; i++)
        to[i] = from[i];
}

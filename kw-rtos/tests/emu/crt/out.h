/* The tiny output interface of the differential tests.  The same source is built for Cortex-M0 (run in the
 * simulator) and for the host; everything a test prints goes through out_byte().
 * 차등 테스트의 작은 출력 인터페이스다. 같은 소스를 Cortex-M0용(시뮬레이터에서 실행)과 호스트용으로 빌드한다. 테스트 출력은
 * 모두 out_byte()를 거친다. */
#ifndef OUT_H
#define OUT_H

#include <stddef.h>
#include <stdint.h>

#ifndef QUICK
#define QUICK 0                         /* 1: smaller workloads (run_all.py --quick)
                                         * 1이면 작업량을 줄인다(run_all.py --quick). */
#endif
#define NOINLINE __attribute__((noinline))

void out_byte(uint8_t c);               /* the only platform specific primitive / 플랫폼에 따라 달라지는 유일한 기본 연산 */
void out_str(const char *s);
void out_hex(uint32_t v);               /* 8 hex digits / 16진수 8자리 */
void out_hex64(uint64_t v);             /* 16 hex digits / 16진수 16자리 */
void out_dec(int32_t v);
void out_kv(const char *name, uint32_t v);      /* "name=xxxxxxxx\n" / "name=xxxxxxxx\n" 형식 */
void out_kv64(const char *name, uint64_t v);
uint32_t opaque(uint32_t v);            /* returns v, but the compiler cannot know that
                                         * v를 반환하지만 컴파일러는 이를 알 수 없다. */
uint64_t opaque64(uint64_t v);
int test_main(void);

static inline uint32_t mix(uint32_t h, uint32_t v)
{
    h = (h ^ v) * 16777619u;
    return (h << 13) | (h >> 19);
}

static inline uint32_t mix64(uint32_t h, uint64_t v)
{
    return mix(mix(h, (uint32_t)v), (uint32_t)(v >> 32));
}

static inline uint32_t rnd(uint32_t *state)     /* xorshift32 / xorshift32 난수 생성기 */
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

#endif

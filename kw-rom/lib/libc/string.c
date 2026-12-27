/* kw-rom: the one function of the C library that the ROM has; the compiler may call it too. The ROM links no library: any
 * other missing helper is a link error, which also keeps divisions and 64-bit arithmetic out.
 * kw-rom이 갖춘 유일한 C 라이브러리 함수다. 컴파일러도 호출할 수 있다. ROM은 라이브러리를 링크하지 않아 다른 보조 함수가
 * 없으면 링크 오류가 난다. 이로써 나눗셈과 64비트 연산도 들어오지 않는다. */
#include <kw/rom.h>

#ifndef KW_HOST_TEST                    /* the host tests use that of this computer / 호스트 테스트는 이 컴퓨터의 구현을 쓴다 */
void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;

    while (n--)
        *d++ = *s++;
    return dst;
}
#endif

/* kw-bl1: the one function of the C library that BL1 has. BL1 is linked without a library, and the compiler may call memcpy()
 * for the copy of a structure.
 * kw-bl1에서 제공하는 유일한 C 라이브러리 함수다. BL1은 라이브러리 없이 링크하지만 컴파일러가 구조체를 복사할 때 memcpy()를
 * 호출할 수 있다. */
#include <kw/bl1.h>

#ifndef KW_HOST_TEST                    /* the build machine has its own / 빌드 머신에는 자체 함수가 있다. */
void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;

    while (n--)
        *d++ = *s++;
    return dst;
}
#endif

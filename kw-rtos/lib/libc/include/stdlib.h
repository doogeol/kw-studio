/**
 * @file
 * \~english @brief The part of <stdlib.h> that kw-rtos has.
 *
 *           strtol(), strtoul() and atoi() are in lib/libc/stdlib.c. There is no exit() and no abort(): a program ends with
 *           kw_app_exit() of kw/app.h. malloc() and its companions belong to the program that wants a heap: kw/heap_impl.h,
 *           included in one of its sources, defines them.
 * \~korean  @brief kw-rtos가 제공하는 <stdlib.h>의 일부다.
 *           strtol(), strtoul(), atoi()는 lib/libc/stdlib.c에 있다. exit()와 abort()는 없으며 프로그램은 kw/app.h의
 *           kw_app_exit()로 끝낸다. malloc()과 관련 함수는 힙이 필요한 프로그램에 속한다. 프로그램 소스 중 한 곳에
 *           kw/heap_impl.h를 포함하면 정의된다.
 */
#ifndef KW_LIBC_STDLIB_H
#define KW_LIBC_STDLIB_H

#include <stddef.h>

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

/**
 * \~english @brief The number at the start of the string s, behind blanks and an optional sign.
 *             end   if not NULL, *end = the first character that was not used; s itself if there was no digit
 *           base  2..36, or 0: 16 behind "0x", 8 behind "0", else 10. "0x" is also skipped for base 16 0 without a digit or with
 *                 another base. A value that does not fit gives LONG_MAX or LONG_MIN, from strtoul() ULONG_MAX. There is no
 *                 errno. strtoul() takes a minus sign, too: the result is then ULONG_MAX + 1 - value. Any context.
 * \~korean  @brief 문자열 s의 앞쪽 공백과 선택적 부호 뒤에서 수를 읽는다.
 *           end가 NULL이 아니면 *end에 처음 쓰지 않은 문자 위치를 넣는다. 숫자가 없으면 s 자체를 넣는다. base는 2..36 또는 0이다.
 *           0이면 "0x" 뒤는 16진수, "0" 뒤는 8진수, 그 외는 10진수로 읽는다. base가 16이어도 "0x"를 건너뛴다. 숫자가 없거나 다른
 *           base이면 0이다. 범위를 넘으면 LONG_MAX나 LONG_MIN, strtoul()에서는 ULONG_MAX다. errno는 없다. strtoul()도 음수 부호를
 *           받아 ULONG_MAX + 1 - value를 반환한다. 모든 문맥에서 쓴다.
 */
long          strtol(const char *s, char **end, int base);
unsigned long strtoul(const char *s, char **end, int base);

/**
 * \~english @brief (int)strtol(s, NULL, 10).
 *           Any context.
 * \~korean  @brief (int)strtol(s, NULL, 10)과 같다.
 *           모든 문맥에서 쓴다.
 */
int atoi(const char *s);

/**
 * \~english @brief The heap of a program, see kw/heap_impl.h.
 *           The firmware exports none of these. Not from two threads at once, unless the program defines the lock that
 *           kw/heap_impl.h describes. malloc(): n bytes at a multiple of 8, or NULL. malloc(0) returns a block, too.
 * \~korean  @brief 프로그램의 힙이다(kw/heap_impl.h 참고).
 *           펌웨어는 이 함수들을 내보내지 않는다. 프로그램이 kw/heap_impl.h에 설명된 락을 정의하지 않으면 두 스레드가 동시에
 *           호출하면 안 된다. malloc()은 8의 배수 주소에 n바이트를 할당하거나 NULL을 반환한다. malloc(0)도 블록을 반환한다.
 */
void *malloc(size_t n);
/**
 * \~english @brief Give a block back.
 *           NULL is ignored; any other value comes from one of the three others and is given back once.
 * \~korean  @brief 블록을 반납한다.
 *           NULL은 무시한다. 다른 값은 나머지 세 함수 중 하나에서 받은 값이며 한 번만 반납한다.
 */
void  free(void *p);
/**
 * \~english @brief n items of `size` bytes, all 0; NULL if n x size overflows or does not fit.
 * \~korean  @brief 각각 `size`바이트인 항목 n개를 모두 0으로 채운다.
 *           n x size가 넘치거나 공간이 부족하면 NULL이다.
 */
void *calloc(size_t n, size_t size);
/**
 * \~english @brief A block of n bytes with the first bytes of p, which is given back.
 *           p == NULL: malloc(n). NULL: nothing fits, and p is still valid and unchanged.
 * \~korean  @brief p의 앞부분을 담은 n바이트 블록을 반환하고 p를 반납한다.
 *           p == NULL이면 malloc(n)과 같다. NULL을 반환하면 공간이 없다는 뜻으로 p는 바뀌지 않고 유효하다.
 */
void *realloc(void *p, size_t n);

#endif /* KW_LIBC_STDLIB_H / KW_LIBC_STDLIB_H 끝 */

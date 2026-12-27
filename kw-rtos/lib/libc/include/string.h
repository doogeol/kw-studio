/**
 * @file
 * \~english @brief The part of <string.h> that lib/libc/string.c implements, with the meaning the C standard gives it.
 *
 *           Every function may be called from any context: threads, interrupts, start code before .data and .bss are set up. None
 *           blocks, keeps state or checks its arguments, and the time grows with the length. Nothing needs to be aligned.
 *           memcpy(), memmove() and memset() move words where they can: two regions at the same place inside a word, best both at
 *           a multiple of 4, are copied three to four times as fast. In which order and how wide they access the memory is not
 *           defined, so they are not for device registers.
 * \~korean  @brief lib/libc/string.c에서 C 표준에 맞게 구현한 <string.h>의 일부다.
 *           스레드, 인터럽트, .data와 .bss를 설정하기 전의 시작 코드 등 모든 문맥에서 쓸 수 있다. 대기하거나 상태를 보관하거나
 *           인자를 검사하지 않으며 길이에 따라 시간이 늘어난다. 정렬 제약은 없다. memcpy(), memmove(), memset()은 가능하면 워드
 *           단위로 처리한다. 두 영역의 워드 내 위치가 같으면, 특히 둘 다 4의 배수 주소이면 복사 속도가 3~4배 빨라진다. 메모리
 *           접근 순서와 폭을 정하지 않았으므로 장치 레지스터에는 쓰지 않는다.
 */
#ifndef KW_LIBC_STRING_H
#define KW_LIBC_STRING_H

#include <stddef.h>

/**
 * \~english @brief Copy n bytes from s to d.
 *           The regions must not overlap. Returns d.
 * \~korean  @brief s에서 d로 n바이트를 복사한다.
 *           두 영역은 겹치면 안 된다. d를 반환한다.
 */
void  *memcpy(void *restrict d, const void *restrict s, size_t n);

/**
 * \~english @brief Copy n bytes from s to d; the regions may overlap.
 *           Returns d.
 * \~korean  @brief s에서 d로 n바이트를 복사한다.
 *           두 영역이 겹쳐도 된다. d를 반환한다.
 */
void  *memmove(void *d, const void *s, size_t n);

/**
 * \~english @brief Set n bytes at d to the low 8 bits of c.
 *           Returns d.
 * \~korean  @brief d부터 n바이트를 c의 하위 8비트로 채운다.
 *           d를 반환한다.
 */
void  *memset(void *d, int c, size_t n);

/**
 * \~english @brief Compare n bytes as unsigned values.
 *           Returns a value below, equal to or above 0, as a is below, equal to or above b. The time tells where the first
 *           difference is: not for comparing secrets.
 * \~korean  @brief n바이트를 부호 없는 값으로 비교한다.
 *           a가 b보다 작으면 음수, 같으면 0, 크면 양수를 반환한다. 걸린 시간으로 처음 다른 위치를 알 수 있어 비밀값 비교에 쓰면
 *           안 된다.
 */
int    memcmp(const void *a, const void *b, size_t n);

/**
 * \~english @brief First byte with the value (unsigned char)c in the n bytes at s, or NULL.
 * \~korean  @brief s부터 n바이트 중 값이 (unsigned char)c인 첫 바이트의 주소를 반환한다.
 *           없으면 NULL이다.
 */
void  *memchr(const void *s, int c, size_t n);

/**
 * \~english @brief Length of the string s without its terminating 0.
 * \~korean  @brief 끝의 0을 뺀 문자열 s의 길이다.
 */
size_t strlen(const char *s);

/**
 * \~english @brief The same, but at most n: s needs no terminating 0 within its first n characters.
 * \~korean  @brief 같은 길이를 최대 n까지만 센다.
 *           s의 처음 n자 안에 끝을 나타내는 0이 없어도 된다.
 */
size_t strnlen(const char *s, size_t n);

/**
 * \~english @brief Compare two strings as unsigned bytes.
 *           Returns a value below, equal to or above 0.
 * \~korean  @brief 두 문자열을 부호 없는 바이트로 비교해 음수, 0 또는 양수를 반환한다.
 */
int    strcmp(const char *a, const char *b);

/**
 * \~english @brief The same for at most the first n characters.
 * \~korean  @brief 같은 방식으로 처음 n자까지만 비교한다.
 */
int    strncmp(const char *a, const char *b, size_t n);

/**
 * \~english @brief Copy the string s with its terminating 0 to d, which must be large enough.
 *           Returns d.
 * \~korean  @brief 문자열 s를 끝의 0까지 d에 복사한다.
 *           d는 충분히 커야 한다. d를 반환한다.
 */
char  *strcpy(char *restrict d, const char *restrict s);

/**
 * \~english @brief Copy at most n characters of s to d and fill the rest of the n bytes with 0.
 *           Without a 0 in the first n characters of s the result has NO terminating 0. Returns d.
 * \~korean  @brief s에서 최대 n자를 d로 복사하고 n바이트 중 남은 곳을 0으로 채운다.
 *           s의 처음 n자 안에 0이 없으면 결과 끝에도 0이 없다. d를 반환한다.
 */
char  *strncpy(char *restrict d, const char *restrict s, size_t n);

/**
 * \~english @brief First character (char)c in the string s, or NULL.
 *           For c = 0 the address of the terminating 0.
 * \~korean  @brief 문자열 s에서 (char)c가 처음 나타난 주소를 반환한다.
 *           없으면 NULL이고 c = 0이면 끝의 0 주소다.
 */
char  *strchr(const char *s, int c);

/**
 * \~english @brief Last character (char)c in the string s, or NULL.
 *           For c = 0 the address of the terminating 0.
 * \~korean  @brief 문자열 s에서 (char)c가 마지막으로 나타난 주소를 반환한다.
 *           없으면 NULL이고 c = 0이면 끝의 0 주소다.
 */
char  *strrchr(const char *s, int c);

/**
 * \~english @brief Length of the longest start of s that holds only characters of the string set.
 *           This one and strcspn() are for the firmware: no module can import them.
 * \~korean  @brief s의 처음부터 문자열 set의 문자만 이어지는 최대 길이다.
 *           이 함수와 strcspn()은 펌웨어 전용으로 모듈에서 가져올 수 없다.
 */
size_t strspn(const char *s, const char *set);

/**
 * \~english @brief Length of the longest start of s that holds no character of the string set.
 * \~korean  @brief s의 처음부터 문자열 set의 문자가 하나도 나오지 않는 최대 길이다.
 */
size_t strcspn(const char *s, const char *set);

#endif /* KW_LIBC_STRING_H / KW_LIBC_STRING_H 끝 */

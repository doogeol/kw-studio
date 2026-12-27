/**
 * @file
 * \~english @brief <ctype.h> for programs, compiled into the program.
 *           ASCII only, no locale, no table. c is the value of an unsigned char, or EOF, which belongs to no class. Any context.
 * \~korean  @brief 프로그램에 함께 컴파일하는 <ctype.h>다.
 *           ASCII만 다루고 로캘이나 표는 쓰지 않는다. c는 unsigned char 값 또는 어느 분류에도 속하지 않는 EOF다. 모든 문맥에서
 *           쓴다.
 */
#ifndef KW_LIBC_CTYPE_H
#define KW_LIBC_CTYPE_H

/**
 * \~english @brief '0'..'9'
 * \~korean  @brief 숫자 '0'..'9'
 */
static inline int isdigit(int c)
{
    return (unsigned)c - '0' < 10u;
}

/**
 * \~english @brief 'A'..'Z'
 * \~korean  @brief 대문자 'A'..'Z'
 */
static inline int isupper(int c)
{
    return (unsigned)c - 'A' < 26u;
}

/**
 * \~english @brief 'a'..'z'
 * \~korean  @brief 소문자 'a'..'z'
 */
static inline int islower(int c)
{
    return (unsigned)c - 'a' < 26u;
}

/**
 * \~english @brief A letter
 * \~korean  @brief 영문자
 */
static inline int isalpha(int c)
{
    return ((unsigned)c | 32u) - 'a' < 26u;
}

/**
 * \~english @brief A letter or a digit
 * \~korean  @brief 영문자 또는 숫자
 */
static inline int isalnum(int c)
{
    return isalpha(c) || isdigit(c);
}

/**
 * \~english @brief A hexadecimal digit, small or capital
 * \~korean  @brief 대소문자를 구분하지 않는 16진 숫자
 */
static inline int isxdigit(int c)
{
    return isdigit(c) || ((unsigned)c | 32u) - 'a' < 6u;
}

/**
 * \~english @brief A blank, or one of `\t` `\n` `\v` `\f` `\r`
 * \~korean  @brief 공백 또는 `\t` `\n` `\v` `\f` `\r` 중 하나
 */
static inline int isspace(int c)
{
    return c == ' ' || (unsigned)c - '\t' < 5u;
}

/**
 * \~english @brief A character that takes a place on paper, the blank included
 * \~korean  @brief 공백을 포함해 인쇄할 때 한 자리를 차지하는 문자
 */
static inline int isprint(int c)
{
    return (unsigned)c - ' ' < 95u;
}

/**
 * \~english @brief The capital of a small letter; any other value as it is
 * \~korean  @brief 소문자는 대문자로 바꾸고 나머지 값은 그대로 둔다.
 */
static inline int toupper(int c)
{
    return islower(c) ? c - 32 : c;
}

/**
 * \~english @brief The small letter of a capital; any other value as it is
 * \~korean  @brief 대문자는 소문자로 바꾸고 나머지 값은 그대로 둔다.
 */
static inline int tolower(int c)
{
    return isupper(c) ? c + 32 : c;
}

#endif /* KW_LIBC_CTYPE_H / KW_LIBC_CTYPE_H 끝 */

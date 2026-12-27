/**
 * @file
 * \~english @brief kw-rtos machine lines: `$K<type>,<field>,...*<check>` and a line feed, text that a program on the other side
 *           of a console finds and checks, whatever stands around it (scripts/kwcli/mline.py is that side).
 *           Component mline; needs crc.
 *
 *               struct kw_mline m;
 *               kw_mline_begin(&m, 'V');
 *               kw_mline_hex(&m, version);
 *               n = kw_mline_end(&m);                   then send m.buf, n bytes, in one piece
 *
 *           All functions: any context, no lock, no global state. The caller owns the storage.
 * \~korean  @brief kw-rtos의 기계 판독용 행은 `$K<type>,<field>,...*<check>`와 줄바꿈으로 구성된다.
 *           콘솔 반대편 프로그램(scripts/kwcli/mline.py)은 앞뒤에 어떤 텍스트가 있어도 이 행을 찾아 검사한다. mline 컴포넌트에는
 *           crc가 필요하다. struct kw_mline m; kw_mline_begin(&m, 'V'); kw_mline_hex(&m, version); n = kw_mline_end(&m); 순으로
 *           실행한 뒤 m.buf의 n바이트를 한 번에 보낸다. 모두 어떤 문맥에서나 호출할 수 있고 락이나 전역 상태가 없다. 저장 공간은
 *           호출자 소유다.
 */
#ifndef KW_MLINE_H
#define KW_MLINE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief The longest line, with its line feed and NUL.
 * \~korean  @brief 줄바꿈과 NUL을 포함한 최대 행 길이
 */
#define KW_MLINE_MAX 128u

/**
 * \~english @brief A line that is being built: 130 bytes, on the stack of the caller or static.
 * \~korean  @brief 작성 중인 행은 130바이트로 호출자의 스택이나 정적 공간에 둔다.
 */
struct kw_mline {
    uint8_t len;                /**<
         * \~english @brief characters in buf so far
         * \~korean  @brief 지금까지 buf에 담긴 문자 수
         */
    uint8_t cut;                /**<
         * \~english @brief 1: a field did not fit, the line is incomplete; a cut string ends with "~
         * \~korean  @brief 1이면 필드가 다 들어가지 않아 행이 불완전하다.
         *           잘린 문자열은 "~로 끝난다.
         */
    char    buf[KW_MLINE_MAX];
};

/**
 * \~english @brief Starts a line; what `m` held is gone.
 *           type: one letter A..Z that says what the fields mean.
 * \~korean  @brief 행을 시작하고 `m`의 기존 내용을 버린다.
 *           type은 필드의 의미를 나타내는 A..Z 중 한 글자다.
 */
void kw_mline_begin(struct kw_mline *m, char type);
/**
 * \~english @brief Appends a comma and `value` as lower-case hex without leading zeros; 0 is "0".
 * \~korean  @brief 쉼표 뒤에 `value`를 앞자리 0 없이 소문자 16진수로 붙인다.
 *           0은 "0"이다.
 */
void kw_mline_hex(struct kw_mline *m, uint32_t value);
/**
 * \~english @brief Appends a comma and a word as it is.
 *           word: letters, digits, '.', '-' and '_' only, which is not checked.
 * \~korean  @brief 쉼표 뒤에 단어를 그대로 붙인다.
 *           word에는 영문자, 숫자, '.', '-', '_'만 쓸 수 있으며 따로 검사하지 않는다.
 */
void kw_mline_word(struct kw_mline *m, const char *word);
/**
 * \~english @brief Appends a comma and a string in quotes: at most `max` characters of `s`, or up to its NUL.
 *           A byte below 0x20 or above 0x7E, a quote and a backslash become \xx, two hex digits. What does not fit is left out,
 *           and the field then ends with "~ instead of a quote alone. It must be the last field.
 * \~korean  @brief 쉼표 뒤에 `s`에서 최대 `max`자 또는 NUL 앞까지를 따옴표로 감싸 붙인다.
 *           0x20 미만이나 0x7E 초과인 바이트, 따옴표, 역슬래시는 16진수 두 자리를 써서 \xx로 바꾼다. 들어가지 않는 부분은 빼고
 *           닫는 따옴표 대신 "~로 끝낸다. 반드시 마지막 필드여야 한다.
 */
void kw_mline_str(struct kw_mline *m, const char *s, uint32_t max);
/**
 * \~english @brief Ends the line: a star, the low 16 bits of kw_crc32() over the characters behind the $ as four hex digits, a
 *           line feed and a NUL; there is always room for them.
 *           Returns the number of characters before the NUL, at most KW_MLINE_MAX - 1.
 * \~korean  @brief 별표, $ 뒤의 문자들에 대한 kw_crc32()의 하위 16비트를 나타내는 16진수 네 자리, 줄바꿈, NUL 순으로 행을 끝낸다.
 *           이 공간은 항상 남아 있다. NUL 앞까지의 문자 수를 반환하며 최대 KW_MLINE_MAX - 1이다.
 */
uint32_t kw_mline_end(struct kw_mline *m);

#ifdef __cplusplus
}
#endif

#endif /* KW_MLINE_H / KW_MLINE_H 끝 */

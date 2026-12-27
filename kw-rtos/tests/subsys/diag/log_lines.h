/* Reads the machine lines of the log back: $KL, $KH and $KO.
 * 기계가 읽는 로그 줄 $KL, $KH, $KO를 다시 읽는다. */
#ifndef LOG_LINES_H
#define LOG_LINES_H

#include <stdlib.h>
#include <kw/crc.h>
#include "kw_test.h"

struct log_seen {
    char type;                      /* L, H or O; 0: not a whole line with a good check
                                     * L, H 또는 O다. 줄이 불완전하거나 검사에 실패하면 0이다 */
    uint32_t v[10], n;              /* the numbers in front of the text: tick, core << 4 | level, arguments, format if it is one
                                     * 텍스트 앞의 숫자는 tick, core << 4 | level, 인수, 숫자로 된 형식이 있으면 그 형식이다 */
    char text[100]; /* "" if the format is a number / 형식이 숫자이면 ""이다 */
};

static struct log_seen log_read(const char *line, uint32_t len)
{
    struct log_seen s;
    char *end;
    const char *p = line + 3;

    memset(&s, 0, sizeof(s));
    if (len < 9u || line[len] != '\0' || line[len - 1u] != '\n' || line[len - 6u] != '*' || strncmp(line, "$K", 2) != 0 ||
        strtoul(line + len - 5u, NULL, 16) != (kw_crc32(0, line + 1, len - 7u) & 0xFFFFu))
        return s;
    while (*p == ',' && p[1] != '"' && s.n < 10u) {
        s.v[s.n++] = (uint32_t)strtoul(p + 1, &end, 16);
        p = end;
    }
    if (*p == ',') {
        const char *close = line + len - 7u;

        if (*close != '"' || close < p + 2 || (uint32_t)(close - p - 2) >= sizeof(s.text))
            return s;
        memcpy(s.text, p + 2, (uint32_t)(close - p - 2));
    } else if (*p != '*') {
        return s;
    }
    s.type = line[2];
    return s;
}

#endif /* LOG_LINES_H / LOG_LINES_H 끝 */

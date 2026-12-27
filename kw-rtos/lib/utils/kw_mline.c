/* Machine lines: see kw/mline.h.
 * 기계 판독용 행은 kw/mline.h를 참조한다. */
#include <kw/mline.h>
#include <kw/crc.h>

#define END_ROOM 7u                 /* "*hhhh\n" and the NUL / "*hhhh\n"과 NUL */
#define STR_ROOM 5u                 /* what one more character of a string may need: an escape, the quote and the mark
                                     * 문자열에 한 글자를 더 넣을 때 필요할 수 있는 이스케이프, 따옴표와 표시 */
#define HEX(n)   ("0123456789abcdef"[(n) & 0xFu])

static void put(struct kw_mline *m, char c)
{
    if (m->len < KW_MLINE_MAX - END_ROOM)
        m->buf[m->len++] = c;
    else
        m->cut = 1;
}

void kw_mline_begin(struct kw_mline *m, char type)
{
    m->len = 0;
    m->cut = 0;
    put(m, '$');
    put(m, 'K');
    put(m, type);
}

void kw_mline_hex(struct kw_mline *m, uint32_t value)
{
    int shift = 28;

    put(m, ',');
    while (shift > 0 && (value >> shift) == 0u)
        shift -= 4;
    for (; shift >= 0; shift -= 4)
        put(m, HEX(value >> shift));
}

void kw_mline_word(struct kw_mline *m, const char *word)
{
    put(m, ',');
    while (*word != '\0')
        put(m, *word++);
}

void kw_mline_str(struct kw_mline *m, const char *s, uint32_t max)
{
    if (m->len > KW_MLINE_MAX - END_ROOM - 4u) {    /* not even ,""~ fits: no half a field, which a reader would refuse
                                                     * ,""~조차 들어가지 않는다. 읽는 쪽이 거부할 불완전한 필드는 쓰지 않는다. */
        m->cut = 1;
        return;
    }
    put(m, ',');
    put(m, '"');
    for (; max != 0u && *s != '\0'; s++, max--) {
        uint32_t c = (uint8_t)*s;

        if (m->len >= KW_MLINE_MAX - END_ROOM - STR_ROOM) {
            m->cut = 1;
            break;
        }
        if (c < 0x20u || c > 0x7Eu || c == '"' || c == '\\') {
            put(m, '\\');
            put(m, HEX(c >> 4));
            put(m, HEX(c));
        } else {
            put(m, (char)c);
        }
    }
    put(m, '"');
    if (m->cut != 0u)
        put(m, '~');
}

uint32_t kw_mline_end(struct kw_mline *m)
{
    uint32_t crc = kw_crc32(0u, m->buf + 1, (uint32_t)m->len - 1u);
    char *p = m->buf + m->len;
    int shift;

    *p++ = '*';
    for (shift = 12; shift >= 0; shift -= 4)
        *p++ = HEX(crc >> shift);
    *p++ = '\n';
    *p = '\0';
    m->len = (uint8_t)(m->len + 6u);
    return m->len;
}

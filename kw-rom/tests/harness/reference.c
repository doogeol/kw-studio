/* Host tests: contract 4.1 as a program. Written from the text of the contract, sentence by sentence, without a look at
 * how the ROM does it.
 * 호스트 테스트용으로 규약 4.1을 프로그램으로 옮겼다. ROM 구현을 보지 않고 규약의 문장을 하나씩 따라 작성했다. */
#include "reference.h"

/* "T on trial: the request names the slot. C confirmed: confirm set (and not T). U unconfirmed: everything else."
 * T는 요청에 slot이 명시된 시험 부팅이다. C는 confirm이 설정되고 T가 아닌 확정 이미지다. 나머지는 모두 미확정 U다. */
static char class_of(const struct ref_slot *s, uint32_t slot, uint32_t cmd)
{
    uint32_t bl1 = cmd & 3u, fw = cmd >> 2 & 3u;        /* contract 5.3: 1, 2 = slot 1, 2; and 1, 2 = slot 3, 4
                                                         * 규약 5.3에서 1, 2는 각각 slot 1, 2를 가리키며 다른 쌍의 1, 2는 slot
                                                         * 3, 4를 가리킨다 */

    if ((slot <= 2 && bl1 == slot) || (slot > 2 && fw && fw == slot - 2))
        return 'T';
    return s[slot].confirmed ? 'C' : 'U';
}

/* "Order inside a pair: T, C, U; inside a class the higher version; equal: the lower slot number."
 * 한 쌍 안에서는 T, C, U 순이다. 같은 등급이면 높은 버전이 먼저이고 버전도 같으면 slot 번호가 낮은 쪽이 먼저다. */
static int before(const struct ref_slot *s, uint32_t a, uint32_t b, uint32_t cmd)
{
    char ca = class_of(s, a, cmd), cb = class_of(s, b, cmd);

    if (ca != cb)
        return ca == 'T' || (ca == 'C' && cb == 'U');
    if (s[a].version != s[b].version)
        return s[a].version > s[b].version;
    return a < b;
}

/* One pair in one pass: the slot that starts, or 0.
 * 한 차례에 한 쌍을 검사해 시작되는 slot 번호 또는 0을 반환한다. */
static uint32_t pair(const struct ref_slot *s, uint32_t a, uint32_t cmd, int pass, uint8_t *code)
{
    uint32_t order[2] = { a, a + 1 }, i, slot;

    for (slot = a; slot <= a + 1; slot++)
        code[slot] = (uint8_t)(s[slot].reject ? s[slot].reject : 0x02);
    if (before(s, a + 1, a, cmd)) {
        order[0] = a + 1;
        order[1] = a;
    }
    for (i = 0; i < 2; i++) {
        slot = order[i];
        if (s[slot].reject || (pass == 1 && class_of(s, slot, cmd) == 'U'))
            continue;                                   /* "Pass 1 takes classes T and C only"
                                                         * 1차에서는 등급 T와 C만 선택한다 */
        if (!s[slot].load) {                            /* "the first image that passes is started"
                                                         * 처음 통과한 이미지를 시작한다 */
            code[slot] = 0x01;
            return slot;
        }
        code[slot] = (uint8_t)s[slot].load;
    }
    return 0;
}

struct ref_result ref_select(const struct ref_slot s[5], uint32_t cmd)
{
    struct ref_result r = { 0, 0, { 0 } };
    int pass;

    for (pass = 1; pass <= 2 && !r.slot; pass++) {      /* "two passes over both pairs", the BL1 pair first
                                                         * 두 쌍을 두 차례 검사하며 BL1 쌍이 먼저다 */
        r.slot = pair(s, 1, cmd, pass, r.code);
        if (!r.slot)
            r.slot = pair(s, 3, cmd, pass, r.code);
    }
    if (r.slot)                                         /* "how = 1 if confirm is set, else 2 for class T, else 3"
                                                         * confirm이 설정됐으면 how = 1, 아니면 T 등급은 2, 나머지는 3이다 */
        r.how = s[r.slot].confirmed ? 1 : class_of(s, r.slot, cmd) == 'T' ? 2 : 3;
    return r;
}

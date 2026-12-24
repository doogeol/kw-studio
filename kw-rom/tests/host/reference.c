/* Host tests: contract 4.1 as a program. Written from the text of the contract, sentence by sentence, without a look at
 * how the ROM does it. */
#include "reference.h"

/* "T on trial: the request names the slot. C confirmed: confirm set (and not T). U unconfirmed: everything else." */
static char class_of(const struct ref_slot *s, uint32_t slot, uint32_t cmd)
{
    uint32_t bl1 = cmd & 3u, fw = cmd >> 2 & 3u;        /* contract 5.3: 1, 2 = slot 1, 2; and 1, 2 = slot 3, 4 */

    if ((slot <= 2 && bl1 == slot) || (slot > 2 && fw && fw == slot - 2))
        return 'T';
    return s[slot].confirmed ? 'C' : 'U';
}

/* "Order inside a pair: T, C, U; inside a class the higher version; equal: the lower slot number." */
static int before(const struct ref_slot *s, uint32_t a, uint32_t b, uint32_t cmd)
{
    char ca = class_of(s, a, cmd), cb = class_of(s, b, cmd);

    if (ca != cb)
        return ca == 'T' || (ca == 'C' && cb == 'U');
    if (s[a].version != s[b].version)
        return s[a].version > s[b].version;
    return a < b;
}

/* One pair in one pass: the slot that starts, or 0. */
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
            continue;                                   /* "Pass 1 takes classes T and C only" */
        if (!s[slot].load) {                            /* "the first image that passes is started" */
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

    for (pass = 1; pass <= 2 && !r.slot; pass++) {      /* "two passes over both pairs", the BL1 pair first */
        r.slot = pair(s, 1, cmd, pass, r.code);
        if (!r.slot)
            r.slot = pair(s, 3, cmd, pass, r.code);
    }
    if (r.slot)                                         /* "how = 1 if confirm is set, else 2 for class T, else 3" */
        r.how = s[r.slot].confirmed ? 1 : class_of(s, r.slot, cmd) == 'T' ? 2 : 3;
    return r;
}

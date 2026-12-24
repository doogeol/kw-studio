/* A firmware stub: functions that a module calls, the export table, and what a loader does with a module file. */
#include "fw.h"
#include <kw/kw_export.h>

KW_EXPORT_HEADER(app, "fw.h");

/* The sum of the arguments says that each one has arrived. Not inline: the firmware's own calls.c is the reference. */
int fw_1(int a) { return a + 100; }
KW_EXPORT(app, fw_1);
int fw_3(int a, int b, int c) { return a + b + c; }
KW_EXPORT(app, fw_3);
int fw_5(int a, int b, int c, int d, int e) { return a + b + c + d + e; }
KW_EXPORT(app, fw_5);
unsigned long long fw_wide(unsigned a) { return (unsigned long long)a << 32 | 0xFFFFFFFFu; }
KW_EXPORT(app, fw_wide);
int fw_count = 5;
KW_EXPORT_ATTR(app, fw_count, fw_count, "data");
const int fw_table[4] = { 40, 41, 42, 43 };
KW_EXPORT_ATTR(app, fw_table, fw_table, "data");
int fw_some(int a) { return a * 3; }
KW_EXPORT(app, fw_some);

uint32_t kw_export_find(uint32_t key)
{
    uint32_t lo = 0, hi = kw_export_count;

    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2u;

        if (kw_export_table[mid].key < key)
            lo = mid + 1u;
        else
            hi = mid;
    }
    return lo < kw_export_count && kw_export_table[lo].key == key ? (uint32_t)(uintptr_t)kw_export_table[lo].addr : 0u;
}

/* The fix-ups of an image at `image`: `count` units of 16 bits, bit 15 set for a word that holds a key, else the word
 * gets the last address added, at first that of the image. Returns 0, or the key of an import that is missing. */
uint32_t fix_up(uint32_t *image, const uint16_t *unit, uint32_t count);
uint32_t fix_up(uint32_t *image, const uint16_t *unit, uint32_t count)
{
    uint32_t cur = (uint32_t)(uintptr_t)image;

    for (; count; count--, unit++) {
        uint32_t *word = image + (*unit & 0x7FFFu), key = *word;

        if (*unit & 0x8000u) {
            cur = kw_export_find(key | 1u);
            if (cur == 0u && (key & 1u))
                return key;
            *word = cur;
        } else {
            *word += cur;
        }
    }
    return 0;
}

int test_main(void);
int test_main(void) { return 0; }       /* the start code has set up .data: the test goes on from here */

/* Helpers of the compiler that the module uses as well. */
KW_EXPORT_ATTR(libgcc, __aeabi_uidiv, __aeabi_uidiv, "nodecl");
KW_EXPORT_ATTR(libgcc, __aeabi_uidivmod, __aeabi_uidivmod, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_sqi, __gnu_thumb1_case_sqi, "nodecl");
KW_EXPORT_ATTR(libgcc, __gnu_thumb1_case_uqi, __gnu_thumb1_case_uqi, "nodecl");

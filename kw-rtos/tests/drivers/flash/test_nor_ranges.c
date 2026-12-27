/* Host test of the arithmetic of protected ranges: every printed row of the protection tables of 24 data sheets, then ranges
 * against an independent search over those rows: exact exactly when a row has it, else the smallest row that contains it.
 * 보호 범위 계산을 호스트에서 테스트한다. 데이터시트 24개의 보호 표에 인쇄된 모든 행을 확인한 뒤 독립적으로 표를 검색한 결과와
 * 각 범위를 비교한다. 정확히 일치하는 행이 있을 때만 일치로 반환하고 없으면 요청 범위를 포함하는 가장 작은 행을 반환한다. */
#include <stdio.h>
#include <string.h>
#include "flash/spi_nor_parts.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

struct row {
    const char *part;
    uint32_t rule_b, size, code, lo, hi;
};
static const struct row rows[] = {
#include "nor_sheet_rows.h"
};
#define N (sizeof rows / sizeof rows[0])
#define QUESTIONS 60000u                    /* random ranges per chip and state of the bottom bit
                                             * 칩과 bottom 비트 상태별 무작위 범위 수 */

static uint32_t rnd(void)
{
    static uint32_t s = 1u;

    s = s * 1664525u + 1013904223u;
    return s >> 8;
}

static uint32_t set[128][2], nset;

static void ask(uint32_t size, uint32_t rule_b, uint32_t bottom, uint32_t lo, uint32_t hi, uint32_t *wrong, uint32_t *exact)
{
    const uint32_t want[2] = { lo, hi };
    uint32_t got[2] = { 1u, 0u }, best = 0xFFFFFFFFu, k, is = 0;
    int code = spi_nor_bp_find(size, rule_b, bottom, want, got);

    for (k = 0; k < nset; k++) {
        if (set[k][0] > lo || set[k][1] < hi)
            continue;
        if (set[k][1] - set[k][0] < best)
            best = set[k][1] - set[k][0];
        is |= set[k][0] == lo && set[k][1] == hi;
    }
    *exact += code >= 0;
    *wrong += (code >= 0) != (is != 0u) || got[0] > lo || got[1] < hi || got[1] - got[0] != best;
}

int main(void)
{
    uint32_t i, j, k, n, r[2], chips = 0, twisted = 0, wrong = 0, exact = 0, differ = 0, sizes = 0;
    const char *part = "";

    for (i = 0; i < N; i++) {
        spi_nor_bp_range(rows[i].size, rows[i].rule_b, rows[i].code, r);
        if (r[0] == rows[i].lo && r[1] == rows[i].hi)
            continue;
        /* This sheet contradicts itself in the rows "complement, 4 KiB steps, n = 6": such codes are never written.
         * 이 데이터시트의 "보수, 4 KiB 간격, n = 6" 행들은 서로 모순된다. 해당 코드는 절대 쓰지 않는다. */
        if (strcmp(rows[i].part, "PY25Q32HB") == 0 && (rows[i].code & 0x47u) == 0x46u)
            twisted++;
        else
            differ++;
    }
    CHECK(N == 1300u && differ == 0u && twisted == 4u);
    for (i = 0; i < N; i++) {
        uint32_t size = rows[i].size, rule_b = rows[i].rule_b, b;

        if (strcmp(part, rows[i].part) == 0)
            continue;
        part = rows[i].part;
        chips++;
        sizes |= size;
        for (b = 0; b <= rule_b; b++) {                 /* rule B: the bottom bit as it is, once 0 and once 1
                                                         * 규칙 B는 bottom 비트를 그대로 둔다. 0일 때와 1일 때 각각 한 번씩
                                                         * 검사한다. */
            nset = 0;
            for (j = i; j < N && strcmp(rows[j].part, part) == 0; j++) {
                spi_nor_bp_range(size, rule_b, rows[j].code, r);
                if ((rule_b && (rows[j].code >> 4 & 1u) != b) || r[0] != rows[j].lo || r[1] != rows[j].hi)
                    continue;
                set[nset][0] = rows[j].lo;
                set[nset++][1] = rows[j].hi;
            }
            n = size >> 12;
            for (k = 0; k < QUESTIONS; k++) {
                uint32_t lo = rnd() % n, len = 1u + rnd() % (n - lo);

                if (k % 3u == 1u)
                    lo = 0;                             /* ranges at an end are the ones that chips have
                                                         * 칩이 제공하는 범위는 한쪽 끝에 붙어 있다. */
                else if (k % 3u == 2u)
                    lo = n - len;
                if ((k & 4u) != 0u)
                    len = (len + 15u) & ~15u;
                if (lo + len > n)
                    len = n - lo;
                ask(size, rule_b, b ? NOR_C_BOTTOM : 0u, lo << 12, (lo + len) << 12, &wrong, &exact);
            }
            for (k = 0; k < nset; k++)                  /* and every range of the sheet / 데이터시트의 모든 범위도 검사한다. */
                if (set[k][0] != set[k][1])
                    ask(size, rule_b, b ? NOR_C_BOTTOM : 0u, set[k][0], set[k][1], &wrong, &exact);
        }
    }
    printf("%u chips, %u exact answers\n", chips, exact);
    CHECK(chips == 24u && (sizes & 0x1C00000u) == 0x1C00000u);
    CHECK(wrong == 0u && exact > 1000u);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

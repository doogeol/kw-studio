/* Sweeps over storage requests: the numbers at which a range check breaks, and the two rules that every request has to keep.
 *
 * The claim of a sweep is a negative: no request that leaves its device ever arrives there. So it is judged at the far end. The
 * models count what no driver may send (kw_sim_violations), and the test holds a copy of the medium:
 *
 *   refused means untouched   an error of a check: the device has seen no command at all, and the medium is what it was
 *   accepted means exact      KW_OK: the medium has changed only where the request says, and no rule was broken
 *
 * Whether a request has to be refused is computed here with 64-bit numbers, not with kw/span.h, which is under test.
 *
 * A test build may lack a layer (KW_GUARD_MUT of kw/guard.h) and is then run with EXPECT FAIL. A failed check says that the test
 * has noticed; kw_sweep_verdict() ends the program in another way, which no control accepts, if
 *   DEFINES KW_SWEEP_MUTANT=1  one layer is missing, and something forbidden has got through: the others do not hold;
 *   DEFINES KW_SWEEP_MUTANT=2  all layers of a path are missing, and nothing got through: the judges are blind.
 *
 * A firmware image has the numbers only: tests/target/qemu/ranges.c.
 * 저장장치 요청을 다양하게 바꿔 가며 범위 검사가 깨지는 수치와 모든 요청이 지켜야 하는 두 규칙을 검사한다. 장치 범위를
 * 벗어나는 요청은 장치에 도달해서는 안 되므로 마지막 단계에서 판정한다. 모델은 드라이버가 보내면 안 되는 요청을
 * 세고(kw_sim_violations) 테스트는 매체 사본을 유지한다. 검사 오류로 거부된 요청은 장치에 명령이 전혀 전달되지 않고 매체도
 * 그대로여야 한다. KW_OK로 수락한 요청은 지정한 곳만 바뀌고 규칙 위반이 없어야 한다. 거부 여부는 검사 대상인 kw/span.h에
 * 의존하지 않고 여기서 64비트 수로 계산한다. 테스트 빌드에서 계층을 뺀 경우(kw/guard.h의 KW_GUARD_MUT) EXPECT FAIL로 실행한다.
 * 검사 실패는 테스트가 문제를 감지했다는 뜻이다. 다음 경우에는 대조군이 성공으로 인정하지 않는 방식으로 kw_sweep_verdict()가
 * 프로그램을 끝낸다. DEFINES KW_SWEEP_MUTANT=1은 계층 하나를 뺐는데 금지된 요청이 통과해 남은 계층이 막지 못한 경우다. DEFINES
 * KW_SWEEP_MUTANT=2는 한 경로의 계층을 모두 뺐는데도 통과한 요청이 없어 판정기가 문제를 못 본 경우다. 펌웨어 이미지는 수치만
 * 사용한다(tests/target/qemu/ranges.c). */
#ifndef KW_SWEEP_H
#define KW_SWEEP_H

#include <stdint.h>
#include <kw/kw_config.h>
#if KW_CFG_SIM_BUS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kw_sim_bus.h"
#define KW_SWEEP_FULL() (printf("kw_sweep: KW_SWEEP_MAX is too small\n"), exit(2))
#else
#define KW_SWEEP_FULL() do { } while (1)    /* the runner ends it / 실행기가 종료한다. */
#endif

#ifndef KW_SWEEP_MUTANT
#define KW_SWEEP_MUTANT 0
#endif

/* ---- the numbers -------------------------------------------------------------------------------------------------------
 * ---- 검사할 수치 */
#define KW_SWEEP_MAX 96u
struct kw_sweep_set { uint32_t n, v[KW_SWEEP_MAX]; };

static inline void kw_sweep_add(struct kw_sweep_set *s, uint64_t v)
{
    uint32_t i;

    for (i = 0; i < s->n; i++)
        if (s->v[i] == (uint32_t)v)
            return;
    if (s->n == KW_SWEEP_MAX)
        KW_SWEEP_FULL();
    s->v[s->n++] = (uint32_t)v;
}

/* The set for a limit in pieces of `unit`, modulo 2^32: both ends, the neighbours of the powers of two at which something is
 * cut off, the largest numbers.
 * 한도를 unit 단위로 나눠 2^32로 나눈 나머지 기준으로 뽑은 수치다. 양 끝, 값이 잘리는 2의 거듭제곱 주변, 가장 큰 값들을
 * 포함한다. */
static inline void kw_sweep_edges(struct kw_sweep_set *s, uint32_t limit, uint32_t unit)
{
    static const uint8_t cut[] = { 8, 9, 12, 16, 22, 24, 31 };
    const uint32_t ends[] = { 0, 1, unit - 1u, unit, unit + 1u, limit - unit, limit - 1u, limit, limit + 1u, limit + unit,
                              0x7FFFFFFFu, 0xFFFFFFFEu, 0xFFFFFFFFu };
    uint32_t i;

    s->n = 0;
    for (i = 0; i < sizeof ends / sizeof ends[0]; i++)
        kw_sweep_add(s, ends[i]);
    for (i = 0; i < sizeof cut; i++) {
        kw_sweep_add(s, (1u << cut[i]) - 1u);
        kw_sweep_add(s, 1u << cut[i]);
        kw_sweep_add(s, (1u << cut[i]) + 1u);
    }
}

/* The numbers whose product with m wraps to the start of the device, in 32 bits and in the 24 of a flash address.
 * m을 곱했을 때 32비트 또는 플래시 주소의 24비트 범위를 넘어 장치 시작 위치로 돌아오는 수들이다. */
static inline void kw_sweep_wraps(struct kw_sweep_set *s, uint32_t m)
{
    uint32_t i;

    for (i = 0; i < 3u; i++) {
        kw_sweep_add(s, (1ull << 32) / m - 1u + i);
        kw_sweep_add(s, (1u << 24) / m - 1u + i);
    }
}

/* [start, start + count) in [0, limit)?
 * [start, start + count)가 [0, limit) 안에 있는지 확인한다. */
static inline int kw_sweep_in(uint64_t start, uint64_t count, uint64_t limit) { return start + count <= limit; }

static inline uint32_t kw_sweep_rnd(uint32_t *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return *seed >> 8 ^ *seed << 13;
}

#if KW_CFG_SIM_BUS
/* ---- the judge ---------------------------------------------------------------------------------------------------------
 * ---- 판정기 */
/* The medium of the model and the test's copy of it.
 * 모델의 저장 매체와 테스트가 보관하는 사본이다. */
struct kw_sweep_medium {
    const uint8_t *is;                      /* what the device holds / 장치에 실제로 든 값 */
    uint8_t *should;                        /* what it has to hold: the test applies to it what it asks for
                                             * 장치에 있어야 할 값이다. 테스트가 요청한 동작을 사본에도 적용한다. */
    uint32_t bytes;
    const uint32_t *commands;               /* a counter of the model that every command moves, NULL: it has none
                                             * 명령마다 바뀌는 모델의 카운터다. 없으면 NULL이다. */
    uint32_t seen;                          /* its value behind the last request / 마지막 요청 직후의 값 */
    uint32_t bad;                           /* rules broken so far / 지금까지 위반한 규칙 */
};
extern uint32_t kw_sweep_harm;              /* of the program: a forbidden access that got through
                                             * 프로그램에서 금지된 접근이 통과한 경우 */
#define KW_SWEEP_MAIN uint32_t kw_sweep_harm;               /* once in a test, at file scope
                                                             * 테스트마다 파일 범위에서 한 번만 둔다. */

static inline void kw_sweep_begin(struct kw_sweep_medium *m)
{
    memcpy(m->should, m->is, m->bytes);
    m->seen = m->commands != NULL ? *m->commands : 0u;
}

/* 1: the medium is what it has to be and no model has complained. Otherwise something got through; the copy follows the medium,
 * and the count of violations is cleared, so that the sweep goes on. `whole`: compares all of a large medium.
 * 1이면 매체가 기댓값과 같고 위반을 보고한 모델이 없다. 그 외에는 무언가 통과한 것이다. 검사를 계속할 수 있도록 사본을 매체에
 * 맞추고 위반 횟수를 지운다. whole이면 큰 매체 전체를 비교한다. */
static inline int kw_sweep_accepted(struct kw_sweep_medium *m, const char *what, uint32_t a, uint32_t b, uint32_t c, int whole)
{
    int same = !whole || memcmp(m->is, m->should, m->bytes) == 0, clean = kw_sim_violations == 0u;

    m->seen = m->commands != NULL ? *m->commands : 0u;
    if (same && clean)
        return 1;
    kw_sweep_harm++;
    if (m->bad++ < 5u)
        printf("  %s 0x%x 0x%x 0x%x got through: %s\n", what, a, b, c, clean ? "the medium has changed" : kw_sim_last_violation());
    memcpy(m->should, m->is, m->bytes);
    kw_sim_violations = 0;
    return 0;
}

/* The same behind a refused request: and the device has seen no command.
 * 거부한 요청 뒤에도 같은 검사를 하고 장치가 명령을 하나도 받지 않았는지 확인한다. */
static inline int kw_sweep_refused(struct kw_sweep_medium *m, const char *what, uint32_t a, uint32_t b, uint32_t c, int whole)
{
    int silent = m->commands == NULL || *m->commands == m->seen;

    if (!silent && m->bad < 5u)
        printf("  %s 0x%x 0x%x 0x%x was refused, but the device has seen a command\n", what, a, b, c);
    return kw_sweep_accepted(m, what, a, b, c, whole || !silent) && silent;
}

/* Last call of a test, in front of its summary.
 * 테스트 요약 직전의 마지막 호출이다. */
static inline void kw_sweep_verdict(void)
{
    if (KW_SWEEP_MUTANT == 1 && kw_sweep_harm != 0u) {
        printf("kw_sweep: one layer is missing, and %u forbidden accesses got through\n", kw_sweep_harm);
        fflush(stdout);
        _Exit(3);
    }
    if (KW_SWEEP_MUTANT == 2 && kw_sweep_harm == 0u) {
        printf("kw_sweep: no layer is left, and the models have seen nothing: they are blind\n");
        fflush(stdout);
        _Exit(3);
    }
}

#endif /* KW_CFG_SIM_BUS / KW_CFG_SIM_BUS 설정 */

#endif /* KW_SWEEP_H / KW_SWEEP_H 헤더 가드 */

/* KW_CFG_LOG_KEEP: what the next run makes of the ring that it finds. The source of the log is part of this file: its memory
 * is damaged here, and after every single store a copy is taken, as if a reset had come there.
 * KW_CFG_LOG_KEEP에서 다음 실행이 기존 링을 처리하는 방식을 검사한다. 로그 소스를 이 파일에 포함해 메모리를 손상시키고 개별
 * 저장 연산 직후마다 그때 리셋된 것처럼 사본을 뜬다. */
#include <stdint.h>

static void stored(void);
#define KW_LOG_STORE(lvalue, value) ((lvalue) = (value), stored())
/* What stands for the memory of the image: texts there stay valid over a reset.
 * 이미지 메모리 역할을 하는 영역이다. 여기의 텍스트는 리셋 후에도 유효하다. */
static const char image[32] = "kept";
#define KW_LOG_IMAGE_START ((uintptr_t)image)
#define KW_LOG_IMAGE_END   ((uintptr_t)image + sizeof(image))
#include "../../../subsys/diag/kw_log.c"
#include "log_lines.h"

static struct log_ctl snap[64];
static uint32_t nsnap;
static int record;

static void stored(void)
{
    if (record && nsnap < 64u)
        snap[nsnap++] = log_ctl;
}

/* ---- the history ---------------------------------------------------------------------------------------
 * 이력 */
static struct log_seen line[64];
static uint32_t nlines;

static void take(void *ctx, const char *text, uint32_t len)
{
    (void)ctx;
    CHECK(nlines < 64u);
    line[nlines] = log_read(text, len);
    CHECK(line[nlines].type == 'H');
    nlines++;
}

/* A warm reset: what is not in the ring's memory starts at zero.
 * 웜 리셋 시 링 메모리 밖은 0부터 시작한다. */
static uint32_t restart(void)
{
    log_pending = log_drained = kw_log_level = 0;
    log_drainer = NULL;
    kw_diag_log_init();
    nlines = 0;
    CHECK(kw_log_dump(take, NULL) == nlines && nlines > 0);
    CHECK(line[nlines - 1u].n == 5 && line[nlines - 1u].v[4] == KW_LOG_FMT_BOOT && line[nlines - 1u].v[2] == kw_build_word());
    CHECK(log_ctl.lost == 0 && kw_log_level == KW_CFG_LOG_LEVEL);
    return nlines - 1u;                             /* records of the run before / 이전 실행의 기록 */
}

static void put(uint32_t seq)
{
    kw_log_write(image, (1u << 4) | (1u + seq % 7u), (uintptr_t)seq, (uintptr_t)seq, (uintptr_t)seq, (uintptr_t)seq, (uintptr_t)seq,
                 (uintptr_t)seq, (uintptr_t)seq);
}

static void clear(void)
{
    memset(&log_ctl, 0, sizeof(log_ctl));
    CHECK(restart() == 0);
}

static void test_keep_history(void)
{
    static const char elsewhere[] = "of a module";

    clear();
    put(8);
    kw_log_write(elsewhere, 1u << 4);
    kw_log_write((const char *)(KW_LOG_DICT_BASE + 16u), 1u << 4);
    CHECK(restart() == 4);
    CHECK(strcmp(line[1].text, "kept") == 0 && line[1].v[2] == 8);
    CHECK(line[2].v[2] == KW_LOG_FMT_GONE && line[3].v[2] == (uint32_t)KW_LOG_DICT_BASE + 16u);
    CHECK((uint16_t)(log_ctl.head - log_ctl.tail) == 4u);   /* only the start marker goes to the console by itself
                                                             * 시작 표시만 자동으로 콘솔에 출력된다 */
    CHECK(restart() == 5 && strcmp(line[1].text, "kept") == 0);
}

/* A reset after any store of a record finds whole records in order, up to the newest that is complete.
 * 기록을 쓰는 어떤 저장 연산 뒤에 리셋해도 마지막으로 완성된 기록까지 온전한 기록이 순서대로 남아야 한다. */
static void test_keep_cut(void)
{
    struct log_ctl was;
    uint32_t seq, i, k, n, longest = 0;

    clear();
    for (seq = 0; seq < 200u; seq++) {
        nsnap = 0;
        record = 1;
        put(seq);
        record = 0;
        was = log_ctl;
        if (nsnap > longest)
            longest = nsnap;
        CHECK(nsnap >= 4u + seq % 7u && nsnap < 64u);
        for (k = 0; k < nsnap; k++) {
            log_ctl = snap[k];
            n = restart();
            for (i = 0; i < n; i++) {
                if (line[i].text[0] == '\0' && i == 0u && line[i].v[4] == KW_LOG_FMT_BOOT)
                    continue;                               /* the marker of the first start / 첫 시동의 시작 표시 */
                CHECK(strcmp(line[i].text, "kept") == 0 && line[i].n == 3u + line[i].v[2] % 7u);
                CHECK(i + 1u == n || line[i + 1u].v[2] == line[i].v[2] + 1u);
            }
            /* All but the very first: the start marker takes the place of old ones, never of the newest.
             * 맨 처음 것을 제외한 전부다. 시작 표시는 오래된 기록을 대체하고 최신 기록은 절대 대체하지 않는다. */
            CHECK(n > 0 && (seq == 0u || line[n - 1u].v[2] == (k + 1u == nsnap ? seq : seq - 1u)));
        }
        log_ctl = was;
    }
    CHECK(longest >= 9u + 1u + 2u);                         /* records went, too / 기록도 사라졌다 */
}

static void test_keep_garbage(void)
{
    struct log_ctl good;
    uint32_t i, k;
    uint8_t *raw = (uint8_t *)&log_ctl;

    clear();
    for (i = 0; i < 40u; i++)                               /* the ring has wrapped / 링이 한 바퀴 돌았다 */
        put(i);
    good = log_ctl;
    CHECK(restart() > 0);

    log_ctl = good;
    log_ctl.magic ^= 1u;
    CHECK(restart() == 0);
    log_ctl = good;
    log_ctl.build ^= 0x100u;                                /* another image, with texts ... / 텍스트를 쓰는 다른 이미지 */
    CHECK(restart() == 0);
    clear();
    kw_log_write((const char *)(KW_LOG_DICT_BASE + 16u), 1u << 4);  /* ... or with numbers / 또는 숫자를 쓰는 경우 */
    log_ctl.build++;
    CHECK(restart() == 0);
    log_ctl = good;                                         /* a length beyond the end / 끝을 넘어서는 길이 */
    log_ctl.ring[log_ctl.oldest & LOG_MASK] |= (uintptr_t)7u << 25;
    log_ctl.head = (uint16_t)(log_ctl.oldest + 3u);
    log_ctl.tail = log_ctl.oldest;
    CHECK(restart() == 0);
    log_ctl = good;                                         /* no start of a record / 기록의 시작이 아니다 */
    log_ctl.tail = (uint16_t)(log_ctl.oldest + 1u);
    CHECK(restart() == 0);
    log_ctl = good;                                         /* more than the ring / 링보다 크다 */
    log_ctl.oldest = (uint16_t)(log_ctl.head - LOG_WORDS - 1u);
    CHECK(restart() == 0);
    for (k = 0; k < 2000u; k++) {                           /* anything: no access outside, and a ring that works
                                                             * 어떤 값이든 범위 밖에 접근하지 않고 링이 정상 동작한다 */
        for (i = 0; i < sizeof(log_ctl); i++)
            raw[i] = (uint8_t)rand();
        if (k % 2u != 0u) {
            log_ctl.magic = LOG_MAGIC;
            log_ctl.build = kw_build_word();
            log_ctl.head = (uint16_t)(log_ctl.oldest + (uint32_t)rand() % (LOG_WORDS + 1u));
            log_ctl.tail = log_ctl.head;
        }
        (void)restart();
        put(k);
        CHECK(restart() >= 1 && line[nlines - 2u].v[2] == k);
    }
}

static void overwrite(void *ctx, const char *text, uint32_t len)
{
    uint32_t i;

    take(ctx, text, len);
    if (nlines == 1u)
        for (i = 0; i < 40u; i++)
            put(i);
}

static void test_dump_overrun(void)
{
    clear();
    put(1);
    nlines = 0;
    CHECK(kw_log_dump(overwrite, NULL) == 1u);    /* the second record is gone, later ones belong to the next dump
                                                   * 두 번째 기록은 사라졌고 이후 기록은 다음 덤프에 포함된다 */
}

KW_TESTS_BEGIN
    KW_TEST(test_dump_overrun)
    KW_TEST(test_keep_history)
    KW_TEST(test_keep_cut)
    KW_TEST(test_keep_garbage)
KW_TESTS_END

/* The log (kw/log.h) and the command log.
 *
 * A record is a few words in one ring: word 0 = core << 28 | arguments << 25 | (level - 1) << 23 | low 23 bits of the tick,
 * word 1 = the format (address of the text, or a number), then the arguments. When the ring is full the oldest records go.
 * Storing takes the lock of the log only and is all that a log call does. The tick handler and the idle thread look whether
 * records wait (kw_log_kick()) and hand the output to the system work queue.
 * 로그(kw/log.h)와 log 명령이다. 기록 하나는 링 버퍼 하나에 몇 워드로 저장한다. 워드 0은 core << 28 | arguments << 25 | (level
 * - 1) << 23 | tick의 하위 23비트이며 워드 1은 형식(문자열 주소 또는 번호)이다. 그 뒤에 인자가 온다. 링이 가득 차면 가장
 * 오래된 기록부터 버린다. 로그 호출은 로그 잠금만 잡고 저장하는 것으로 끝난다. tick 핸들러와 유휴 스레드가 대기 중인 기록을
 * 확인해(kw_log_kick()) 시스템 작업 큐에 출력을 맡긴다. */
#include <stdarg.h>
#include "devicetree_generated.h"       /* KW_DT_CONSOLE, if the board has one / 보드에 콘솔이 있으면 KW_DT_CONSOLE */
#include "diag.h"
#include <kw/boot.h>
#include <kw/drv_os.h>
#include <kw/ident.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_export.h>
#include <kw/kw_work.h>
#include <kw/linker.h>
#include <kw/log.h>
#include <kw/mline.h>
#if KW_CFG_DRIVER_MODEL && defined(KW_DT_CONSOLE)
#include <kw/drivers/serial.h>
#endif

#define LOG_WORDS   (KW_CFG_LOG_RING / (uint32_t)sizeof(uintptr_t))
#define LOG_MASK    (LOG_WORDS - 1u)
#define LOG_REC_MAX 9u                              /* words of the longest record: 7 arguments
                                                     * 인자 7개의 가장 긴 기록이 차지하는 워드 수 */
#define LOG_TICKS   0x7FFFFFu                       /* the bits of the tick that a record holds / 기록에 저장하는 tick 비트 */
#define LOG_MAGIC   0x474F4C4Bu
#define LOG_LEN(w0) (2u + (((uint32_t)(w0) >> 25) & 7u))
/* A format that is a number and no address: of the dictionary, or a KW_LOG_FMT_*.
 * 주소 대신 번호로 표시한 형식이다. 사전 번호 또는 KW_LOG_FMT_*다. */
#define LOG_IS_ID(p) ((uintptr_t)(p) - KW_LOG_DICT_BASE < 0x100000u || (uintptr_t)(p) < 16u)

_Static_assert(LOG_WORDS >= LOG_REC_MAX, "the ring holds at least one record of any length");
_Static_assert(KW_CFG_NUM_CORES <= 16, "a record has 4 bits for the core");

/* Every store to the ring and its indices. Volatile: a reset between two of them must find them in the order of the source.
 * A test puts something of its own here.
 * 링과 인덱스에 대한 모든 쓰기다. 두 쓰기 사이에 리셋돼도 소스 순서대로 반영된 상태여야 하므로 volatile을 쓴다. 테스트에서는
 * 자체 동작을 여기에 넣는다. */
#ifndef KW_LOG_STORE
#define KW_LOG_STORE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#endif
/* The memory in which the texts of this image lie.
 * 이 이미지의 문자열이 있는 메모리다. */
#ifndef KW_LOG_IMAGE_START
#define KW_LOG_IMAGE_START ((uintptr_t)__kw_image_start)
#define KW_LOG_IMAGE_END   ((uintptr_t)__kw_image_end)
#endif

/* head, tail, oldest count words for ever and are used modulo the ring: where the next record goes, the first one that was
 * not output, the first one that is still there. Each is always the start of a record, and oldest <= tail <= head.
 * head, tail, oldest는 워드 수를 계속 세고 링 크기로 나눈 나머지를 위치로 사용한다. 각각 다음 기록을 쓸 곳, 아직 출력하지 않은
 * 첫 기록, 남아 있는 가장 오래된 기록이다. 모두 항상 기록 시작점을 가리키며 oldest <= tail <= head다. */
struct log_ctl {
#if KW_CFG_LOG_KEEP
    uint32_t magic, build;
#endif
    uint16_t head, tail, oldest;
    uint16_t lost;                                  /* records that went before they were output; stops at 65535
                                                     * 출력 전에 사라진 기록 수로 65535에서 멈춘다 */
    uintptr_t ring[LOG_WORDS];
};

#if KW_CFG_LOG_KEEP
static struct log_ctl log_ctl KW_RETAINED;
#else
static struct log_ctl log_ctl;
#endif
static kw_spinlock_t log_lock;                      /* protects log_ctl and who outputs or dumps. A leaf: nothing is called under it
                                                     * log_ctl과 출력 또는 덤프 담당자를 보호한다. 이 잠금을 잡은 동안에는
                                                     * 아무것도 호출하지 않는다. */
static struct kw_mline log_buf;                     /* of the one flush that runs / 유일하게 실행 중인 플러시의 값 */
static const void *log_drainer;                     /* who outputs: its thread, &log_ctl at boot, NULL nobody
                                                     * 출력 담당 스레드다. 부팅 중이면 &log_ctl, 없으면 NULL이다. */
static const void *log_dumper;                      /* the thread that reads the text of a record for kw_log_dump()
                                                     * kw_log_dump()에서 기록의 문자열을 읽는 스레드 */
static uint8_t log_drained, log_dumped;             /* count the records whose text the flush, a dump does not read any more
                                                     * 플러시와 덤프에서 더 이상 문자열을 읽지 않는 기록 수를 센다 */
static uint8_t log_pending;                         /* a record waits; only a flush that leaves the ring empty clears it
                                                     * 대기 기록이 있다. 플러시 후 링이 비었을 때만 지운다. */
#if KW_CFG_WORKQ
static uint8_t log_kicked;                          /* the flush is on its way through the work queue
                                                     * 플러시가 작업 큐를 거쳐 진행 중이다 */
static kw_work_t log_work;
#endif
uint8_t kw_log_level;

/* ---- the ring; the caller holds the lock -------------------------------------------------------------
 * 링 버퍼는 호출자가 잠금을 잡고 다룬다 */
static void log_put(struct log_ctl *c, const uintptr_t *rec, uint32_t need)
{
    uint32_t i;

    while ((uint32_t)(uint16_t)(c->head - c->oldest) + need > LOG_WORDS) {
        uint32_t n = LOG_LEN(c->ring[c->oldest & LOG_MASK]);

        if (c->oldest == c->tail) {                 /* it was never output / 한 번도 출력되지 않았다 */
            KW_LOG_STORE(c->tail, (uint16_t)(c->tail + n));
            if (c->lost != 0xFFFFu)
                KW_LOG_STORE(c->lost, (uint16_t)(c->lost + 1u));
        }
        KW_LOG_STORE(c->oldest, (uint16_t)(c->oldest + n));
    }
    for (i = 0; i < need; i++)
        KW_LOG_STORE(c->ring[(c->head + i) & LOG_MASK], rec[i]);
    KW_LOG_STORE(c->head, (uint16_t)(c->head + need));      /* last: a reset before it leaves a ring of whole records
                                                             * 마지막에 처리한다. 그 전에 리셋돼도 링에는 완전한 기록만 남는다. */
}

/* Copies the record at *pos and moves *pos behind it. Returns its words, 0 if there is none. If *pos has been overwritten the
 * oldest record is the next one.
 * *pos의 기록을 복사해 *pos를 그 뒤로 옮긴다. 기록의 워드 수를 반환하고 기록이 없으면 0이다. *pos가 덮어써졌으면 가장 오래된
 * 기록이 다음 차례다. */
static uint32_t log_take(const struct log_ctl *c, uint16_t *pos, uintptr_t *rec)
{
    uint32_t n, i;

    if ((uint16_t)(c->head - *pos) > (uint16_t)(c->head - c->oldest))
        *pos = c->oldest;
    if (*pos == c->head)
        return 0u;
    n = LOG_LEN(c->ring[*pos & LOG_MASK]);
    for (i = 0; i < n; i++)
        rec[i] = c->ring[(*pos + i) & LOG_MASK];
    *pos = (uint16_t)(*pos + n);
    return n;
}

#if KW_CFG_LOG_KEEP || KW_CFG_MODULES
/* Goes over all records. A format that is an address inside [lo, hi), or with keep_inside one outside of it, becomes
 * KW_LOG_FMT_GONE. Returns 0 if this is no ring of whole records.
 * 모든 기록을 순회한다. 형식이 [lo, hi) 안의 주소이면 KW_LOG_FMT_GONE으로 바꾼다. keep_inside이면 반대로 범위 밖의 주소를
 * 바꾼다. 링에 완전한 기록만 들어 있지 않으면 0을 반환한다. */
static int log_walk(struct log_ctl *c, uintptr_t lo, uintptr_t hi, int keep_inside)
{
    uint32_t left = (uint16_t)(c->head - c->oldest), n;
    uint16_t pos = c->oldest;
    int tail_seen = c->tail == c->head;

    if (left > LOG_WORDS)
        return 0;
    while (left != 0u) {
        uintptr_t *fmt = &c->ring[(pos + 1u) & LOG_MASK];

        tail_seen |= pos == c->tail;
        n = LOG_LEN(c->ring[pos & LOG_MASK]);
        if (n > left)
            return 0;
        if (!LOG_IS_ID(*fmt) && (*fmt - lo < hi - lo) != keep_inside)
            KW_LOG_STORE(*fmt, KW_LOG_FMT_GONE);
        pos = (uint16_t)(pos + n);
        left -= n;
    }
    return tail_seen;
}
#endif

/* ---- storing ----------------------------------------------------------------------------------------
 * 저장 */
void kw_log_write(const char *fmt, uint32_t meta, ...)
{
    uintptr_t rec[LOG_REC_MAX];
    uint32_t level = meta >> 4, nargs = meta & 7u, i, key;
    va_list ap;

    if (level > kw_log_level)
        return;
    va_start(ap, meta);
    for (i = 0; i < nargs; i++)
        rec[2u + i] = va_arg(ap, uintptr_t);
    va_end(ap);
    rec[1] = (uintptr_t)fmt;
    rec[0] = (nargs << 25) | ((level - 1u) << 23) | ((uint32_t)kw_tick_get() & LOG_TICKS);
    key = kw_spin_lock(&log_lock);
    rec[0] |= (uintptr_t)kw_core_id() << 28;
    log_put(&log_ctl, rec, 2u + nargs);
    log_pending = 1;
    kw_spin_unlock(&log_lock, key);
#if KW_CFG_LOG_SYNC
    if (kw_drv_can_block())
        (void)kw_log_flush();
#endif
}

/* ---- output -----------------------------------------------------------------------------------------
 * 출력 */
__attribute__((weak)) void kw_log_output(const char *line, uint32_t len)
{
#if KW_CFG_DRIVER_MODEL && defined(KW_DT_CONSOLE)
    (void)kw_serial_write_atomic(KW_DT_CONSOLE, line, len);
#else
    (void)line;
    (void)len;
#endif
}

__attribute__((weak)) int kw_log_can_output(void)
{
#if KW_CFG_DRIVER_MODEL && defined(KW_DT_CONSOLE)
    return kw_dev_is_ready(KW_DT_CONSOLE);
#else
    return 0;
#endif
}

/* The line of a record. L carries the whole tick, which is right for a record younger than 2^23 ticks. H may show a record of
 * the run before, whose clock is gone, so it carries the bits as they are stored.
 * 기록 한 줄을 만든다. L에는 전체 tick을 넣으며 2^23 tick보다 최근의 기록이면 정확하다. H에는 시계가 이미 사라진 이전 실행의
 * 기록이 나올 수 있어 저장된 비트를 그대로 넣는다. */
static uint32_t log_line(struct kw_mline *m, char type, const uintptr_t *rec)
{
    uint32_t w0 = (uint32_t)rec[0], n = LOG_LEN(w0), now = (uint32_t)kw_tick_get(), i;

    kw_mline_begin(m, type);
    kw_mline_hex(m, type == 'H' ? w0 & LOG_TICKS : now - ((now - w0) & LOG_TICKS));
    kw_mline_hex(m, ((w0 >> 28) << 4) | (((w0 >> 23) & 3u) + 1u));
    for (i = 2; i < n; i++)
        kw_mline_hex(m, (uint32_t)rec[i]);
    if (LOG_IS_ID(rec[1]))
        kw_mline_hex(m, (uint32_t)rec[1]);
    else
        kw_mline_str(m, (const char *)rec[1], 0xFFFFu);
    return kw_mline_end(m);
}

uint32_t kw_log_flush(void)
{
    struct log_ctl *c = &log_ctl;
    uintptr_t rec[LOG_REC_MAX];
    uint32_t key, lost, got, done = 0;
    uint16_t end;

    if (!kw_log_can_output())
        return 0u;                                  /* log_pending stays set: the next kick tries again
                                                     * log_pending은 그대로 두고 다음 요청에서 다시 시도한다 */
    key = kw_spin_lock(&log_lock);
    got = log_drainer != NULL;
    if (!got) {
        log_drainer = kw_thread_self();
        if (log_drainer == NULL)
            log_drainer = c;
    }
    end = c->head;
    kw_spin_unlock(&log_lock, key);
    if (got)
        return 0u;
    for (;;) {
        key = kw_spin_lock(&log_lock);
        /* Not what comes during the output, or whoever logs faster than the console takes it would hold this thread, and
         * with it the work queue, for ever: kw_log_kick() asks for the next run. Without a work queue nobody would.
         * 출력 도중 들어온 기록은 제외한다. 그렇지 않으면 콘솔보다 빠르게 기록하는 쪽이 이 스레드와 작업 큐를 영원히 붙잡을 수
         * 있다. kw_log_kick()이 다음 실행을 요청한다. 작업 큐가 없으면 아무도 요청하지 않는다. */
        got = !KW_CFG_WORKQ || done == 0u || (int16_t)(uint16_t)(end - c->tail) > 0 ? log_take(c, &c->tail, rec) : 0u;
        lost = c->lost;
        if (got == 0u) {                            /* here, in one piece: a record stored after it sets log_pending again
                                                     * 여기서 한 번에 처리한다. 그 뒤에 저장된 기록이 log_pending을 다시
                                                     * 설정한다. */
            log_pending = c->tail != c->head;
            log_drainer = NULL;
        } else {
            c->lost = 0;
        }
        kw_spin_unlock(&log_lock, key);
        if (got == 0u)
            return done;                            /* if some were lost a younger one is there, and the next run reports them
                                                     * 일부가 사라졌다면 더 최근 기록이 있으며 다음 실행에서 유실을 보고한다 */
        if (lost != 0u) {
            kw_mline_begin(&log_buf, 'O');
            kw_mline_hex(&log_buf, lost);
            kw_log_output(log_buf.buf, kw_mline_end(&log_buf));
        }
        kw_log_output(log_buf.buf, log_line(&log_buf, 'L', rec));
        log_drained++;
        done++;
    }
}

#if KW_CFG_WORKQ
static void log_work_run(kw_work_t *w)
{
    (void)w;
    log_kicked = 0;                                 /* first: a record that comes from here on may ask for the next run
                                                     * 먼저 처리한다. 이제부터 들어오는 기록은 다음 실행을 요청할 수 있다. */
    (void)kw_log_flush();
}
#endif

void kw_log_kick(void)
{
#if KW_CFG_WORKQ
    /* The work queue may start later than the kernel; its start throws away what is in it.
     * 작업 큐가 커널보다 늦게 시작할 수 있다. 큐가 시작되면 기존 내용은 사라진다. */
    if (log_pending && !log_kicked && kw_sys_workq.thread.entry != NULL && kw_log_can_output()) {
        log_kicked = 1;
        (void)kw_work_submit(&kw_sys_workq, &log_work);
    }
#endif
}

uint32_t kw_log_dump(void (*out)(void *ctx, const char *line, uint32_t len), void *ctx)
{
    struct kw_mline m;
    uintptr_t rec[LOG_REC_MAX];
    uint32_t key = kw_spin_lock(&log_lock), got, busy, len, lines = 0;
    uint16_t pos = log_ctl.oldest, end = log_ctl.head;      /* not what comes during the output, which may never end
                                                             * 출력 중 들어온 기록은 제외한다. 포함하면 끝나지 않을 수 있다. */

    kw_spin_unlock(&log_lock, key);
    while ((int16_t)(uint16_t)(end - pos) > 0) {
        key = kw_spin_lock(&log_lock);
        busy = log_dumper != NULL;                  /* one at a time, for as long as a line takes: the purge waits for one
                                                     * 한 줄을 처리하는 동안 한 번에 하나만 허용한다. 정리할 때 한 줄만
                                                     * 기다린다. */
        got = busy ? 0u : log_take(&log_ctl, &pos, rec);
        if ((int16_t)(uint16_t)(end - pos) < 0)
            got = 0u;                               /* all that were left have been overwritten: this one is younger
                                                     * 남아 있던 기록이 모두 덮어써졌으므로 이것은 더 최근 기록이다 */
        if (got != 0u)
            log_dumper = kw_thread_self();
        kw_spin_unlock(&log_lock, key);
        if (busy) {
            (void)kw_thread_sleep(1);
            continue;
        }
        if (got == 0u)
            break;
        len = log_line(&m, 'H', rec);
        key = kw_spin_lock(&log_lock);
        log_dumper = NULL;
        log_dumped++;
        kw_spin_unlock(&log_lock, key);
        out(ctx, m.buf, len);
        lines++;
    }
    return lines;
}

void kw_log_thread_gone(const void *thread)
{
    uint32_t key = kw_spin_lock(&log_lock);

    if (log_drainer == thread)
        log_drainer = NULL;
    if (log_dumper == thread)
        log_dumper = NULL;
    kw_spin_unlock(&log_lock, key);
}

#if KW_CFG_MODULES
void kw_log_purge_range(uintptr_t lo, uintptr_t hi)
{
    uint32_t key = kw_spin_lock(&log_lock);
    uint8_t drained = log_drained, dumped = log_dumped;

    (void)log_walk(&log_ctl, lo, hi, 0);
    kw_spin_unlock(&log_lock, key);
    /* The record that a flush or a dump had taken before the walk may lie in the range; every later one is marked. Without a
     * limit, for the text must not go while somebody reads it; a reader that is ended gives its place back.
     * 순회 전에 플러시나 덤프가 가져간 기록은 해당 범위에 있을 수 있다. 이후의 기록은 모두 표시된다. 읽는 동안 문자열이
     * 사라지면 안 되므로 제한 없이 기다린다. 읽는 스레드가 종료되면 자리를 반납한다. */
    while ((log_drainer != NULL && log_drained == drained) || (log_dumper != NULL && log_dumped == dumped))
        (void)kw_thread_sleep(1);
}
#endif

/* ---- start ------------------------------------------------------------------------------------------
 * 시작 */
#if KW_CFG_LOG_KEEP
void kw_diag_log_sync(void) { kw_arch_dcache_clean(&log_ctl, sizeof(log_ctl)); }

/* Only the image that has written a ring can read it: another one has it elsewhere, and other texts at its numbers.
 * 링을 쓴 이미지만 읽을 수 있다. 다른 이미지는 링 위치가 다르고 같은 번호에 다른 문자열이 있다. */
static void log_adopt(struct log_ctl *c)
{
    if (c->magic != LOG_MAGIC || c->build != kw_build_word() || !log_walk(c, KW_LOG_IMAGE_START, KW_LOG_IMAGE_END, 1)) {
        KW_LOG_STORE(c->magic, 0u);                 /* a reset in between finds no valid ring
                                                     * 도중에 리셋되면 유효한 링이 없다 */
        c->oldest = c->head = 0;
        c->build = kw_build_word();
    }
    c->tail = c->head;                              /* history: a line L would show it with the clock of this run
                                                     * 이전 기록이다. L 행으로 표시하면 이번 실행의 시계를 쓰게 된다. */
    c->lost = 0;
    KW_LOG_STORE(c->magic, LOG_MAGIC);
}
#endif

void kw_diag_log_init(void)
{
    const struct kw_boot_info *info = kw_boot_info();
    uintptr_t rec[4] = { (2u << 25) | ((KW_LOG_INF_LEVEL - 1u) << 23), KW_LOG_FMT_BOOT, kw_build_word(), 0 };

    rec[3] = info != NULL ? info->reset : (uint32_t)KW_BOOT_RESET_UNKNOWN;
#if KW_CFG_LOG_KEEP
    log_adopt(&log_ctl);
#endif
#if KW_CFG_WORKQ
    kw_work_init(&log_work, log_work_run);
#endif
    log_put(&log_ctl, rec, 4u);
    log_pending = 1;
    kw_log_level = KW_CFG_LOG_LEVEL;                /* until here every call returns at its first test
                                                     * 여기까지는 모든 호출이 첫 검사에서 반환한다 */
}

/* ---- the command ------------------------------------------------------------------------------------
 * 명령 */
#if KW_CFG_DIAG_SHELL
static void log_to_shell(void *ctx, const char *line, uint32_t len) { kw_shell_write(ctx, line, len); }

/* log: the history. log N: the run-time level, at most what is compiled in.
 * log는 이력을 표시한다. log N은 런타임 수준을 설정하며 빌드에 포함된 수준까지만 올릴 수 있다. */
int kw_diag_cmd_log(kw_shell_t *sh, int argc, char **argv)
{
    uint32_t level;

    if (argc < 2) {
        (void)kw_log_dump(log_to_shell, sh);
        return KW_OK;
    }
    level = (uint32_t)(uint8_t)argv[1][0] - '0';
    if (argc > 2 || level > KW_CFG_LOG_LEVEL || argv[1][1] != '\0')
        return KW_EINVAL;
    kw_log_level = (uint8_t)level;
    return KW_OK;
}
#endif

/* ---- for loadable modules ---------------------------------------------------------------------------
 * 동적 모듈용 */
KW_EXPORT(diag, kw_log_write);
KW_EXPORT_HEADER(diag, "kw/log.h");
KW_EXPORT_RULE(diag, "const " KW_EXPORT_CODES " KW_LOG_ERR_LEVEL KW_LOG_WRN_LEVEL KW_LOG_INF_LEVEL KW_LOG_DBG_LEVEL");

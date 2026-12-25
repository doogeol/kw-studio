/* The log (kw/log.h) and the command log.
 *
 * A record is a few words in one ring: word 0 = core << 28 | arguments << 25 | (level - 1) << 23 | low 23 bits of the tick,
 * word 1 = the format (address of the text, or a number), then the arguments. When the ring is full the oldest records go.
 * Storing takes the lock of the log only and is all that a log call does. The tick handler and the idle thread look whether
 * records wait (kw_log_kick()) and hand the output to the system work queue. */
#include <stdarg.h>
#include "devicetree_generated.h"       /* KW_DT_CONSOLE, if the board has one */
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
#define LOG_REC_MAX 9u                              /* words of the longest record: 7 arguments */
#define LOG_TICKS   0x7FFFFFu                       /* the bits of the tick that a record holds */
#define LOG_MAGIC   0x474F4C4Bu
#define LOG_LEN(w0) (2u + (((uint32_t)(w0) >> 25) & 7u))
/* A format that is a number and no address: of the dictionary, or a KW_LOG_FMT_*. */
#define LOG_IS_ID(p) ((uintptr_t)(p) - KW_LOG_DICT_BASE < 0x100000u || (uintptr_t)(p) < 16u)

_Static_assert(LOG_WORDS >= LOG_REC_MAX, "the ring holds at least one record of any length");
_Static_assert(KW_CFG_NUM_CORES <= 16, "a record has 4 bits for the core");

/* Every store to the ring and its indices. Volatile: a reset between two of them must find them in the order of the source.
 * A test puts something of its own here. */
#ifndef KW_LOG_STORE
#define KW_LOG_STORE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#endif
/* The memory in which the texts of this image lie. */
#ifndef KW_LOG_IMAGE_START
#define KW_LOG_IMAGE_START ((uintptr_t)__kw_image_start)
#define KW_LOG_IMAGE_END   ((uintptr_t)__kw_image_end)
#endif

/* head, tail, oldest count words for ever and are used modulo the ring: where the next record goes, the first one that was
 * not output, the first one that is still there. Each is always the start of a record, and oldest <= tail <= head. */
struct log_ctl {
#if KW_CFG_LOG_KEEP
    uint32_t magic, build;
#endif
    uint16_t head, tail, oldest;
    uint16_t lost;                                  /* records that went before they were output; stops at 65535 */
    uintptr_t ring[LOG_WORDS];
};

#if KW_CFG_LOG_KEEP
static struct log_ctl log_ctl KW_RETAINED;
#else
static struct log_ctl log_ctl;
#endif
static kw_spinlock_t log_lock;                      /* protects log_ctl and who outputs or dumps. A leaf: nothing is called under it */
static struct kw_mline log_buf;                     /* of the one flush that runs */
static const void *log_drainer;                     /* who outputs: its thread, &log_ctl at boot, NULL nobody */
static const void *log_dumper;                      /* the thread that reads the text of a record for kw_log_dump() */
static uint8_t log_drained, log_dumped;             /* count the records whose text the flush, a dump does not read any more */
static uint8_t log_pending;                         /* a record waits; only a flush that leaves the ring empty clears it */
#if KW_CFG_WORKQ
static uint8_t log_kicked;                          /* the flush is on its way through the work queue */
static kw_work_t log_work;
#endif
uint8_t kw_log_level;

/* ---- the ring; the caller holds the lock ------------------------------------------------------------- */
static void log_put(struct log_ctl *c, const uintptr_t *rec, uint32_t need)
{
    uint32_t i;

    while ((uint32_t)(uint16_t)(c->head - c->oldest) + need > LOG_WORDS) {
        uint32_t n = LOG_LEN(c->ring[c->oldest & LOG_MASK]);

        if (c->oldest == c->tail) {                 /* it was never output */
            KW_LOG_STORE(c->tail, (uint16_t)(c->tail + n));
            if (c->lost != 0xFFFFu)
                KW_LOG_STORE(c->lost, (uint16_t)(c->lost + 1u));
        }
        KW_LOG_STORE(c->oldest, (uint16_t)(c->oldest + n));
    }
    for (i = 0; i < need; i++)
        KW_LOG_STORE(c->ring[(c->head + i) & LOG_MASK], rec[i]);
    KW_LOG_STORE(c->head, (uint16_t)(c->head + need));      /* last: a reset before it leaves a ring of whole records */
}

/* Copies the record at *pos and moves *pos behind it. Returns its words, 0 if there is none. If *pos has been overwritten the
 * oldest record is the next one. */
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
 * KW_LOG_FMT_GONE. Returns 0 if this is no ring of whole records. */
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

/* ---- storing ---------------------------------------------------------------------------------------- */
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

/* ---- output ----------------------------------------------------------------------------------------- */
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
 * the run before, whose clock is gone, so it carries the bits as they are stored. */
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
        return 0u;                                  /* log_pending stays set: the next kick tries again */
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
         * with it the work queue, for ever: kw_log_kick() asks for the next run. Without a work queue nobody would. */
        got = !KW_CFG_WORKQ || done == 0u || (int16_t)(uint16_t)(end - c->tail) > 0 ? log_take(c, &c->tail, rec) : 0u;
        lost = c->lost;
        if (got == 0u) {                            /* here, in one piece: a record stored after it sets log_pending again */
            log_pending = c->tail != c->head;
            log_drainer = NULL;
        } else {
            c->lost = 0;
        }
        kw_spin_unlock(&log_lock, key);
        if (got == 0u)
            return done;                            /* if some were lost a younger one is there, and the next run reports them */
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
    log_kicked = 0;                                 /* first: a record that comes from here on may ask for the next run */
    (void)kw_log_flush();
}
#endif

void kw_log_kick(void)
{
#if KW_CFG_WORKQ
    /* The work queue may start later than the kernel; its start throws away what is in it. */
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
    uint16_t pos = log_ctl.oldest, end = log_ctl.head;      /* not what comes during the output, which may never end */

    kw_spin_unlock(&log_lock, key);
    while ((int16_t)(uint16_t)(end - pos) > 0) {
        key = kw_spin_lock(&log_lock);
        busy = log_dumper != NULL;                  /* one at a time, for as long as a line takes: the purge waits for one */
        got = busy ? 0u : log_take(&log_ctl, &pos, rec);
        if ((int16_t)(uint16_t)(end - pos) < 0)
            got = 0u;                               /* all that were left have been overwritten: this one is younger */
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
     * limit, for the text must not go while somebody reads it; a reader that is ended gives its place back. */
    while ((log_drainer != NULL && log_drained == drained) || (log_dumper != NULL && log_dumped == dumped))
        (void)kw_thread_sleep(1);
}
#endif

/* ---- start ------------------------------------------------------------------------------------------ */
#if KW_CFG_LOG_KEEP
void kw_diag_log_sync(void) { kw_arch_dcache_clean(&log_ctl, sizeof(log_ctl)); }

/* Only the image that has written a ring can read it: another one has it elsewhere, and other texts at its numbers. */
static void log_adopt(struct log_ctl *c)
{
    if (c->magic != LOG_MAGIC || c->build != kw_build_word() || !log_walk(c, KW_LOG_IMAGE_START, KW_LOG_IMAGE_END, 1)) {
        KW_LOG_STORE(c->magic, 0u);                 /* a reset in between finds no valid ring */
        c->oldest = c->head = 0;
        c->build = kw_build_word();
    }
    c->tail = c->head;                              /* history: a line L would show it with the clock of this run */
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
    kw_log_level = KW_CFG_LOG_LEVEL;                /* until here every call returns at its first test */
}

/* ---- the command ------------------------------------------------------------------------------------ */
#if KW_CFG_DIAG_SHELL
static void log_to_shell(void *ctx, const char *line, uint32_t len) { kw_shell_write(ctx, line, len); }

/* log: the history. log N: the run-time level, at most what is compiled in. */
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

/* ---- for loadable modules --------------------------------------------------------------------------- */
KW_EXPORT(diag, kw_log_write);
KW_EXPORT_HEADER(diag, "kw/log.h");
KW_EXPORT_RULE(diag, "const " KW_EXPORT_CODES " KW_LOG_ERR_LEVEL KW_LOG_WRN_LEVEL KW_LOG_INF_LEVEL KW_LOG_DBG_LEVEL");

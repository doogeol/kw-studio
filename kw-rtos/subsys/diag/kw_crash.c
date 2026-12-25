/* The crash record (kw/crash.h) and the command crash.
 *
 * What runs in a fault handler takes no lock, uses no atomic operation and reads no device: the fault may have hit the holder
 * of any lock. The kernel's lock guard, a trap while a storage driver works and a second core that faults at the same moment
 * all end here. */
#include <string.h>
#include "diag.h"
#include <kw/boot.h>
#include <kw/crash.h>
#include <kw/crc.h>
#include <kw/ident.h>
#include <kw/kw_arch.h>
#include <kw/kw_atomic.h>
#include <kw/kw_version.h>
#include <kw/mline.h>
#include <kw/recovery.h>
#include <kw/reg.h>
#if KW_CFG_MODULES
#include <kw/kw_module.h>
#endif
#if KW_CFG_CRASH_SAVE
#include <kw/storage.h>
#ifndef KW_DT_PART_CRASH_INDEX
#error "KW_CFG_CRASH_SAVE=1 needs a partition with the label \"crash\" in the devicetree"
#endif
#endif

#ifdef KW_DT_DATA_RAM_BASE
#define IN_DATA_RAM(a) ((a) - (uint32_t)KW_DT_DATA_RAM_BASE < (uint32_t)KW_DT_DATA_RAM_SIZE)
#else       /* no devicetree: a host program, or objects that are compiled and never linked. A record has no stack words */
#define KW_DT_DATA_RAM_BASE 0u
#define KW_DT_DATA_RAM_SIZE 0u
#define IN_DATA_RAM(a) 0
#endif

#if defined(__riscv)
#define ARCH 2u
#elif defined(__arm__)
#define ARCH 1u
#else
#define ARCH 127u
#endif
#define AREA  ((uint8_t *)(KW_CRASH_TOP - KW_CFG_CRASH_SIZE))
#define TAIL  ((struct kw_crash_tail *)(KW_CRASH_TOP - sizeof(struct kw_crash_tail)))
#define NREGS 14u
/* 32-bit words for registers and stack. */
#define ROOM  ((KW_CFG_CRASH_SIZE - sizeof(struct kw_crash_tail) - sizeof(struct kw_crash_head)) / 4u)
/* To RAM: a reset drops what only a data cache has. */
#define SYNC() kw_arch_dcache_clean(AREA, KW_CFG_CRASH_SIZE)

_Static_assert(sizeof(struct kw_crash_head) == 52 && sizeof(struct kw_crash_tail) == 16, "every image of a chip and the tools read this layout");
_Static_assert(offsetof(kw_fault_info_t, thread) == NREGS * sizeof(uint32_t), "the registers of a record are the words in front of it");
_Static_assert(ROOM >= NREGS && ROOM - NREGS <= 255u, "registers fit, and the number of stack words is a byte");

/* Who may write the area, one entry for each core: see claim(). */
enum { UNDECIDED, LOST, OWNER };
static volatile uint8_t claims[KW_CFG_NUM_CORES];   /* 1: this core wants the area or has it */
static volatile uint8_t verdict[KW_CFG_NUM_CORES];
static volatile uint8_t writing[KW_CFG_NUM_CORES];  /* 1: from its claim until the action is noted: see wait_for_others() */
#if KW_CFG_CRASH_SAVE
static volatile uint8_t saving;                     /* 1: no record was sealed since kw_crash_sync() looked at RAM */
#endif
static uint8_t sealed;                              /* this run has written a record */
static uint8_t counted;                             /* this run stands in the ledger as an abnormal one */
static uint8_t starts;                              /* with `counted`: what the ledger said before; it stops at 255 */

/* ---- the ledger ------------------------------------------------------------------------------------- */
static int ledger_ok(uint32_t v)
{
    return v >> 24 == 0x4Bu && (((v >> 16) + (v >> 8) + v) & 0xFFu) == 0xFFu;
}

static uint32_t ledger_age(void)
{
    uint32_t v = TAIL->ledger;

    return ledger_ok(v) ? (v >> 16) & 0x7Fu : 127u;
}

static void ledger_set(uint32_t n, uint32_t is_counted, uint32_t age)
{
    uint32_t mid;

    if (n > 255u)
        n = 255u;
    if (age > 127u)
        age = 127u;
    mid = is_counted << 7 | age;
    TAIL->ledger = 0x4B000000u | mid << 16 | n << 8 | (~(mid + n) & 0xFFu);
    SYNC();
}

uint32_t kw_crash_resets(void)
{
    uint32_t v = TAIL->ledger;

    return ledger_ok(v) ? (v >> 8) & 0xFFu : 0u;
}

uint32_t kw_diag_crash_starts(void) { return counted ? starts : kw_crash_resets(); }

uint32_t kw_crash_boot(uint32_t abnormal_reset)
{
    uint32_t v = TAIL->ledger, n = kw_crash_resets(), age = 0u;

    if (!ledger_ok(v) || (v & 1u << 23) == 0u)      /* a crash that was recorded has been counted there and then */
        n = abnormal_reset ? n + 1u : 0u;
    if (kw_crash_get(NULL) != NULL)
        age = ledger_age() + 1u;
    ledger_set(n, 0u, age);
    return kw_crash_resets();
}

void kw_crash_healthy(void)
{
    ledger_set(0u, 0u, ledger_age());
    counted = 0;
}

void kw_diag_crash_init(void)
{
    const struct kw_boot_info *b = kw_boot_info();

    (void)kw_crash_boot(b != NULL && (b->reset == KW_BOOT_RESET_WATCHDOG || b->reset == KW_BOOT_RESET_LOCKUP));
}

/* ---- the record ------------------------------------------------------------------------------------- */
/* The record whose tail ends at `top`, of at most `max` bytes: in RAM, or in a copy of the area. */
static const struct kw_crash_head *record_below(uintptr_t top, uint32_t max, uint32_t *size)
{
    const struct kw_crash_tail *t = (const struct kw_crash_tail *)(top - sizeof(struct kw_crash_tail));
    uint32_t n = t->size;
    const uint8_t *start;

    if ((t->magic != KW_CRASH_NEW && t->magic != KW_CRASH_SAVED) || t->format != 1u || n < KW_CRASH_MIN || n > max || (n & 3u) != 0u)
        return NULL;
    start = (const uint8_t *)(top - sizeof(t->ledger) - n);
    if (kw_crc32(0u, start, n - 8u) != t->crc)      /* up to the CRC itself */
        return NULL;
    if (size != NULL)
        *size = n;
    return (const struct kw_crash_head *)(const void *)start;
}

const struct kw_crash_head *kw_crash_get(uint32_t *size)
{
    return record_below(KW_CRASH_TOP, KW_CRASH_MAX, size);
}

/* The magic is the last store, so a record that was cut off is none. The log goes to RAM with it: its last lines tell what led
 * to the crash, and the reset may be one that the firmware does not make. */
static void seal(void)
{
    struct kw_crash_tail *t = TAIL;

    t->size = KW_CFG_CRASH_SIZE - sizeof(t->ledger);
    t->format = 1;
    t->arch = ARCH;
    t->crc = kw_crc32(0u, AREA, KW_CFG_CRASH_SIZE - 12u);
#if KW_CFG_CRASH_SAVE
    saving = 0;                     /* before the magic: see kw_crash_sync() */
    kw_smp_mb();
#endif
    kw_barrier();
    t->magic = KW_CRASH_NEW;
    kw_barrier();
    SYNC();
    kw_diag_log_sync();
    sealed = 1;
}

/* Returns 1 when this core owns the area. Plain loads and stores and barriers. Of two cores that claim at the same moment
 * each sees the other, and the higher one gives way. A higher core that owns the area has looked before the claim of the lower
 * one was visible; so the lower one waits for its verdict, for a limited time: a core that dies before its verdict has lost. */
static int claim(uint32_t me)
{
    uint32_t j, spin;

    if (claims[me])                 /* a fault inside the capture, or the record that ends this run stands */
        return 0;
    verdict[me] = UNDECIDED;
    writing[me] = 1;
    kw_smp_mb();                    /* whoever sees the claim does not see an old verdict */
    claims[me] = 1;
    kw_smp_mb();                    /* the claim is visible before the look at the others */
    for (j = 0; KW_CFG_NUM_CORES > 1 && j < KW_CFG_NUM_CORES; j++) {    /* one core: gcc sees that no index is wrong */
        if (j == me || !claims[j])
            continue;
        for (spin = 0; j > me && verdict[j] == UNDECIDED && spin < 1000u; spin++)
            kw_arch_cpu_relax();
        if (j < me || verdict[j] == OWNER) {
            verdict[me] = LOST;
            claims[me] = 0;
            writing[me] = 0;
            return 0;
        }
    }
    kw_smp_mb();                    /* what an earlier owner wrote is there */
    verdict[me] = OWNER;
    return 1;
}

static struct kw_crash_head *open_record(uint32_t cause, uint32_t code, const kw_thread_t *t, const char *name)
{
    struct kw_crash_head *h = (struct kw_crash_head *)(void *)AREA;
    const struct kw_boot_info *b = kw_boot_info();
    uint32_t i, me = kw_core_id();

    if (!claim(me))
        return NULL;
    TAIL->magic = 0;                /* no record until seal() */
    kw_barrier();
    memset(h, 0, KW_CFG_CRASH_SIZE - sizeof(struct kw_crash_tail));
    memcpy(h->build_id, kw_build_id(), sizeof(h->build_id));
    h->kw_version = KW_VERSION_NUMBER;
    h->image_version = KW_CFG_BOOT_VERSION;
    h->time = (uint32_t)(kw_arch_time_us() >> 10);
    h->thread = (uint32_t)(uintptr_t)t;
    if (name == NULL && t != NULL)
        name = t->name;
    for (i = 0; name != NULL && i < sizeof(h->name) - 1u && name[i] != '\0'; i++)
        h->name[i] = name[i];
    h->cause = (uint8_t)cause;
    h->code = (uint8_t)code;
    h->core = (uint8_t)me;
    if (b != NULL && (b->fw_how == KW_BOOT_HOW_TRIAL || b->bl1_how == KW_BOOT_HOW_TRIAL))
        h->flags = KW_CRASH_F_TRIAL;
    if (sealed)
        h->flags |= KW_CRASH_F_LATER;
    h->action = 0xFF;
    h->resets = starts = (uint8_t)kw_diag_crash_starts();   /* a run counts once, however many records it writes */
    counted = 1;
    ledger_set(h->resets + 1u, 1u, 0u);                     /* now: the next start must not count this crash again */
    return h;
}

void kw_crash_capture_fault(const kw_fault_info_t *f)
{
    uint32_t cause = f->recoverable && f->frame_valid ? KW_CRASH_FAULT : KW_CRASH_FAULT_FATAL, n = 0, sp = f->sp;
    struct kw_crash_head *h;
    uint32_t *w;

#if KW_CFG_MODULES
    /* kw_mod_base() takes the lock of the registry: only where the fault did not hit somebody who holds a lock. */
    if (cause == KW_CRASH_FAULT && kw_mod_base((const void *)(uintptr_t)f->pc) != NULL)
        cause = KW_CRASH_FAULT_MODULE;
#endif
    h = open_record(cause, f->vector, f->thread, NULL);
    if (h == NULL)
        return;
    h->flags |= (uint8_t)((f->frame_valid ? KW_CRASH_F_FRAME : 0u) | (f->from_thread ? KW_CRASH_F_THREAD : 0u) |
                          (f->stack_overflow ? KW_CRASH_F_OVERFLOW : 0u) | (f->recoverable ? KW_CRASH_F_RECOVER : 0u));
    w = (uint32_t *)(void *)(h + 1);
    memcpy(w, f, NREGS * sizeof(uint32_t));
    h->nregs = NREGS;
    /* Below a stack that has overflowed lies the memory of somebody else, and a wrong read here is a second fault. */
    if (f->frame_valid && !f->stack_overflow && (sp & 3u) == 0u) {
        for (; n < ROOM - NREGS && IN_DATA_RAM(sp); n++, sp += 4u)
            w[NREGS + n] = kw_reg_read32(sp);
    }
    h->nstack = (uint8_t)n;
    seal();
}

void kw_crash_capture(uint32_t cause, uint32_t code, const kw_thread_t *thread, const char *name, uint32_t aux0, uint32_t aux1)
{
    uint32_t key = kw_arch_irq_save();      /* a thread stays on its core, whose claim it holds */
    struct kw_crash_head *h = open_record(cause, code, thread, name);

    if (h != NULL) {
        h->aux[0] = aux0;
        h->aux[1] = aux1;
        seal();
    }
    kw_arch_irq_restore(key);
}

/* Returns 0 when there is no record of this run to note the action in, or when another core has the area. */
static int note_action(uint32_t action, uint32_t survived)
{
    struct kw_crash_head *h = (struct kw_crash_head *)(void *)AREA;
    uint32_t me = kw_core_id();

    if (verdict[me] == LOST) {              /* the action for a crash of this core that has no record */
        verdict[me] = UNDECIDED;
        return 0;
    }
    if (!sealed || (TAIL->magic != KW_CRASH_NEW && TAIL->magic != KW_CRASH_SAVED))
        return 0;
    /* What ends the run is noted once: a fault on the way to the reset changes nothing. A record that was survived may be in
     * the partition by now; the seal makes it a new one. */
    if (h->action == KW_RECOVER_RESET || h->action == KW_RECOVER_HALT)
        return 1;
    /* Without the claim it is somebody who decides later about a crash that was survived. */
    if (!(claims[me] && verdict[me] == OWNER) && !claim(me))
        return 0;
    h->action = (uint8_t)action;
    if (survived == counted) {
        if (!survived)
            starts = (uint8_t)kw_crash_resets();
        counted = !survived;
        ledger_set(survived ? h->resets : starts + 1u, counted, 0u);
    }
    seal();
    if (survived) {
        kw_smp_mb();
        claims[me] = 0;                     /* last: from here on a later crash may replace the record */
    }
    return 1;
}

/* Before this core resets the system or halts: another one may be in the middle of its record, and until that is whole there is
 * none at all; and noting the action makes its CRC wrong once more. For a limited time, which is long enough for the largest
 * area: that core may have died. */
static void wait_for_others(void)
{
    uint32_t j, spin, me = kw_core_id();

    for (j = 0; KW_CFG_NUM_CORES > 1 && j < KW_CFG_NUM_CORES; j++)
        for (spin = 0; j != me && writing[j] && spin < 100000u; spin++)
            kw_arch_cpu_relax();
}

/* The run ends and has no record of its own to say so: it stands in the ledger as an abnormal one all the same, once. The age
 * of an older record stays. The count is read before the flag: of two cores that come here at once, none adds to the other. */
static void count_run(void)
{
    uint32_t n = kw_crash_resets();

    kw_smp_mb();
    if (counted)
        return;
    starts = (uint8_t)n;
    counted = 1;
    kw_smp_mb();
    ledger_set(n + 1u, 1u, ledger_age());
}

void kw_crash_set_action(uint32_t action)
{
    uint32_t survived = action == KW_RECOVER_KILL || action == KW_RECOVER_UNLOAD;
    int noted = note_action(action, survived);

    kw_smp_mb();
    writing[kw_core_id()] = 0;              /* also after a fault inside the capture, whose record will never be whole */
    if (!survived) {
        wait_for_others();                  /* nobody waits for this core any more; and the owner of the record counts first */
        if (!noted)
            count_run();
    }
}

/* ---- the copy in the partition "crash" -------------------------------------------------------------- */
#if KW_CFG_CRASH_SAVE
/* The partition and the units of the area in it. */
static int crash_part(const struct kw_partition **p, uint32_t *count, uint32_t *erase)
{
    struct kw_storage_geometry g;
    int r;

    *p = kw_part_find(KW_DT_PART_CRASH_INDEX);
    r = kw_part_geometry(*p, &g);
    if (r != KW_OK)
        return r;
    if (KW_CFG_CRASH_SIZE % g.unit != 0u)
        return KW_EINVAL;
    *count = KW_CFG_CRASH_SIZE / g.unit;
    *erase = g.erase_units != 0u ? (*count + g.erase_units - 1u) / g.erase_units * g.erase_units : 0u;
    return KW_OK;
}

static int store_area(const struct kw_partition *p, uint32_t count, uint32_t erase)
{
    int r = erase != 0u ? kw_part_erase(p, 0u, erase) : KW_OK;

    if (r == KW_OK)
        r = kw_part_write(p, 0u, AREA, count);
    return r == KW_OK ? kw_part_sync(p) : r;
}

/* RAM holds no record: the copy comes back by way of the stack. The device never writes the area, so a crash during the read
 * keeps its record and its count, with a DMA at work and on another core too. Under the claim the copy goes in only if no
 * record was sealed meanwhile: that one is the newer. Not the ledger: the count belongs to this start. */
static __attribute__((noinline)) int load_area(const struct kw_partition *p, uint32_t count)
{
    uint32_t copy[KW_CFG_CRASH_SIZE / 4u], key, me;
    uintptr_t top = (uintptr_t)copy + sizeof(copy);
    int r = kw_part_read(p, 0u, copy, count);

    if (r != KW_OK || record_below(top, KW_CFG_CRASH_SIZE - sizeof(TAIL->ledger), NULL) == NULL)
        return r;
    ((struct kw_crash_tail *)(top - sizeof(struct kw_crash_tail)))->magic = KW_CRASH_SAVED;     /* outside the CRC */
    key = kw_arch_irq_save();               /* a thread stays on its core, whose claim it holds */
    me = kw_core_id();
    if (claim(me)) {
        if (saving) {
            memcpy(AREA, copy, KW_CFG_CRASH_SIZE - sizeof(TAIL->ledger));
            ledger_set(kw_crash_resets(), counted, 127u);       /* nobody knows how many starts ago; and to RAM */
        }
        kw_smp_mb();
        writing[me] = 0;
        claims[me] = 0;
    } else if (verdict[me] == LOST) {
        verdict[me] = UNDECIDED;            /* another core writes a record right now: nothing to bring back */
    }
    kw_arch_irq_restore(key);
    return KW_OK;
}

/* The magic in RAM says SAVED only when the copy is there: a reset in the middle of the erase leaves a record that the next
 * start stores again. The copy itself says NEW. */
int kw_crash_sync(void)
{
    const struct kw_partition *p;
    const struct kw_crash_head *h;
    uint32_t count, erase;
    int r = crash_part(&p, &count, &erase);

    if (r != KW_OK)
        return r;
    saving = 1;                             /* before the look at RAM: seal() clears it, whichever way this call goes */
    kw_smp_mb();
    h = kw_crash_get(NULL);
    if (h == NULL) {
        r = load_area(p, count);
    } else if (TAIL->magic != KW_CRASH_SAVED) {
        if ((uintptr_t)h < (uintptr_t)AREA) {       /* of an image with a larger area: its end alone is no record */
            r = KW_ENOSPC;
        } else {
            r = store_area(p, count, erase);
            if (r == KW_OK && saving) {
                TAIL->magic = KW_CRASH_SAVED;       /* outside the CRC */
                kw_smp_mb();
                /* A crash on another core right now: it clears the flag, then writes its magic. Whichever of the two stores
                 * is the last one, its record counts as new. */
                if (!saving && TAIL->magic == KW_CRASH_SAVED)
                    TAIL->magic = KW_CRASH_NEW;
            }
            SYNC();
        }
    }
    saving = 0;
    return r;
}
#endif

int kw_crash_clear(void)
{
#if KW_CFG_CRASH_SAVE
    const struct kw_partition *p;
    uint32_t count, erase;
    int r;
#endif

#if KW_CFG_CRASH_SAVE
    saving = 0;
    kw_smp_mb();
#endif
    TAIL->magic = 0;
    ledger_set(kw_crash_resets(), counted, 0u);
#if KW_CFG_CRASH_SAVE
    r = crash_part(&p, &count, &erase);
    return r == KW_OK ? store_area(p, count, erase) : r;    /* an area without a record */
#else
    return KW_OK;
#endif
}

/* ---- the command ------------------------------------------------------------------------------------ */
#if KW_CFG_DIAG_SHELL
int kw_diag_cmd_crash(kw_shell_t *sh, int argc, char **argv)
{
    struct kw_mline m;
    uint32_t size, at;
    const uint32_t *w;

    if (argc > 1)
        return argc == 2 && strcmp(argv[1], "clear") == 0 ? kw_crash_clear() : KW_EINVAL;
    w = (const uint32_t *)(const void *)kw_crash_get(&size);
    if (w == NULL)
        return KW_ENOENT;
    for (at = 0; at < size; at += 4u) {
        if (at % 32u == 0u) {
            kw_mline_begin(&m, 'C');
            kw_mline_hex(&m, size);
            kw_mline_hex(&m, at);
        }
        kw_mline_hex(&m, w[at / 4u]);
        if (at % 32u == 28u || at + 4u == size)
            kw_shell_write(sh, m.buf, kw_mline_end(&m));
    }
    return KW_OK;
}
#endif

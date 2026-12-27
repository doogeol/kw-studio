/* The crash record: what it holds, who may write it, what survives a reset, the copy in a partition and the command.
 * 크래시 기록의 내용, 쓰기 권한, 리셋 후 남는 내용, 파티션 사본과 명령을 검사한다. */
#include <setjmp.h>
#include <pthread.h>
#include <sched.h>
#include <unistd.h>
#include <kw/kw_arch.h>
static uint32_t env_race;                               /* the cores are host threads, which the host interrupts
                                                         * 코어는 호스트 스레드이며 호스트가 인터럽트를 건다 */
__attribute__((unused)) static void env_relax(void)     /* the record of a single core does not wait
                                                         * 단일 코어의 기록은 기다리지 않는다 */
{
    if (env_race)
        usleep(20);
    else
        kw_arch_cpu_relax();
}
#include <kw/storage.h>
#define kw_arch_cpu_relax env_relax
#include <stdlib.h>
#include "crash_env.h"

int kw_mod_ref(const void *addr, int delta) { (void)addr; (void)delta; return KW_EINVAL; }      /* the shell calls it
     * 셸이 호출한다 */
void kw_boot_reset(void) { abort(); }                   /* so does its command reset / reset 명령도 마찬가지다 */
#undef kw_arch_cpu_relax

#define MODULE_LO 0x20008000u
#define MODULE_HI 0x20009000u
static uint32_t module_asked;
const void *kw_mod_base(const void *addr)
{
    uint32_t a = (uint32_t)(uintptr_t)addr;

    module_asked++;
    return a >= MODULE_LO && a < MODULE_HI ? (const void *)(uintptr_t)MODULE_LO : NULL;
}

static kw_thread_t faulty = { .name = "a name of 20 letters" };

static struct {
    struct kw_partition part;
    uint32_t unit, erase, calls, fail_at;       /* fail_at: the power fails in that call, which does half of its work
                                                 * fail_at에 지정한 호출이 작업을 절반 마치면 전원이 끊긴다 */
    uint8_t mem[8192];
} store = { .unit = 1, .erase = 256 };

static const uint32_t *regs_of(const struct kw_crash_head *h) { return (const uint32_t *)(const void *)(h + 1); }

/* ---- the fields ----------------------------------------------------------------------------------------
 * 필드 */
static void test_fault_fields(void)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20001234u, KW_DT_DATA_RAM_BASE + 0x400u);
    const struct kw_crash_head *h;
    uint32_t size = 0, i, room = (KW_CFG_CRASH_SIZE - 16u - 52u) / 4u;

    env_power_on(0xA5);
    CHECK(kw_crash_get(&size) == NULL && size == 0 && kw_crash_resets() == 0);
    CHECK(kw_diag_init() == KW_RECOVERY_NORMAL);
    env_time_us = 5000u << 10;
    env_block.fw_how = KW_BOOT_HOW_CONFIRMED;
    kw_crash_capture_fault(&f);
    env_time_us = 0;
    h = kw_crash_get(&size);
    CHECK(h != NULL && size == KW_CFG_CRASH_SIZE - 4u);
    if (h == NULL)
        return;
    CHECK((uintptr_t)h == KW_CRASH_TOP - KW_CFG_CRASH_SIZE);
    CHECK(memcmp(h->build_id, __kw_build_id, 8) == 0 && h->kw_version == 0x10203u && h->image_version == KW_CFG_BOOT_VERSION);
    CHECK(h->time == 5000 && h->thread == (uint32_t)(uintptr_t)&faulty && strcmp(h->name, "a name of 2") == 0);
    CHECK(h->cause == KW_CRASH_FAULT && h->code == KW_FAULT_HARD && h->core == kw_core_id() && h->action == 0xFF);
    CHECK(h->flags == (KW_CRASH_F_FRAME | KW_CRASH_F_THREAD | KW_CRASH_F_RECOVER) && h->resets == 0);
    CHECK(h->nregs == 14 && memcmp(regs_of(h), &f, 56) == 0 && h->nstack == room - 14u);
    for (i = 0; i < h->nstack; i++)
        CHECK(regs_of(h)[14u + i] == ENV_WORD(KW_DT_DATA_RAM_BASE + 0x400u + 4u * i));
    CHECK(env_tail()->format == 1 && env_tail()->arch == 127 && env_tail()->magic == KW_CRASH_NEW && kw_crash_resets() == 1);
}

static const struct kw_crash_head *crash(const kw_fault_info_t *f)
{
    env_power_on(0);
    (void)kw_crash_boot(0);
    kw_crash_capture_fault(f);
    return kw_crash_get(NULL);
}

static void test_stack_words(void)
{
    static const struct { uint32_t sp, words; } at[] = {
        { KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE - 4u, 1 }, { KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE - 12u, 3 },
        { KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE, 0 }, { KW_DT_DATA_RAM_BASE - 4u, 0 }, { 0, 0 }, { 0xFFFFFFFCu, 0 },
        { KW_DT_DATA_RAM_BASE + 0x402u, 0 }, { KW_DT_DATA_RAM_BASE + 0x401u, 0 } };
    kw_fault_info_t f = env_fault(&faulty, 0x20001234u, 0);
    const struct kw_crash_head *h;
    uint32_t i;

    for (i = 0; i < sizeof(at) / sizeof(at[0]); i++) {
        f.sp = at[i].sp;
        env_ram_reads = 0;
        h = crash(&f);
        CHECK(h != NULL && h->nregs == 14 && h->nstack == at[i].words && env_ram_reads == at[i].words);
    }
    f.sp = KW_DT_DATA_RAM_BASE + 0x400u;
    f.stack_overflow = 1;
    env_ram_reads = 0;
    h = crash(&f);
    CHECK(h != NULL && h->nstack == 0 && env_ram_reads == 0 && (h->flags & KW_CRASH_F_OVERFLOW) && (h->flags & KW_CRASH_F_FRAME));
    f.stack_overflow = f.frame_valid = 0;
    h = crash(&f);
    CHECK(h != NULL && h->nstack == 0 && env_ram_reads == 0 && !(h->flags & KW_CRASH_F_FRAME) && h->nregs == 14);
    CHECK(env_ram_misses == 0);
}

static void test_causes(void)
{
    kw_fault_info_t f = env_fault(&faulty, MODULE_LO + 0x20u, 0);
    const struct kw_crash_head *h = crash(&f);

    CHECK(h != NULL && h->cause == KW_CRASH_FAULT_MODULE);
    /* The lock of the registry may be held by whom the fault hit.
     * 폴트가 발생한 스레드가 레지스트리 잠금을 잡고 있을 수 있다. */
    f.recoverable = 0;
    module_asked = 0;
    h = crash(&f);
    CHECK(h != NULL && h->cause == KW_CRASH_FAULT_FATAL && module_asked == 0 && !(h->flags & KW_CRASH_F_RECOVER));
    f.recoverable = 1;
    f.frame_valid = 0;
    h = crash(&f);
    CHECK(h != NULL && h->cause == KW_CRASH_FAULT_FATAL && module_asked == 0 && (h->flags & KW_CRASH_F_RECOVER));

    env_power_on(0);
    kw_crash_capture(KW_CRASH_PANIC, 3, &faulty, "why", 0x11111111u, 0x22222222u);
    h = kw_crash_get(NULL);
    CHECK(h != NULL && h->cause == KW_CRASH_PANIC && h->code == 3 && strcmp(h->name, "why") == 0 && h->nregs == 0 && h->nstack == 0);
    CHECK(h != NULL && h->aux[0] == 0x11111111u && h->aux[1] == 0x22222222u && h->flags == 0);
    env_power_on(0);
    env_block.fw_how = KW_BOOT_HOW_TRIAL;
    kw_crash_capture(KW_CRASH_FATAL, 5, NULL, NULL, 0, 0);
    h = kw_crash_get(NULL);
    CHECK(h != NULL && h->flags == KW_CRASH_F_TRIAL && h->name[0] == '\0' && h->thread == 0);
    env_power_on(0);
    env_block.fw_how = KW_BOOT_HOW_CONFIRMED;
    env_block.bl1_how = KW_BOOT_HOW_TRIAL;
    kw_crash_capture(KW_CRASH_FATAL, 5, NULL, NULL, 0, 0);
    CHECK(kw_crash_get(NULL) != NULL && kw_crash_get(NULL)->flags == KW_CRASH_F_TRIAL);
}

/* ---- what is a record ------------------------------------------------------------------------------------
 * 유효한 기록의 조건 */
static void test_damage(void)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20001234u, KW_DT_DATA_RAM_BASE + 0x400u);
    uint8_t *area = (uint8_t *)(KW_CRASH_TOP - KW_CFG_CRASH_SIZE);
    uint32_t bit, saved, found = 0, wrong_count = 0;

    CHECK(crash(&f) != NULL && kw_crash_resets() == 1);
    for (saved = 0; saved < 2; saved++) {
        env_tail()->magic = saved ? KW_CRASH_SAVED : KW_CRASH_NEW;
        CHECK(kw_crash_get(NULL) != NULL);
        for (bit = 0; bit < 8u * KW_CFG_CRASH_SIZE; bit++) {
            int ledger = bit >= 8u * (KW_CFG_CRASH_SIZE - 4u);

            area[bit / 8u] ^= (uint8_t)(1u << bit % 8u);
            found += (kw_crash_get(NULL) != NULL) != ledger;
            wrong_count += kw_crash_resets() != (ledger ? 0u : 1u);
            area[bit / 8u] ^= (uint8_t)(1u << bit % 8u);
        }
    }
    CHECK(found == 0);
    CHECK(wrong_count == 0);
    CHECK(kw_crash_get(NULL) != NULL && kw_crash_resets() == 1);
}

static void test_sizes(void)
{
    static const struct { uint16_t size; int good; } at[] = { { 60, 0 }, { 64, 1 }, { 66, 0 }, { 1024, 1 }, { 1028, 0 }, { 0, 0 } };
    uint32_t i, size;

    for (i = 0; i < sizeof(at) / sizeof(at[0]); i++) {
        memset(kw_crash_host_area, 0x33, sizeof(kw_crash_host_area));
        *env_tail() = (struct kw_crash_tail){ .size = at[i].size, .format = 1, .arch = 127, .magic = KW_CRASH_NEW };
        if (at[i].size >= 12u && at[i].size <= 1024u)
            env_tail()->crc = kw_crc32(0, (const uint8_t *)(KW_CRASH_TOP - 4u) - at[i].size, at[i].size - 8u);
        size = 7;
        CHECK((kw_crash_get(&size) != NULL) == at[i].good && size == (at[i].good ? at[i].size : 7u));
    }
    env_tail()->size = 64;
    env_tail()->format = 2;
    env_tail()->crc = kw_crc32(0, (const uint8_t *)(KW_CRASH_TOP - 68u), 56);
    CHECK(kw_crash_get(NULL) == NULL);          /* a format of the future / 향후 버전의 형식 */
    env_power_on(0);
}

const struct kw_crash_head *big_crash_get(uint32_t *size);
void big_crash_capture_fault(const kw_fault_info_t *info);
uint32_t big_crash_boot(uint32_t abnormal_reset);
void big_crash_set_action(uint32_t action);
int big_crash_sync(void);

/* The save and the read-back of the other image. First of all: in the next test its core keeps the claim.
 * 다른 이미지에서 저장하고 다시 읽는다. 다음 테스트에서는 그 코어가 점유권을 유지하므로 이 테스트를 맨 먼저 한다. */
static void test_other_image_saves(void)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20001234u, KW_DT_DATA_RAM_BASE + 0x400u);
    const struct kw_crash_head *h;
    uint32_t size = 0;

    memset(store.mem, 0xFF, sizeof(store.mem));
    env_power_on(0);
    big_crash_capture_fault(&f);
    big_crash_set_action(KW_RECOVER_KILL);
    CHECK(big_crash_sync() == KW_OK && env_tail()->magic == KW_CRASH_SAVED);
    env_power_on(0x5A);
    CHECK(big_crash_sync() == KW_OK && env_tail()->magic == KW_CRASH_SAVED);
    h = big_crash_get(&size);
    CHECK(h != NULL && size == 508 && memcmp(regs_of(h), &f, 56) == 0);
    env_power_on(0);
}

static void test_other_image(void)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20001234u, KW_DT_DATA_RAM_BASE + 0x400u);
    const struct kw_crash_head *h;
    uint32_t size;

    CHECK(crash(&f) != NULL);
    h = big_crash_get(&size);
    CHECK(h != NULL && size == KW_CFG_CRASH_SIZE - 4u && memcmp(regs_of(h), &f, 56) == 0 && big_crash_boot(0) == 1);

    env_power_on(0);
    big_crash_capture_fault(&f);
    h = kw_crash_get(&size);
    CHECK(h != NULL && size == 508 && (uintptr_t)h == KW_CRASH_TOP - 512u && memcmp(regs_of(h), &f, 56) == 0);
    CHECK(kw_crash_boot(0) == 1);
    /* It reaches below the area of this image: half of it in the partition is worth nothing, and what lies there stays.
     * 이 이미지의 영역 아래까지 이어진다. 파티션에 절반만 저장해도 쓸 수 없으므로 기존 내용을 유지한다. */
    memset(store.mem, 0x3C, sizeof(store.mem));
    store.calls = 0;
    CHECK(kw_crash_sync() == KW_ENOSPC && env_tail()->magic == KW_CRASH_NEW && store.calls == 0 && kw_crash_get(NULL) == h);
    env_power_on(0);
}

/* ---- who may write ----------------------------------------------------------------------------------------
 * 기록할 수 있는 주체 */
static void test_second_crash(void)
{
    kw_fault_info_t a = env_fault(&faulty, 0x20001000u, 0), b = env_fault(&faulty, 0x20002000u, 0);
    const struct kw_crash_head *h = crash(&a);

    /* The first of a run that ends is the one that counts, and so is its action.
     * 실행이 끝날 때는 첫 번째 기록과 그 조치가 유효하다. */
    kw_crash_set_action(KW_RECOVER_RESET);
    kw_crash_capture_fault(&b);
    kw_crash_set_action(KW_RECOVER_KILL);
    kw_crash_capture(KW_CRASH_FATAL, 1, NULL, NULL, 0, 0);
    kw_crash_set_action(KW_RECOVER_HALT);
    CHECK(kw_crash_get(NULL) == h && regs_of(h)[6] == a.pc && h->action == KW_RECOVER_RESET && kw_crash_resets() == 1);

    /* The same without an action: no recovery is configured.
     * 복구 설정이 없어 조치하지 않는 경우에도 같다. */
    h = crash(&a);
    kw_crash_capture_fault(&b);
    CHECK(kw_crash_get(NULL) == h && regs_of(h)[6] == a.pc && h->action == 0xFF && kw_crash_resets() == 1);

    /* A crash that was survived makes room, and the run counts once.
     * 크래시 뒤에도 실행이 계속되면 다음 기록을 남길 수 있고 실행 횟수는 한 번만 센다. */
    h = crash(&a);
    kw_crash_set_action(KW_RECOVER_KILL);
    CHECK(kw_crash_get(NULL) == h && h->action == KW_RECOVER_KILL && kw_crash_resets() == 0 && !(h->flags & KW_CRASH_F_LATER));
    kw_crash_capture_fault(&b);
    CHECK(kw_crash_get(NULL) == h && regs_of(h)[6] == b.pc && (h->flags & KW_CRASH_F_LATER) && h->action == 0xFF);
    CHECK(kw_crash_resets() == 1 && h->resets == 0);
    kw_crash_set_action(KW_RECOVER_UNLOAD);
    CHECK(kw_crash_resets() == 0 && h->action == KW_RECOVER_UNLOAD);
    /* The unload failed, and somebody who did not write the record says so.
     * 언로드에 실패했고 기록을 작성하지 않은 쪽이 그 사실을 알린다. */
    kw_crash_set_action(KW_RECOVER_RESET);
    CHECK(kw_crash_get(NULL) == h && h->action == KW_RECOVER_RESET && regs_of(h)[6] == b.pc && kw_crash_resets() == 1);
    kw_crash_capture_fault(&a);
    CHECK(regs_of(h)[6] == b.pc);

    /* The next run writes over it.
     * 다음 실행이 덮어쓴다. */
    env_reset(KW_BOOT_RESET_SOFTWARE);
    CHECK(kw_crash_boot(0) == 1);
    kw_crash_set_action(KW_RECOVER_HALT);
    CHECK(h->action == KW_RECOVER_RESET);                   /* not a record of this run / 이번 실행의 기록이 아니다 */
    kw_crash_capture_fault(&a);
    CHECK(kw_crash_get(NULL) == h && regs_of(h)[6] == a.pc && !(h->flags & KW_CRASH_F_LATER) && h->resets == 1 && kw_crash_resets() == 2);
}

/* A fault while the record is written, over the one of a crash that was survived: half a record is none.
 * 이전 크래시에서 살아남아 그 기록을 덮어쓰던 중 폴트가 발생한다. 절반만 쓴 기록은 무효다. */
static void fault_inside(void)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20003000u, 0);

    kw_crash_capture_fault(&f);
    kw_crash_set_action(KW_RECOVER_RESET);
    CHECK(kw_crash_get(NULL) == NULL && kw_crash_resets() == 1);
}

static void test_fault_inside(void)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20001000u, KW_DT_DATA_RAM_BASE);

    env_power_on(0);
    kw_crash_capture_fault(&f);
    kw_crash_set_action(KW_RECOVER_KILL);
    env_ram_fault = fault_inside;
    kw_crash_capture_fault(&f);
    CHECK(env_ram_fault == NULL);
    env_reset(KW_BOOT_RESET_SOFTWARE);
    CHECK(kw_crash_boot(0) == 1);
}

struct racer { uint32_t core, pc, action; };
static volatile uint32_t race_go, race_ready, race_done;

static void *race_core(void *arg)
{
    const struct racer *r = arg;
    kw_fault_info_t f = env_fault(NULL, r->pc, KW_DT_DATA_RAM_BASE + r->pc % 0x1000u);
    uint32_t round;

    env_core = r->core + 1u;
    for (round = 1; race_go != ~0u; round++) {
        (void)__atomic_add_fetch(&race_ready, 1, __ATOMIC_ACQ_REL);
        while (__atomic_load_n(&race_go, __ATOMIC_ACQUIRE) < round)
            sched_yield();
        if (race_go == ~0u)
            break;
        kw_crash_capture_fault(&f);
        kw_crash_set_action(r->action);
        (void)__atomic_add_fetch(&race_done, 1, __ATOMIC_ACQ_REL);
    }
    return NULL;
}

#define ENDS_RUN(action) ((action) == KW_RECOVER_RESET || (action) == KW_RECOVER_HALT)
/* Two cores fault at the same moment, `rounds` times: there is one record, and all of it belongs to one of them.
 * 두 코어에서 동시에 폴트가 나는 상황을 `rounds`번 반복한다. 기록은 하나이고 전부 한 코어의 내용이어야 한다. */
static uint32_t race(uint32_t low, uint32_t high, uint32_t act_low, uint32_t act_high, uint32_t rounds)
{
    struct racer r[2] = { { low, 0x20001000u, act_low }, { high, 0x20002000u, act_high } };
    uint32_t bad = 0, i, round, survived = !ENDS_RUN(act_low) && !ENDS_RUN(act_high);   /* else the run counts once, whoever wins
         * 그 외에는 어느 쪽이 이겨도 실행은 한 번만 센다 */
    pthread_t t[2];

    race_go = race_ready = 0;
    env_race = 1;
    for (i = 0; i < 2; i++)
        if (pthread_create(&t[i], NULL, race_core, &r[i]) != 0)
            abort();
    for (round = 1; round <= rounds; round++) {
        const struct kw_crash_head *h;

        while (__atomic_load_n(&race_ready, __ATOMIC_ACQUIRE) < 2u * round)
            sched_yield();
        memset((void *)(uintptr_t)claims, 0, sizeof(claims));
        memset((void *)(uintptr_t)verdict, 0, sizeof(verdict));
        sealed = counted = 0;
        memset(kw_crash_host_area, 0, sizeof(kw_crash_host_area));
        ledger_set(0, 0, 0);
        race_done = 0;
        __atomic_store_n(&race_go, round, __ATOMIC_RELEASE);
        while (__atomic_load_n(&race_done, __ATOMIC_ACQUIRE) < 2u)
            sched_yield();
        h = kw_crash_get(NULL);
        i = h != NULL && h->core == high;
        bad += h == NULL || h->core != r[i].core || regs_of(h)[6] != r[i].pc || h->action != r[i].action ||
               (h->nstack != 0u && regs_of(h)[14] != ENV_WORD(KW_DT_DATA_RAM_BASE + r[i].pc % 0x1000u)) ||
               kw_crash_resets() != (survived ? 0u : 1u);
    }
    while (__atomic_load_n(&race_ready, __ATOMIC_ACQUIRE) < 2u * round)
        sched_yield();
    __atomic_store_n(&race_go, ~0u, __ATOMIC_RELEASE);
    for (i = 0; i < 2; i++)
        (void)pthread_join(t[i], NULL);
    env_race = 0;
    return bad;
}

static void test_two_cores(void)
{
    uint32_t top = KW_CFG_NUM_CORES - 1u, n = KW_CFG_NUM_CORES > 4 ? 1000 : 5000;     /* many idle cores make the host slow
         * 유휴 코어가 많으면 호스트가 느려진다 */

    if (KW_CFG_NUM_CORES == 1)
        return;
    CHECK(race(0, top, KW_RECOVER_RESET, KW_RECOVER_HALT, 4u * n) == 0);
    CHECK(race(0, 1, KW_RECOVER_KILL, KW_RECOVER_UNLOAD, n) == 0);
    CHECK(race(top - 1u, top, KW_RECOVER_HALT, KW_RECOVER_RESET, n) == 0);
    CHECK(race(0, 1, KW_RECOVER_KILL, KW_RECOVER_HALT, n) == 0);
    CHECK(race(0, top, KW_RECOVER_RESET, KW_RECOVER_UNLOAD, n) == 0);
}

/* A lower core waits for the verdict of a higher one, but not for ever; a higher one gives way at once.
 * 번호가 낮은 코어는 높은 코어의 판정을 기다리되 무한정 기다리지 않는다. 높은 쪽은 즉시 양보한다. */
static void test_claim_rules(void)
{
    if (KW_CFG_NUM_CORES == 1)
        return;
    env_power_on(0);
    env_core = 1;
    claims[1] = 1;                          /* core 1 died between claim and verdict
                                             * 코어 1이 점유권을 얻고 판정하기 전에 멈췄다 */
    kw_crash_capture(KW_CRASH_FATAL, 1, NULL, NULL, 0, 0);
    CHECK(kw_crash_get(NULL) != NULL && kw_crash_get(NULL)->core == 0);
    env_power_on(0);
    claims[1] = 1;
    verdict[1] = OWNER;
    kw_crash_capture(KW_CRASH_FATAL, 1, NULL, NULL, 0, 0);
    CHECK(kw_crash_get(NULL) == NULL && claims[0] == 0 && kw_crash_resets() == 0);
    env_power_on(0);
    env_core = 2;
    claims[0] = 1;
    kw_crash_capture(KW_CRASH_FATAL, 1, NULL, NULL, 0, 0);
    CHECK(kw_crash_get(NULL) == NULL && claims[1] == 0);
    env_core = 0;
    env_power_on(0);
}

/* ---- the count of abnormal starts ----------------------------------------------------------------------------
 * 비정상 시동 횟수 */
static uint32_t start(uint32_t reason)
{
    env_reset(reason);
    kw_diag_crash_init();
    return kw_crash_resets();
}

static uint32_t age(void) { return ledger_age(); }

static void test_ledger(void)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20001000u, 0);
    uint32_t i;

    env_power_on(0xFF);
    CHECK(start(KW_BOOT_RESET_POWER) == 0 && age() == 0);
    for (i = 1; i <= 7; i++) {
        kw_crash_capture_fault(&f);
        CHECK(kw_crash_resets() == i && age() == 0 && kw_crash_get(NULL)->resets == i - 1u);
        CHECK(start(KW_BOOT_RESET_SOFTWARE) == i && age() == 1);
    }
    /* Nobody could write a record: the reason of the reset counts.
     * 아무도 기록하지 못했으므로 리셋 원인으로 판단한다. */
    CHECK(start(KW_BOOT_RESET_WATCHDOG) == 8 && age() == 2);
    CHECK(start(KW_BOOT_RESET_LOCKUP) == 9 && age() == 3);
    /* A crash before a watchdog reset is one abnormal start.
     * 크래시 후 워치독이 리셋하면 비정상 시동 한 번으로 센다. */
    kw_crash_capture_fault(&f);
    CHECK(start(KW_BOOT_RESET_WATCHDOG) == 10 && age() == 1);
    CHECK(start(KW_BOOT_RESET_SOFTWARE) == 0 && age() == 2 && kw_crash_get(NULL) != NULL);
    CHECK(start(KW_BOOT_RESET_WATCHDOG) == 1);
    CHECK(start(KW_BOOT_RESET_PIN) == 0 && start(KW_BOOT_RESET_POWER) == 0 && start(KW_BOOT_RESET_BROWNOUT) == 0);
    for (i = 0; i < 200; i++)
        (void)start(KW_BOOT_RESET_SOFTWARE);
    CHECK(age() == 127);
    for (i = 0; i < 300; i++)
        (void)start(KW_BOOT_RESET_WATCHDOG);
    CHECK(kw_crash_resets() == 255);
    kw_crash_capture_fault(&f);
    CHECK(kw_diag_crash_starts() == 255);           /* KW_CFG_RECOVERY_HALT_AFTER may be 255
                                                     * KW_CFG_RECOVERY_HALT_AFTER는 255일 수 있다 */
    CHECK(kw_crash_resets() == 255 && start(KW_BOOT_RESET_SOFTWARE) == 255);

    kw_crash_healthy();
    CHECK(kw_crash_resets() == 0 && age() == 1 && start(KW_BOOT_RESET_WATCHDOG) == 1);
    /* Healthy, and a crash afterwards: counted from the beginning.
     * 정상으로 판정한 뒤 크래시가 나면 처음부터 다시 센다. */
    kw_crash_capture_fault(&f);
    CHECK(kw_diag_crash_starts() == 1);
    kw_crash_healthy();
    CHECK(kw_diag_crash_starts() == 0);             /* a run that has a record does not count itself out twice
                                                     * 기록이 있는 실행을 두 번 차감하지 않는다 */
    CHECK(start(KW_BOOT_RESET_SOFTWARE) == 0);
    /* Garbage, with a record that is good: its age is not known.
     * 나머지 값이 잘못됐지만 기록은 유효하다. 얼마나 오래된 기록인지는 알 수 없다. */
    kw_crash_capture_fault(&f);
    env_tail()->ledger ^= 0x100u;
    env_clean((const void *)(KW_CRASH_TOP - KW_CFG_CRASH_SIZE), KW_CFG_CRASH_SIZE);
    CHECK(start(KW_BOOT_RESET_SOFTWARE) == 0 && kw_crash_get(NULL) != NULL && age() == 127);
    /* Without the information block there is no reason, so nothing is abnormal.
     * 정보 블록이 없으면 원인도 없으므로 비정상으로 보지 않는다. */
    env_reset(KW_BOOT_RESET_WATCHDOG);
    env_block.version = 0;
    kw_diag_crash_init();
    CHECK(kw_crash_resets() == 0);
    CHECK(kw_crash_clear() == KW_OK && kw_crash_get(NULL) == NULL && age() == 0);
}

/* A run that ends without a record of its own counts all the same, once.
 * 자체 기록 없이 끝난 실행도 한 번 센다. */
static void test_end_without_record(void)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20001000u, KW_DT_DATA_RAM_BASE);
    uint8_t record[KW_CFG_CRASH_SIZE], *area = (uint8_t *)(KW_CRASH_TOP - KW_CFG_CRASH_SIZE);
    uint32_t i;

    env_power_on(0);
    CHECK(start(KW_BOOT_RESET_POWER) == 0);
    kw_crash_set_action(KW_RECOVER_KILL);
    CHECK(kw_crash_resets() == 0 && (env_tail()->ledger & 1u << 23) == 0u);
    kw_crash_set_action(KW_RECOVER_RESET);
    CHECK(kw_crash_resets() == 1 && (env_tail()->ledger & 1u << 23) != 0u && kw_crash_get(NULL) == NULL);
    CHECK(kw_diag_crash_starts() == 0);
    kw_crash_set_action(KW_RECOVER_RESET);
    kw_crash_set_action(KW_RECOVER_HALT);
    CHECK(kw_crash_resets() == 1 && kw_crash_get(NULL) == NULL);
    CHECK(start(KW_BOOT_RESET_SOFTWARE) == 1);
    CHECK(start(KW_BOOT_RESET_SOFTWARE) == 0);

    env_power_on(0);
    for (i = 0; i < 8; i++) {
        CHECK(start(KW_BOOT_RESET_SOFTWARE) == i);
        kw_crash_set_action(i % 2u ? KW_RECOVER_HALT : KW_RECOVER_RESET);
    }

    /* An older record stays as it is.
     * 더 오래된 기록은 그대로 둔다. */
    env_power_on(0);
    (void)start(KW_BOOT_RESET_POWER);
    kw_crash_capture_fault(&f);
    kw_crash_set_action(KW_RECOVER_RESET);
    CHECK(start(KW_BOOT_RESET_SOFTWARE) == 1 && age() == 1);
    memcpy(record, area, sizeof(record));
    kw_crash_set_action(KW_RECOVER_RESET);
    CHECK(kw_crash_resets() == 2 && age() == 1 && memcmp(area, record, sizeof(record) - 4u) == 0 && kw_crash_get(NULL) != NULL);
    CHECK(start(KW_BOOT_RESET_SOFTWARE) == 2 && age() == 2);

    /* The record of this run was cleared; and the run had been called healthy.
     * 이번 실행의 기록은 지워졌고 실행은 정상으로 판정된 상태였다. */
    env_power_on(0);
    (void)start(KW_BOOT_RESET_WATCHDOG);
    kw_crash_capture_fault(&f);
    kw_crash_set_action(KW_RECOVER_KILL);
    CHECK(kw_crash_clear() == KW_OK && kw_crash_resets() == 1);
    kw_crash_set_action(KW_RECOVER_RESET);
    CHECK(kw_crash_resets() == 2 && kw_crash_get(NULL) == NULL && start(KW_BOOT_RESET_SOFTWARE) == 2);
    kw_crash_healthy();
    CHECK(kw_crash_resets() == 0);
    kw_crash_set_action(KW_RECOVER_RESET);
    CHECK(kw_crash_resets() == 1);
    kw_crash_healthy();
    kw_crash_set_action(KW_RECOVER_RESET);
    CHECK(kw_crash_resets() == 1);

    if (KW_CFG_NUM_CORES > 1) {                     /* another core has the area, so the crash of this one has no record
                                                     * 다른 코어가 영역을 점유해 이 코어의 크래시는 기록되지 않는다 */
        for (i = 0; i < 2; i++) {                   /* 1: its run is counted already / 1이면 이 실행은 이미 셌다 */
            env_power_on(0);
            claims[0] = 1;
            verdict[0] = OWNER;
            counted = (uint8_t)i;
            ledger_set(i, i, 0);
            env_core = 2;
            kw_crash_capture_fault(&f);
            CHECK(verdict[1] == LOST);
            kw_crash_set_action(KW_RECOVER_RESET);
            CHECK(kw_crash_resets() == 1 && verdict[1] == UNDECIDED && kw_crash_get(NULL) == NULL);
            env_core = 0;
        }
    }
    env_power_on(0);
}

static void test_cache(void)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20001000u, KW_DT_DATA_RAM_BASE);

    /* env_reset() compares RAM with what the core has stored.
     * env_reset()은 RAM과 코어가 저장한 내용을 비교한다. */
    env_power_on(0);
    env_cleans = 0;
    (void)kw_crash_boot(1);
    env_log_syncs = 0;
    CHECK(env_cleans == 1);
    kw_crash_capture_fault(&f);
    CHECK(env_log_syncs == 1);                      /* and the last lines of the log, once the record is there
                                                     * 기록이 생기면 로그의 마지막 줄들도 비교한다 */
    CHECK(env_cleans == 3 && memcmp(env_ram_area, kw_crash_host_area, sizeof(env_ram_area)) == 0);
    kw_crash_set_action(KW_RECOVER_KILL);
    CHECK(memcmp(env_ram_area, kw_crash_host_area, sizeof(env_ram_area)) == 0 && env_log_syncs == 2);
    kw_crash_healthy();
    CHECK(memcmp(env_ram_area, kw_crash_host_area, sizeof(env_ram_area)) == 0);
    CHECK(kw_crash_clear() == KW_OK && memcmp(env_ram_area, kw_crash_host_area, sizeof(env_ram_area)) == 0);
    env_power_on(0);
}

/* ---- the copy in the partition -----------------------------------------------------------------------------------
 * 파티션의 사본 */

const struct kw_partition *kw_part_find(uint32_t index)
{
    CHECK(index == KW_DT_PART_CRASH_INDEX);
    return &store.part;
}

int kw_part_geometry(const struct kw_partition *p, struct kw_storage_geometry *g)
{
    CHECK(p == &store.part);
    *g = (struct kw_storage_geometry){ .unit = store.unit, .count = (uint32_t)sizeof(store.mem) / store.unit, .erase_units = store.erase };
    return KW_OK;
}

static jmp_buf store_reset;                         /* where a reset in the middle of a call leads to
                                                     * 호출 도중 리셋했을 때 이동할 곳 */
static uint32_t store_reset_at;                     /* the call; 0: none / 해당 호출이며 0이면 없다 */
static void (*store_during)(void);                  /* what another core does during the next write
                                                     * 다음 쓰기 도중 다른 코어가 할 동작 */
static void (*read_during)(void);                   /* what happens in the next read, when the device has put its bytes there
                                                     * 다음 읽기에서 장치가 바이트를 채운 뒤에 일어날 일 */
static int cut(void) { return ++store.calls == store.fail_at || store.calls == store_reset_at; }
/* The end of a call: the reset hits it when it has done half of its work.
 * 호출을 끝낸다. 작업을 절반 마친 시점에 리셋이 발생한다. */
static int stored(int r)
{
    if (store.calls == store_reset_at) {
        store_reset_at = 0;
        longjmp(store_reset, 1);
    }
    return r;
}

int kw_part_read(const struct kw_partition *p, uint32_t unit, void *buf, uint32_t count)
{
    uintptr_t at = (uintptr_t)buf, area = (uintptr_t)kw_crash_host_area;
    uint32_t n = count * store.unit;
    void (*during)(void) = read_during;
    int r = cut() ? KW_EIO : KW_OK;

    CHECK(p == &store.part && unit == 0);
    /* The device never writes where a crash writes its record.
     * 장치는 크래시 기록이 쓰이는 위치에 절대 쓰지 않는다. */
    CHECK(at + n <= area || at >= area + sizeof(kw_crash_host_area));
    if (r == KW_OK)
        memcpy(buf, store.mem, n);
    else
        memset(buf, 0x5A, n / 2u);
    env_copy = at;
    read_during = NULL;
    if (during != NULL)
        during();
    return stored(r);
}

int kw_part_write(const struct kw_partition *p, uint32_t unit, const void *buf, uint32_t count)
{
    uint32_t i, n = count * store.unit;
    int r = cut() ? KW_EIO : KW_OK;

    CHECK(p == &store.part && unit == 0 && (r != KW_OK || n % store.unit == 0u));
    for (i = 0; i < (r == KW_OK ? n : n / 2u); i++)
        store.mem[i] = store.erase != 0u ? store.mem[i] & ((const uint8_t *)buf)[i] : ((const uint8_t *)buf)[i];
    if (store_during != NULL)
        store_during();
    return stored(r);
}

int kw_part_erase(const struct kw_partition *p, uint32_t unit, uint32_t count)
{
    int r = cut() ? KW_EIO : KW_OK;

    CHECK(p == &store.part && unit == 0 && store.erase != 0u && count % store.erase == 0u && count * store.unit <= sizeof(store.mem));
    memset(store.mem, 0xFF, r == KW_OK ? count * store.unit : count * store.unit / 2u);
    return stored(r);
}

int kw_part_sync(const struct kw_partition *p)
{
    CHECK(p == &store.part);
    return stored(cut() ? KW_EIO : KW_OK);
}

static kw_fault_info_t during_fault;
static void crash_during_write(void)
{
    store_during = NULL;
    kw_crash_capture_fault(&during_fault);
    kw_crash_set_action(KW_RECOVER_KILL);
}

static void crash_during_read(void)
{
    kw_crash_capture_fault(&during_fault);
    kw_crash_set_action(KW_RECOVER_KILL);
}

static void reset_during_read(void)
{
    kw_crash_capture_fault(&during_fault);
    kw_crash_set_action(KW_RECOVER_RESET);
    longjmp(store_reset, 1);
}

static uint32_t pc_of_record(void) { return kw_crash_get(NULL) != NULL ? regs_of(kw_crash_get(NULL))[6] : 0u; }

#define PC_A 0x20001000u
#define PC_B 0x20002000u
/* The partition holds the record of a crash at `pc`, and the power was gone since.
 * 파티션에 `pc`에서 발생한 크래시 기록이 있으며 그 뒤 전원이 끊겼다. */
static void saved_and_off(uint32_t pc)
{
    kw_fault_info_t f = env_fault(&faulty, pc, KW_DT_DATA_RAM_BASE);

    store.fail_at = 0;
    memset(store.mem, 0xFF, sizeof(store.mem));
    env_power_on(0);
    (void)start(KW_BOOT_RESET_POWER);
    kw_crash_capture_fault(&f);
    kw_crash_set_action(KW_RECOVER_RESET);
    (void)start(KW_BOOT_RESET_SOFTWARE);
    CHECK(kw_crash_sync() == KW_OK && env_tail()->magic == KW_CRASH_SAVED);
    env_power_on(0x5A);
    CHECK(start(KW_BOOT_RESET_POWER) == 0 && kw_crash_get(NULL) == NULL);
}

/* What the partition holds comes back at the next power-on.
 * 다음에 전원을 켜면 파티션의 내용이 복원된다. */
static uint32_t pc_in_partition(void)
{
    env_power_on(0x5A);
    (void)start(KW_BOOT_RESET_POWER);
    CHECK(kw_crash_sync() == KW_OK);
    return pc_of_record();
}

static void other_core_writes(void)
{
    claims[KW_CFG_NUM_CORES - 1u] = 1;
    verdict[KW_CFG_NUM_CORES - 1u] = OWNER;
}

/* A crash or a reset while the copy is read back.
 * 사본을 다시 읽는 도중 크래시 또는 리셋이 발생한다. */
static void check_read_back(void)
{
    static uint32_t before[KW_CRASH_MAX / 4u + 1u];
    struct kw_crash_tail *copy = (struct kw_crash_tail *)(void *)(store.mem + KW_CFG_CRASH_SIZE - sizeof(*copy));
    kw_fault_info_t f = env_fault(&faulty, 0x20003000u, KW_DT_DATA_RAM_BASE);
    volatile uint32_t i;

    /* Survived: the new record stays, and is the one that the next call saves.
     * 계속 실행된 경우 새 기록이 남고 다음 호출에서 그 기록을 저장한다. */
    during_fault = env_fault(&faulty, PC_B, KW_DT_DATA_RAM_BASE);
    saved_and_off(PC_A);
    read_during = crash_during_read;
    CHECK(kw_crash_sync() == KW_OK && read_during == NULL && pc_of_record() == PC_B);
    CHECK(env_tail()->magic == KW_CRASH_NEW && age() == 0 && kw_crash_resets() == 0);
    CHECK(kw_crash_sync() == KW_OK && env_tail()->magic == KW_CRASH_SAVED && pc_in_partition() == PC_B);

    /* It ends the run: record and count are there after the reset.
     * 실행이 끝난 경우 리셋 후에 기록과 횟수가 남는다. */
    saved_and_off(PC_A);
    read_during = reset_during_read;
    if (setjmp(store_reset) == 0) {
        (void)kw_crash_sync();
        CHECK(0);
    }
    CHECK(start(KW_BOOT_RESET_SOFTWARE) == 1 && pc_of_record() == PC_B && env_tail()->magic == KW_CRASH_NEW);
    CHECK(kw_crash_sync() == KW_OK && pc_in_partition() == PC_B);

    /* A reset in the read: nothing has changed, the count least of all.
     * 읽는 도중 리셋하면 아무것도 바뀌지 않는다. 특히 횟수가 그대로여야 한다. */
    saved_and_off(PC_A);
    CHECK(copy->ledger != env_tail()->ledger);
    memcpy(before, kw_crash_host_area, sizeof(before));
    store.calls = 0;
    store_reset_at = 1;
    if (setjmp(store_reset) == 0) {
        (void)kw_crash_sync();
        CHECK(0);
    }
    CHECK(memcmp(before, kw_crash_host_area, sizeof(before)) == 0 && start(KW_BOOT_RESET_WATCHDOG) == 1);

    /* Nothing comes back: a read that fails, a partition that was erased, a record that decayed, one that says it is larger than
     * the copy.
     * 읽기 실패, 지워진 파티션, 손상된 기록, 사본보다 크다고 표시된 기록은 모두 복원하지 않는다. */
    for (i = 0; i < 4; i++) {
        saved_and_off(PC_A);
        if (i == 1)
            memset(store.mem, 0xFF, sizeof(store.mem));
        else if (i == 2)
            store.mem[60] ^= 1;
        else if (i == 3)
            copy->size = KW_CFG_CRASH_SIZE;
        memcpy(before, kw_crash_host_area, sizeof(before));
        store.calls = 0;
        store.fail_at = i == 0 ? 1 : 0;
        CHECK(kw_crash_sync() == (i == 0 ? KW_EIO : KW_OK) && store.calls == 1 && kw_crash_get(NULL) == NULL);
        CHECK(memcmp(before, kw_crash_host_area, sizeof(before)) == 0);
        store.fail_at = 0;
    }

    if (KW_CFG_NUM_CORES > 1) {
        for (i = 0; i < 2; i++) {                           /* the other core writes its record; 1: it is the lower one
                                                             * 다른 코어가 자기 기록을 쓴다. 1이면 그 코어의 번호가 더 낮다 */
            saved_and_off(PC_A);
            memcpy(before, kw_crash_host_area, sizeof(before));
            env_core = i + 1u;
            if (i == 0)
                read_during = other_core_writes;
            else
                claims[0] = 1;
            CHECK(kw_crash_sync() == KW_OK && memcmp(before, kw_crash_host_area, sizeof(before)) == 0);
            CHECK(verdict[i] == UNDECIDED && claims[i] == 0 && writing[i] == 0);
            env_core = 0;
        }
        for (i = 0; i < 2; i++) {                           /* the reader has given the area back / 읽던 쪽이 영역을 반환했다 */
            saved_and_off(PC_A);
            CHECK(kw_crash_sync() == KW_OK && pc_of_record() == PC_A && claims[0] == 0 && writing[0] == 0);
            env_core = i + 1u;
            kw_crash_capture_fault(&f);
            env_core = 0;
            CHECK(pc_of_record() == f.pc && kw_crash_get(NULL)->core == i && !(kw_crash_get(NULL)->flags & KW_CRASH_F_LATER));
        }
    }
    env_power_on(0);
}

/* The power fails while a new record replaces a saved one: neither is left, and the partition is good for the next.
 * 저장된 기록을 새 기록으로 교체하던 중 전원이 끊긴다. 둘 다 남지 않고 파티션은 다음 저장에 쓸 수 있다. */
static void check_cut_loses_both(uint32_t steps)
{
    kw_fault_info_t b = env_fault(&faulty, PC_B, KW_DT_DATA_RAM_BASE), c = env_fault(&faulty, 0x20003000u, KW_DT_DATA_RAM_BASE);
    uint32_t cut_at;

    for (cut_at = 1; cut_at < steps; cut_at++) {
        saved_and_off(PC_A);
        kw_crash_capture_fault(&b);
        kw_crash_set_action(KW_RECOVER_RESET);
        (void)start(KW_BOOT_RESET_SOFTWARE);
        store.calls = 0;
        store.fail_at = cut_at;
        CHECK(kw_crash_sync() == KW_EIO);
        store.fail_at = 0;
        CHECK(pc_in_partition() == 0u && kw_crash_resets() == 0);
        kw_crash_capture_fault(&c);
        kw_crash_set_action(KW_RECOVER_RESET);
        (void)start(KW_BOOT_RESET_SOFTWARE);
        CHECK(kw_crash_sync() == KW_OK && pc_in_partition() == c.pc);
    }
}

/* A reset, not a loss of power, in every step of a save: RAM keeps the record and must not say that the copy is there.
 * 저장의 각 단계에서 전원은 유지한 채 리셋한다. RAM에 기록이 남아야 하며 사본이 있다고 표시하면 안 된다. */
static void check_reset_in_save(uint32_t steps)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20001000u, KW_DT_DATA_RAM_BASE);
    volatile uint32_t at;

    for (at = 1; at <= steps; at++) {
        memset(store.mem, 0xFF, sizeof(store.mem));
        env_power_on(0);
        (void)start(KW_BOOT_RESET_POWER);
        kw_crash_capture_fault(&f);
        kw_crash_set_action(KW_RECOVER_RESET);
        (void)start(KW_BOOT_RESET_SOFTWARE);
        store.calls = 0;
        store_reset_at = at;
        if (setjmp(store_reset) == 0) {
            (void)kw_crash_sync();
            CHECK(0);                                       /* it does not come back / 복원되지 않는다 */
        }
        memcpy(env_ram_area, kw_crash_host_area, sizeof(env_ram_area));     /* a CPU without a data cache
             * 데이터 캐시가 없는 CPU */
        (void)start(KW_BOOT_RESET_WATCHDOG);
        CHECK(env_tail()->magic == KW_CRASH_NEW && kw_crash_get(NULL) != NULL);
        CHECK(kw_crash_sync() == KW_OK && env_tail()->magic == KW_CRASH_SAVED);
        env_power_on(0x5A);
        (void)start(KW_BOOT_RESET_POWER);
        CHECK(kw_crash_sync() == KW_OK && kw_crash_get(NULL) != NULL && env_tail()->magic == KW_CRASH_SAVED);
    }
    /* A crash that is survived while the older record is stored: the new one is not in the partition.
     * 이전 기록을 저장하는 동안 크래시가 났지만 실행은 이어졌다. 새 기록은 파티션에 없다. */
    env_power_on(0);
    (void)start(KW_BOOT_RESET_POWER);
    kw_crash_capture_fault(&f);
    kw_crash_set_action(KW_RECOVER_KILL);
    during_fault = env_fault(&faulty, 0x20002000u, KW_DT_DATA_RAM_BASE);
    store_during = crash_during_write;
    CHECK(kw_crash_sync() == KW_OK && env_tail()->magic == KW_CRASH_NEW && regs_of(kw_crash_get(NULL))[6] == 0x20002000u);
    CHECK(kw_crash_sync() == KW_OK && env_tail()->magic == KW_CRASH_SAVED);
    env_power_on(0);
}

static void check_save(void)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20001000u, KW_DT_DATA_RAM_BASE);
    uint8_t record[KW_CFG_CRASH_SIZE], *area = (uint8_t *)(KW_CRASH_TOP - KW_CFG_CRASH_SIZE);
    uint32_t steps, cut_at;

    /* Nothing to save, nothing saved.
     * 저장할 내용도 없고 저장된 내용도 없다. */
    memset(store.mem, 0xFF, sizeof(store.mem));
    store.fail_at = 0;
    env_power_on(0xA5);
    CHECK(start(KW_BOOT_RESET_POWER) == 0 && kw_crash_sync() == KW_OK && kw_crash_get(NULL) == NULL && kw_crash_resets() == 0);
    kw_crash_capture_fault(&f);
    kw_crash_set_action(KW_RECOVER_RESET);
    CHECK(start(KW_BOOT_RESET_SOFTWARE) == 1);
    store.calls = 0;
    CHECK(kw_crash_sync() == KW_OK && env_tail()->magic == KW_CRASH_SAVED && kw_crash_get(NULL) != NULL);
    steps = store.calls;
    CHECK(steps == (store.erase != 0u ? 3u : 2u));
    CHECK(kw_crash_sync() == KW_OK && store.calls == steps);        /* it is saved / 저장된 상태다 */
    memcpy(record, area, sizeof(record));
    CHECK(start(KW_BOOT_RESET_SOFTWARE) == 0 && kw_crash_sync() == KW_OK && store.calls == steps);

    /* The power was gone: it comes back, and the count is that of this start.
     * 전원이 끊겼다가 돌아오면 기록이 복원되고 횟수는 이번 시동의 값이다. */
    env_power_on(0x5A);
    CHECK(start(KW_BOOT_RESET_WATCHDOG) == 1 && start(KW_BOOT_RESET_WATCHDOG) == 2 && kw_crash_get(NULL) == NULL);
    CHECK(kw_crash_sync() == KW_OK && kw_crash_get(NULL) != NULL && memcmp(area, record, sizeof(record) - 4u) == 0);
    CHECK(kw_crash_resets() == 2 && age() == 127 && env_tail()->magic == KW_CRASH_SAVED);

    /* A read that fails leaves no record and the count.
     * 읽기가 실패하면 기록은 없고 횟수는 남는다. */
    env_power_on(0x5A);
    CHECK(start(KW_BOOT_RESET_WATCHDOG) == 1);
    store.calls = 0;
    store.fail_at = 1;
    CHECK(kw_crash_sync() == KW_EIO && kw_crash_get(NULL) == NULL && kw_crash_resets() == 1);

    /* The power fails in every step of a save.
     * 저장의 각 단계에서 전원을 끊는다. */
    for (cut_at = 1; cut_at <= steps; cut_at++) {
        env_power_on(0);
        (void)start(KW_BOOT_RESET_POWER);
        kw_crash_capture_fault(&f);
        CHECK(start(KW_BOOT_RESET_SOFTWARE) == 1);
        store.calls = 0;
        store.fail_at = cut_at;
        CHECK(kw_crash_sync() == KW_EIO && env_tail()->magic == KW_CRASH_NEW && kw_crash_get(NULL) != NULL);
        memcpy(record, area, sizeof(record));
        env_power_on(0x77);
        store.fail_at = 0;
        CHECK(start(KW_BOOT_RESET_POWER) == 0 && kw_crash_sync() == KW_OK);
        CHECK(cut_at == steps ? kw_crash_get(NULL) != NULL && memcmp(area, record, sizeof(record) - 8u) == 0 : kw_crash_get(NULL) == NULL);
    }

    check_read_back();
    check_cut_loses_both(steps);
    check_reset_in_save(steps);
    CHECK(start(KW_BOOT_RESET_POWER) == 0 && kw_crash_sync() == KW_OK);

    /* Clear: both are gone. An error of the partition is told, the record in RAM is gone all the same.
     * 지우면 둘 다 사라진다. 파티션 오류는 보고하지만 RAM의 기록은 지운다. */
    CHECK(kw_crash_get(NULL) != NULL && kw_crash_clear() == KW_OK && kw_crash_get(NULL) == NULL);
    env_power_on(0);
    CHECK(kw_crash_sync() == KW_OK && kw_crash_get(NULL) == NULL);
    kw_crash_capture_fault(&f);
    store.calls = 0;
    store.fail_at = 1;
    CHECK(kw_crash_clear() == KW_EIO && kw_crash_get(NULL) == NULL);
    store.fail_at = 0;
}

static void test_save_action(void)
{
    kw_fault_info_t f = env_fault(&faulty, 0x20001000u, 0);

    env_power_on(0);
    kw_crash_capture_fault(&f);
    kw_crash_set_action(KW_RECOVER_UNLOAD);
    CHECK(kw_crash_sync() == KW_OK);
    kw_crash_set_action(KW_RECOVER_RESET);     /* the worker could not unload the module
                                                * 작업 스레드가 모듈을 언로드하지 못했다 */
    CHECK(kw_crash_resets() == 1 && env_tail()->magic == KW_CRASH_NEW);
    CHECK(start(KW_BOOT_RESET_SOFTWARE) == 1 && kw_crash_get(NULL)->action == KW_RECOVER_RESET);
}

static volatile uint32_t read_round, crash_round;
static void let_it_crash(void) { __atomic_store_n(&read_round, read_round + 1u, __ATOMIC_RELEASE); }

/* A second core faults, sooner or later after the read, and survives it.
 * 읽은 뒤 얼마 지나지 않아 또는 한참 뒤에 두 번째 코어에서 폴트가 발생하고 실행은 계속된다. */
static void *crash_beside_read(void *arg)
{
    kw_fault_info_t f = env_fault(NULL, PC_B, KW_DT_DATA_RAM_BASE);
    const uint32_t *core = arg;
    uint32_t round;
    volatile uint32_t spin;

    env_core = *core + 1u;
    for (round = 1;; round++) {
        while (__atomic_load_n(&read_round, __ATOMIC_ACQUIRE) < round)
            sched_yield();
        if (read_round == ~0u)
            return NULL;
        for (spin = 0; spin < round * 7u % 1500u; spin++)
            ;
        kw_crash_capture_fault(&f);
        kw_crash_set_action(KW_RECOVER_KILL);
        __atomic_store_n(&crash_round, round, __ATOMIC_RELEASE);
    }
}

/* The record comes back while another core crashes: it is one of the two, whole.
 * 다른 코어에서 크래시가 나는 동안 기록을 복원한다. 결과는 두 기록 중 하나의 온전한 내용이다. */
static void test_read_back_race(void)
{
    static uint8_t copy[KW_CFG_CRASH_SIZE];
    uint32_t reader, faulting, round, bad = 0;
    pthread_t t;

    if (KW_CFG_NUM_CORES == 1)
        return;
    saved_and_off(PC_A);
    memcpy(copy, store.mem, sizeof(copy));
    for (reader = 0; reader < 2; reader++) {
        faulting = 1u - reader;
        read_round = crash_round = 0;
        env_core = reader + 1u;
        env_race = 1;
        if (pthread_create(&t, NULL, crash_beside_read, &faulting) != 0)
            abort();
        for (round = 1; round <= 1000; round++) {
            env_power_on(0x5A);
            (void)start(KW_BOOT_RESET_POWER);
            read_during = let_it_crash;
            bad += kw_crash_sync() != KW_OK;
            while (__atomic_load_n(&crash_round, __ATOMIC_ACQUIRE) < round)
                sched_yield();
            bad += !(pc_of_record() == PC_A && env_tail()->magic == KW_CRASH_SAVED) &&
                   !(pc_of_record() == PC_B && env_tail()->magic == KW_CRASH_NEW && kw_crash_get(NULL)->core == faulting);
            bad += kw_crash_resets() != 0 || memcmp(store.mem, copy, sizeof(copy)) != 0;
        }
        __atomic_store_n(&read_round, ~0u, __ATOMIC_RELEASE);
        (void)pthread_join(t, NULL);
        env_race = 0;
        env_core = 0;
    }
    CHECK(bad == 0);
    env_power_on(0);
}

static void test_save_nor(void)
{
    store.unit = 1;
    store.erase = 4096;
    check_save();
    store.erase = 128;                          /* several blocks for one area / 영역 하나에 블록 여러 개 */
    check_save();
}

static void test_save_blocks(void)
{
    store.unit = KW_CFG_CRASH_SIZE;
    store.erase = 0;
    check_save();
    store.unit = 512;                           /* the area is not a block: said, and nothing touched
                                                 * 영역이 블록과 맞지 않으면 이를 알리고 아무것도 건드리지 않는다 */
    store.calls = 0;
    kw_crash_capture(KW_CRASH_PANIC, 0, NULL, "x", 0, 0);
    CHECK(kw_crash_sync() == KW_EINVAL && kw_crash_clear() == KW_EINVAL && kw_crash_get(NULL) == NULL && store.calls == 0);
    store.unit = 1;
}

/* ---- the command --------------------------------------------------------------------------------------------------
 * 명령 */
static char out[2048];
static uint32_t out_len;

static void put(void *ctx, char c)
{
    (void)ctx;
    if (out_len < sizeof(out) - 1u)
        out[out_len++] = c;
    out[out_len] = '\0';
}

static kw_shell_t shell;

static int run(const char *command)
{
    char line[32];

    out_len = 0;
    out[0] = '\0';
    return kw_shell_exec(&shell, strcpy(line, command));
}

/* The records that tests/tools/test_crashdec.py decodes: what the device sends for them.
 * tests/tools/test_crashdec.py가 해독하는 기록에 대해 장치가 보내는 내용. */
static const char golden[] =
#include "../../tools/data/crash_golden.inc"
    ;

static void test_command(void)
{
    const kw_shell_io_t io = { .putc = put };
    kw_fault_info_t f = env_fault(NULL, 0x20001000u, KW_DT_DATA_RAM_BASE + 0x100u);
    static char all[sizeof(out) * 2u];
    uint32_t core = env_core;

    kw_shell_init(&shell, &io);
    env_power_on(0);
    (void)kw_diag_init();
    CHECK(run("crash") == KW_ENOENT && strstr(out, "$K") == NULL);
    env_core = 1;
    env_time_us = 1234567u << 10;
    kw_crash_capture_fault(&f);
    kw_crash_set_action(KW_RECOVER_RESET);
    CHECK(run("crash") == KW_OK && strncmp(out, "$KC,fc,0,3020", 9) == 0);
    strcpy(all, out);
    env_power_on(0);
    kw_crash_capture(KW_CRASH_PANIC, 0, NULL, "no sensor", 0x55AAu, 0x20002000u);
    env_time_us = 0;
    env_core = core;
    CHECK(run("crash") == KW_OK);
    strcat(all, out);
    if (strcmp(all, golden) != 0)
        printf("%s", all);
    CHECK(strcmp(all, golden) == 0);
    CHECK(run("crash what") == KW_EINVAL && kw_crash_get(NULL) != NULL && run("crash clear now") == KW_EINVAL);
    CHECK(run("crash clear") == KW_OK && kw_crash_get(NULL) == NULL && run("crash") == KW_ENOENT);
}

void kw_test_area_init(void)
{
    CHECK(kw_thread_set_affinity(NULL, 1u) == KW_OK);       /* a handler, too, stays on its core / 핸들러도 자기 코어에 남는다 */
}

KW_TESTS_BEGIN
    KW_TEST(test_fault_fields)
    KW_TEST(test_stack_words)
    KW_TEST(test_causes)
    KW_TEST(test_damage)
    KW_TEST(test_sizes)
    KW_TEST(test_other_image_saves)
    KW_TEST(test_other_image)
    KW_TEST(test_second_crash)
    KW_TEST(test_fault_inside)
    KW_TEST(test_two_cores)
    KW_TEST(test_claim_rules)
    KW_TEST(test_ledger)
    KW_TEST(test_end_without_record)
    KW_TEST(test_cache)
    KW_TEST(test_save_action)
    KW_TEST(test_read_back_race)
    KW_TEST(test_save_nor)
    KW_TEST(test_save_blocks)
    KW_TEST(test_command)
KW_TESTS_END

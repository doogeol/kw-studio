/* Host test of the updater against loss of power. Every operation is repeated with a cut in its first write, program or erase, then
 * in its second, and so on to its end; each cut leaves the unit at work in every state that the medium allows. Then the loaders
 * of the boot contract start the device from what is left (update_world.h). Whatever was cut, a complete image starts, the
 * running slot is as it was, and the slot under work is in the state that the table of rows below allows.
 * 전원 차단에 대한 업데이터 호스트 테스트다. 각 작업에서 첫 번째 쓰기, 프로그램 또는 지우기 도중에 전원을 끊고, 두 번째부터
 * 마지막까지 차례로 같은 시험을 반복한다. 차단할 때마다 작업 중인 단위를 매체에서 가능한 모든 상태로 남겨 본다. 그 뒤 부트
 * 규약의 로더가 남은 내용으로 장치를 시동한다(update_world.h). 어느 작업을 중단해도 완전한 이미지가 시동하고 실행 중이던
 * slot은 그대로이며 작업 중인 slot은 아래 표에서 허용하는 상태여야 한다. */
#include "update_run.h"

#define X_VERSION 11u                               /* of the image under work; what runs has version 10 (BL1: 3)
                                                     * 작업 중인 이미지의 버전이다. 실행 중인 버전은 10(BL1은 3)이다 */

/* ---- the cut ----
 * 전원 차단 */
/* What is left of the unit: the first or the last part of its bits has changed, or any of them; the unit holds anything, or
 * cannot be read. share: how much of it, of 4096. cache: what the device had not been told to write to its medium is lost, with
 * share 4096 only what came before this unit. An erase works on all cells of a sector at once: any of them may be done first.
 * 차단 뒤 단위의 상태다. 앞부분이나 뒷부분 또는 임의의 비트가 바뀌거나, 임의의 값이 들어가거나, 읽을 수 없게 된다. share는
 * 바뀐 비율을 4096분율로 표시한다. cache 모드에서는 매체에 쓰라고 장치에 지시하지 않은 내용이 사라진다. share가 4096이면 이
 * 단위보다 앞선 내용만 사라진다. 지우기는 섹터의 모든 셀에서 동시에 진행되므로 어느 셀이든 먼저 끝날 수 있다. */
enum left { FIRST, LAST, ANY, GARBAGE, UNREADABLE };
static const struct { enum left kind; uint16_t share; uint8_t cache; } modes[] = {
#if NOR
    /* Nothing yet (or all of the unit before), a part in order, any bits.
     * 아직 아무것도 바뀌지 않은 상태(또는 직전 단위 전체 완료), 순서대로 일부 변경, 임의의 비트 변경. */
    { FIRST, 0, 0 }, { FIRST, 1500, 0 }, { FIRST, 4000, 0 }, { LAST, 3700, 0 }, { ANY, 2048, 0 }, { ANY, 14, 0 }, { ANY, 4082, 0 },
#else
    { FIRST, 0, 0 }, { FIRST, 4096, 0 },            /* a reliable write: the old block or the new one
                                                     * 신뢰 쓰기에서는 이전 블록 또는 새 블록만 남는다 */
    { FIRST, 0, 1 }, { FIRST, 4096, 1 },            /* the same with a write cache (KW_CFG_EMMC_CACHE)
                                                     * 쓰기 캐시(KW_CFG_EMMC_CACHE)가 있어도 동일하다 */
#if !KW_CFG_EMMC_RELIABLE
    { FIRST, 1500, 0 }, { GARBAGE, 0, 0 }, { UNREADABLE, 0, 0 },
#endif
#endif
};
#define MODES ((uint32_t)(sizeof modes / sizeof modes[0]))
/* The other modes cut only where header and state record are. In the payload they would show nothing new, and take their time.
 * 다른 모드에서는 헤더와 상태 레코드가 있는 곳에서만 전원을 끊는다. 페이로드에서 끊어도 새로 확인할 내용 없이 시간만 더
 * 걸린다. */
static int every_step(uint32_t m) { return !NOR || m == 1u || m == 4u; }

static jmp_buf power_off;
static uint32_t mode, steps, cut_at;                /* cut_at: the step that is cut, 1 the first; 0: none
                                                     * cut_at은 전원을 끊는 단계다. 1이 첫 단계이고 0이면 끊지 않는다 */
static uint32_t heads;                              /* step n, as bit n, is in the head of a slot: header or state record
                                                     * 비트 n으로 표시한 단계 n은 slot 앞부분의 헤더나 상태 레코드에 속한다 */
static struct { char op; uint32_t slot, off; uint8_t first; } hit;      /* where; first: the first byte that was to be written
     * 위치를 나타내며 first는 쓰려던 첫 바이트다 */

static uint32_t any(void)
{
    static uint32_t x = 1;

    x = x * 1664525u + 1013904223u;
    return x >> 16;
}
static void tear(uint8_t *at, const uint8_t *what, uint32_t len)
{
    uint32_t i, bits = len * 8u, share = bits / 8u * modes[mode].share / 512u;

    for (i = 0; i < bits; i++) {
        uint8_t bit = (uint8_t)(1u << i % 8u), to = what != NULL ? what[i / 8u] : 0xFF;

        switch (modes[mode].kind) {
        case FIRST: if (i >= share) continue; break;
        case LAST: if (i < bits - share) continue; break;
        case ANY: if (any() % 4096u >= modes[mode].share) continue; break;
        default: to = (uint8_t)any();
        }
        if (NOR && what != NULL)
            to &= at[i / 8u];                       /* a program never makes a 1 / 프로그램 작업으로는 1을 만들 수 없다 */
        at[i / 8u] = (uint8_t)((at[i / 8u] & ~bit) | (to & bit));
    }
}
#if !NOR
/* The power fails before the cache was written. `but`: this block had been written all the same, out of order.
 * 캐시를 기록하기 전에 전원이 끊긴다. `but`이 가리키는 블록은 순서를 앞당겨 이미 쓴 경우다. */
static void cache_lose(const uint8_t *but)
{
    uint32_t i;

    for (i = 0; i < ncache; i++)
        if (cache[i].at != but)
            memcpy(cache[i].at, cache[i].old, 512);
    ncache = 0;
}
#endif
/* The hook of update_world.h: a write is one step per page or block, an erase one per sector of 4 KiB.
 * update_world.h의 훅이다. 쓰기는 페이지나 블록 하나당 한 단계이고 지우기는 4 KiB 섹터 하나당 한 단계다. */
static void count_steps(uint32_t slot, uint32_t off, const uint8_t *what, uint32_t len)
{
    uint32_t unit = !NOR ? 512 : what != NULL ? 256 : 4096, at, i, n;

    CHECK(NOR || len == 512u);                      /* only a write of one block is a reliable one
                                                     * 블록 하나만 쓸 때만 신뢰 쓰기가 된다 */
    if (cut_at == 0u || cut_at > steps + (len + unit - 1u) / unit) {
        steps += (len + unit - 1u) / unit;
        return;
    }
    for (at = 0; ; at += n) {                       /* the units before the one that is cut are done
                                                     * 전원을 끊는 단위 앞의 단위들은 완료됐다 */
        n = len - at < unit ? len - at : unit;
        if (++steps == cut_at)
            break;
        for (i = at; i < at + n; i++)
            raw(slot)[off + i] = what != NULL ? raw(slot)[off + i] & what[i] : 0xFF;
    }
    hit.op = what != NULL ? 'w' : 'e';
    hit.slot = slot;
    hit.off = off + at;
    hit.first = what != NULL ? what[at] : 0;
#if NOR
    if (!nor_chip_protected(&hw, (uint32_t)(raw(slot) - nor_bytes) + off + at, n))
        tear(raw(slot) + off + at, what != NULL ? what + at : NULL, n);
#else
    tear(raw(slot) + off + at, what + at, n);
    *bad_block(slot, off + at) = modes[mode].kind == UNREADABLE;
    if (modes[mode].cache)
        cache_lose(modes[mode].share != 0u ? raw(slot) + off + at : NULL);
#endif
    heads |= (uint32_t)(hit.off < 4096u) << cut_at;
    longjmp(power_off, 1);
}

/* ---- the rows ----
 * 표의 각 행 */
enum row { CHECKING, DESTROY, PAYLOAD, STATE, HEADER, INSTALLED, TRIAL_WORD, TRIAL_SENT, TRIED_WORD, CAME_BACK, TRIAL_OFF,
           CONFIRM_WORD, CONFIRMED, NEW_DEVICE, TIDY, REVOKE, MIRROR, MIRRORED, ROWS };
static const char *const row_name[ROWS] = {
    "header check", "destroy header, erase", "payload", "state record", "header", "between finish and trial", "trial word",
    "trial word written", "tried word, by a BL1", "tried word, by the updater", "trial running, power lost", "confirm word",
    "confirmed", "confirm words of a new device", "header of the higher image after a downgrade", "revoke", "BL1 mirror",
    "BL1 mirror complete" };
static uint32_t rows[ROWS], row;

/* ---- scenes ----
 * 시험 상황 */
#define KEPT 0x4000u                                /* bytes of a slot that the images of this test reach
                                                     * 이 테스트의 이미지가 사용하는 slot 바이트 수 */
static uint8_t kept[5][KEPT];
static uint32_t kept_ram[BOOT_STUB_WORDS];
static uint32_t type, x, r, with_bl1, version;      /* image type; slot under work and running slot; version for the slot x
                                                     * 이미지 종류, 작업 중인 slot과 실행 중인 slot, slot x의 버전 */
static uint32_t was_state, was_chosen;              /* of the slot x before; does it start if nothing changes?
                                                     * 이전 slot x의 상태와 그대로 두면 시동하는지 여부 */
static const char *scene;

static void the_image(uint32_t v) { image(type, version = v, 1000); }

/* Stops the sweep behind the first failure of a scene: the rest would say the same.
 * 같은 상황에서 첫 실패가 나오면 순회 검사를 끝낸다. 나머지 결과도 같기 때문이다. */
static int fine(uint32_t failed_before, uint32_t n, int cut)
{
    if (failures == (int)failed_before)
        return 1;
    printf("  FAIL %s, type %u, %s, version %u, old state %u: %s %u of mode %u (%c slot %u offset %u), row \"%s\"\n", scene, type,
           with_bl1 ? "BL1 path" : "direct path", version, was_state, cut ? "cut" : "after step", cut ? n : n - 1u, mode,
           cut ? hit.op : '-', hit.slot, hit.off, row_name[row]);
    return 0;
}
/* Medium, RAM and image file as they were when the sweep began.
 * 순회를 시작할 때의 매체, RAM, 이미지 파일. */
static void again(void)
{
    uint32_t slot;

    for (slot = 1; slot <= 4u; slot++)
        memcpy(raw(slot), kept[slot], KEPT);
    memcpy(boot_stub_ram, kept_ram, sizeof kept_ram);
    the_image(version);
#if NOR
    nor_chip_power_cycle(&hw);
#else
    memset(unreadable, 0, sizeof unreadable);
    ncache = 0;
#endif
}
/* Everything is as after the last reset, and the firmware has not begun: from here work() runs, once per step and mode. check()
 * is called when the power is gone; cut: it went in a step, else after the last. Returns the number of steps, 0 after a failure, and
 * leaves everything as it was.
 * 마지막 리셋 직후와 같은 상태이고 펌웨어는 아직 시작하지 않았다. 여기서 단계와 모드마다 work()를 한 번씩 실행한다. 전원이
 * 끊기면 check()를 호출한다. cut이면 단계 도중에, 아니면 마지막 단계 뒤에 끊겼다. 단계 수를 반환하고 실패하면 0을 반환한다.
 * 모든 상태는 원래대로 되돌린다. */
static uint32_t sweep(const char *name, void (*work)(void), void (*check)(int cut))
{
    static volatile uint32_t m, n, last;
    static volatile int cut;
    uint32_t slot, failed_before = (uint32_t)failures;

    scene = name;
    for (slot = 1; slot <= 4u; slot++)
        memcpy(kept[slot], raw(slot), KEPT);
    memcpy(kept_ram, boot_stub_ram, sizeof kept_ram);
    heads = 0;
    last = ~0u;                                     /* the first mode finds it: the run that is not cut any more
                                                     * 첫 모드에서 더 이상 도중에 전원이 끊기지 않는 실행을 찾는다 */
    for (m = 0; m < MODES; m++) {
        for (n = 1; n <= last; n++) {
            if (m != 0u && !every_step(m) && !((heads >> n) & 1u))
                continue;
            again();
            memset(&hit, 0, sizeof hit);
            mode = m;
            steps = 0;
            cut_at = n;
            cut = 1;
            power = count_steps;
            if (setjmp(power_off) == 0) {
                work();
                cut = 0;
#if !NOR
                cache_lose(NULL);                   /* what was reported as done has to stay
                                                     * 완료로 보고한 내용은 유지되어야 한다 */
#endif
            }
            power = NULL;
            check(cut);
            if (!fine(failed_before, n, cut)) {
                again();
                return 0;
            }
            if (!cut)
                last = n - 1u;
        }
    }
    CHECK(last < 32u);
    again();
    return last;
}

static int same(uint32_t slot) { return readable(slot, 0, KEPT) && memcmp(raw(slot), kept[slot], KEPT) == 0; }
static int old_header(uint32_t slot) { return readable(slot, 0, 512) && memcmp(raw(slot), kept[slot], 128) == 0; }
static int whole(uint32_t slot) { return readable(slot, 0, 512) && memcmp(raw(slot), file, 128) == 0; }
/* The image of `file` can start from the slot, which has these state words.
 * `file`의 이미지는 이 상태 워드들이 있는 slot에서 시동할 수 있다. */
static int complete(uint32_t slot, uint32_t with)
{
    return whole(slot) && readable(slot, 4096, file_len - 4096u) && memcmp(raw(slot) + 4096, file + 4096, file_len - 4096u) == 0 &&
           get_words(slot) == with;
}
static uint32_t words(uint32_t slot) { return readable(slot, 0, 1024) ? get_words(slot) : 0; }
static uint32_t runs(void) { return type == 1u ? handed.bl1_slot : handed.fw_slot; }
static uint32_t run_how(void) { return type == 1u ? handed.bl1_how : handed.fw_how; }

/* The power is back, up to the first instruction of the firmware. Returns the slot that the stage of `type` runs from.
 * 전원이 돌아와 펌웨어의 첫 명령 직전까지 진행한다. `type`에 해당하는 단계가 실행되는 slot을 반환한다. */
static uint32_t power_back(void)
{
    static uint32_t seed;

#if NOR
    nor_chip_power_cycle(&hw);
#endif
    boot_stub_power_on(++seed);
    CHECK(loaders(KW_BOOT_RESET_POWER) != 0 && loads(handed.fw_slot) && (handed.bl1_slot == 0u || loads(handed.bl1_slot)));
    CHECK(!with_bl1 || handed.bl1_slot != 0u);
    return runs();
}
/* The same with the start of the firmware; the slot is the expected one, and confirmed.
 * 펌웨어 시동까지 진행하는 경우다. 예상한 slot에서 실행되고 확정된 상태다. */
static void starts(uint32_t slot)
{
    CHECK(power_back() == slot && run_how() == 1u);
    CHECK(start() == KW_OK && kw_update_result() == KW_UPD_R_NONE);
}

/* The next update goes through, from its first byte to a confirmed start: a cut leaves nothing that is in its way.
 * 다음 업데이트는 첫 바이트부터 확정 시동까지 완료된다. 전원 차단이 다음 업데이트를 막는 흔적을 남기지 않는다. */
static void next_update(uint32_t flags, uint32_t v)
{
    uint32_t slot;

    CHECK(kw_update_confirm() == KW_OK);
    image(type, v, 700);
    if (KW_CFG_BOOT_NO_RETAINED_RAM && (type == 1u || !with_bl1))
        flags |= KW_UPDATE_F_CONFIRMED;
    CHECK(kw_update_begin(&u, type, flags) == KW_OK);
    slot = u.slot;
    CHECK(send(512) == KW_OK && holds_file(slot, (flags & KW_UPDATE_F_CONFIRMED) ? CONFIRM : TRIAL));
    if (!(flags & KW_UPDATE_F_CONFIRMED)) {
        if (KW_CFG_BOOT_NO_RETAINED_RAM)            /* a BL1 goes by the word / BL1은 워드에 따라 판단한다 */
            CHECK(power_back() == slot && run_how() == 2u);
        else
            CHECK(trial(slot, 3) == 1 && loaders(KW_BOOT_RESET_SOFTWARE) != 0u && runs() == slot && run_how() == 2u);
        CHECK(start() == KW_OK && kw_update_confirm() == KW_OK);
    }
    starts(slot);
}
/* Only in some of the modes: it takes longer than the cut itself.
 * 전원을 끊는 시험 자체보다 오래 걸려 일부 모드에서만 수행한다. */
static int now_and_then(void) { return every_step(mode); }

/* A device whose stage of type t runs, confirmed, from slot r; the other slot x is empty.
 * 종류 t인 단계가 slot r에서 확정 상태로 실행 중인 장치다. 다른 slot x는 비어 있다. */
static void device(uint32_t t, uint32_t bl1)
{
    type = t;
    with_bl1 = bl1;
    r = t == 1u ? 1 : 3;
    x = r + 1u;
    blank();
    if (bl1) {
        place(1, 3, CONFIRM);
        place(2, 2, CONFIRM);
    }
    place(3, 10, CONFIRM);
    place(4, 9, CONFIRM);
    memset(raw(x), NOR ? 0xFF : 0, room(x));
}
/* Every slot but the one under work is untouched.
 * 작업 중인 slot 외에는 건드리지 않는다. */
static void others_are_same(uint32_t but)
{
    uint32_t slot;

    for (slot = 1; slot <= 4u; slot++)
        CHECK(slot == but || same(slot));
}

/* ---- installation ----
 * 설치 */
static uint32_t install_flags;

static void work_check(void)
{
    CHECK(start() == KW_OK && kw_update_begin(&u, type, install_flags) == KW_OK && u.slot == x);
    CHECK(kw_update_write(&u, file, 511) == KW_OK);
}
static void work_install(void)
{
    CHECK(start() == KW_OK && install(type, install_flags, 512) == KW_OK);
}
static void check_install(int cut)
{
    uint32_t ready = (install_flags & KW_UPDATE_F_CONFIRMED) ? KW_UPD_CONFIRMED : KW_UPD_PENDING, is, now, next;

    row = !cut ? (steps ? INSTALLED : CHECKING) : hit.op == 'e' || (hit.off < 4096u && hit.first == 0u) ? DESTROY :
          hit.off >= 4096u ? PAYLOAD : hit.off >= 512u ? STATE : HEADER;
    rows[row]++;
    CHECK(!cut || hit.slot == x);
    others_are_same(x);
    is = row >= HEADER && whole(x);
    CHECK(is || row != INSTALLED);
    CHECK(!is || complete(x, ready == KW_UPD_CONFIRMED ? CONFIRM : TRIAL));  /* no header without its word (contract 4.2)
         * 워드가 없으면 헤더도 없다(규약 4.2) */
    CHECK(row != CHECKING || same(x));
    CHECK(row > DESTROY || !old_header(x) || was_state == KW_UPD_EMPTY || same(x));     /* no header beside less than its image
         * 이미지가 불완전하면 헤더도 없다 */
    now = row <= DESTROY && old_header(x) && was_state != KW_UPD_EMPTY;
    next = (is && ready == KW_UPD_CONFIRMED) || (now && was_chosen) ? x : r;
    if (is && ready == KW_UPD_PENDING && with_bl1 && type == 2u) {      /* the BL1 tries it: once, nobody has named seconds
         * BL1이 한 번 시험한다. 워치독 시간을 초 단위로 지정한 곳은 없다 */
        CHECK(power_back() == x && run_how() == 2u && !(handed.flags & KW_BOOT_F_WDT));
        CHECK(start() == KW_OK && kw_update_result() == KW_UPD_R_TRIAL && kw_boot_trial_pending() == 1);
        ready = KW_UPD_TRIED;
    }
    starts(next);
    CHECK(is ? state(x) == ready : now ? state(x) == was_state : state(x) < KW_UPD_NEW);
    if (!cut) {                                                     /* nor does a reset that keeps the RAM start more
         * RAM을 유지하는 리셋에서도 더 시동하지 않는다 */
        CHECK(loaders(KW_BOOT_RESET_SOFTWARE) != 0u && runs() == next && start() == KW_OK);
    }
    if (now_and_then())
        next_update(0, 100);
}
static void test_install(uint32_t t, uint32_t bl1, uint32_t flags)
{
    /* What the slot held: nothing, an older image, failed trials (the second one of the image that is installed again), an image
     * that was never tried, one that waits, and a higher confirmed one that a loader could not read the last time.
     * slot의 기존 내용은 빈 상태, 이전 이미지, 실패한 시험들(두 번째는 다시 설치할 이미지), 시험한 적 없는 이미지, 대기 중인
     * 이미지, 지난번에 로더가 읽지 못한 상위 버전의 확정 이미지다. */
    static const struct { uint32_t version, words; enum kw_update_state state; } old[] = {
        { 0, 0, KW_UPD_EMPTY }, { 1, CONFIRM, KW_UPD_CONFIRMED }, { 12, TRIAL | TRIED, KW_UPD_TRIED },
        { X_VERSION, TRIAL | TRIED, KW_UPD_TRIED }, { 12, 0, KW_UPD_NEW }, { 12, TRIAL, KW_UPD_PENDING },
        { 50, CONFIRM, KW_UPD_CONFIRMED } };
    uint32_t i;

    install_flags = flags;
    for (i = 0; i < sizeof old / sizeof old[0]; i++) {
        if (old[i].state == KW_UPD_PENDING && bl1 && t == 2u)
            continue;                                               /* a BL1 would have tried it / BL1이었다면 시험했을 것이다 */
        device(t, bl1);
        if (old[i].version != 0u) {
            the_image(old[i].version);
            put(x, old[i].words);
        }
        was_state = old[i].state;
        was_chosen = old[i].version == 50u;
        CHECK(start_as(MEDIUM, bl1 ? 1 : 0, bl1 ? 1 : 0, 3, 1) == KW_OK && state(x) == was_state);
        boot_stub_reset(&handed);
        the_image(X_VERSION);
        CHECK(sweep("header check", work_check, check_install) == 0);
        CHECK(sweep("installation", work_install, check_install) > 5u);
    }
}

/* ---- trial ----
 * 시험 시동 */
static void work_trial(void)
{
    CHECK(start() == KW_OK && trial(x, 10) == 1);
}
/* The slot x with a state word that was cut: as expected, or, after a plain write to an eMMC, without any word or unreadable.
 * 상태 워드를 쓰다 전원이 끊긴 slot x는 예상한 상태다. 단, eMMC 일반 쓰기 뒤에는 워드가 모두 없거나 읽을 수 없을 수도 있다. */
static void still(uint32_t expected)
{
    uint32_t is = state(x);

    if (is != expected)
        CHECK(!NOR && !KW_CFG_EMMC_RELIABLE && is == KW_UPD_NEW && look_at(x).reject == (readable(x, 512, 512) ? 0 : 0x10u));
}
/* A trial is on its way: x starts once with this reset, and never again without another kw_update_trial().
 * 시험이 예정돼 있다. 이번 리셋으로 x를 한 번 시동하고 kw_update_trial()을 다시 호출하기 전에는 더 시동하지 않는다. */
static void starts_once(uint32_t reason)
{
    CHECK(loaders(reason) != 0u && runs() == x && run_how() == 2u && loads(x));
    CHECK(start() == KW_OK && kw_update_result() == KW_UPD_R_TRIAL);
    starts(r);
    CHECK(state(x) == (with_bl1 && type == 2u ? KW_UPD_TRIED : KW_UPD_PENDING));
}
/* The slot x after a word that was cut: no image, or one that can be tried (again), or one that has had its trial, or nobody knows.
 * 워드 쓰기가 중단된 뒤 slot x의 상태는 이미지 없음, 시험 부팅 가능(재시험 포함), 이미 시험 부팅함, 상태 불명 중 하나다. */
static void try_again(void)
{
    uint32_t is = state(x);

    CHECK(kw_boot_trial_pending() == 0);
    if (is < KW_UPD_NEW) {
        CHECK(trial(x, 0) == KW_ENOENT);
    } else if (!readable(x, 512, 512)) {
        CHECK(is == KW_UPD_NEW && trial(x, 0) == KW_EIO && !readable(x, 512, 512));
    } else if (is == KW_UPD_TRIED) {
        CHECK(trial(x, 0) == KW_EPERM);
    } else {
        CHECK(trial(x, 0) == 1);
        starts_once(KW_BOOT_RESET_SOFTWARE);
    }
    if (now_and_then())
        next_update(0, 100);
}
static void check_trial(int cut)
{
    uint32_t set = words(x) & TRIAL;

    row = cut ? TRIAL_WORD : TRIAL_SENT;
    rows[row]++;
    CHECK(!cut || (hit.slot == x && hit.off / 512u == 1u));
    CHECK((cut || set) && !(words(x) & ~(uint32_t)TRIAL));
    others_are_same(x);
    if (set && with_bl1 && type == 2u) {                            /* the BL1 tries it, without the seconds of the request
         * BL1은 요청에 있는 초 단위 시간 없이 시험한다 */
        CHECK(power_back() == x && run_how() == 2u && !(handed.flags & KW_BOOT_F_WDT));
        CHECK(start() == KW_OK && kw_update_result() == KW_UPD_R_TRIAL);
        starts(r);
        CHECK(state(x) == KW_UPD_TRIED);
    } else {
        starts(r);
        still(set ? KW_UPD_PENDING : KW_UPD_NEW);
    }
    try_again();
}

/* The BL1 marks the slot and starts it.
 * BL1이 slot에 표시한 뒤 시동한다. */
static void work_bl1(void)
{
    CHECK(loaders(KW_BOOT_RESET_SOFTWARE) == x && handed.fw_how == 2 && start() == KW_OK && kw_update_result() == KW_UPD_R_TRIAL);
}
static void check_bl1(int cut)
{
    uint32_t is = words(x);

    row = cut ? TRIED_WORD : TRIAL_OFF;
    rows[row]++;
    CHECK(!cut || (hit.slot == x && hit.off / 512u == 1u));
    CHECK(cut || is == (TRIAL | TRIED));
    others_are_same(x);
    if (is == TRIAL) {                                              /* nothing has started yet: once more
         * 아직 시동한 것이 없으므로 한 번 더 한다 */
        CHECK(power_back() == x && run_how() == 2u && words(x) == (TRIAL | TRIED));
        CHECK(start() == KW_OK);
    }
    starts(r);
    still(KW_UPD_TRIED);
    try_again();
}

/* The trial runs, and the power goes: the ROM's request is lost with it.
 * 시험 중 전원이 끊기면 ROM의 요청도 함께 사라진다. */
static void work_running(void)
{
    CHECK(start() == KW_OK && kw_update_result() == KW_UPD_R_TRIAL && kw_boot_trial_pending() == 1);
}
static void check_running(int cut)
{
    row = TRIAL_OFF;
    rows[row]++;
    CHECK(!cut && steps == 0u);
    others_are_same(0);
    starts(r);
    CHECK(state(x) == (with_bl1 && type == 2u ? KW_UPD_TRIED : KW_UPD_PENDING));
    try_again();
}
/* The watchdog brought r back; it marks the slot if no BL1 has.
 * 워치독이 r로 복귀시켰다. BL1이 표시하지 않았다면 r이 slot에 표시한다. */
static void work_back(void)
{
    CHECK(start() == KW_OK && kw_update_result() == KW_UPD_R_RETURNED && state(x) == KW_UPD_TRIED);
}
static void check_back(int cut)
{
    uint32_t is = words(x);

    row = CAME_BACK;
    rows[row]++;
    CHECK(!cut || (hit.slot == x && hit.off / 512u == 1u));
    CHECK(cut || is == (TRIAL | TRIED));
    others_are_same(x);
    starts(r);
    still(is == TRIAL ? KW_UPD_PENDING : KW_UPD_TRIED);
    try_again();
}
static void test_trial(uint32_t t, uint32_t bl1)
{
    uint32_t marked = bl1 && t == 2u;

    device(t, bl1);
    the_image(X_VERSION);
    put(x, 0);
    was_state = KW_UPD_NEW;
    boot_stub_power_on(3);                                          /* no request of an earlier test in the RAM
         * RAM에 이전 테스트의 요청이 없다 */
    CHECK(loaders(KW_BOOT_RESET_POWER) == 3u);
    CHECK(sweep("trial", work_trial, check_trial) == 1);

    put(x, TRIAL);                                                  /* what kw_update_finish() leaves: no step is left to cut
         * kw_update_finish()가 끝난 상태라 전원을 끊을 단계가 남지 않았다 */
    was_state = KW_UPD_PENDING;
    CHECK(sweep("trial of what was installed", work_trial, check_trial) == 0);

    put(x, 0);
    CHECK(power_on(3) == KW_OK && trial(x, 10) == 1);
    if (marked) {
        CHECK(sweep("mark of the BL1", work_bl1, check_bl1) == 1);
        put(x, 0);
        CHECK(power_on(3) == KW_OK && trial(x, 10) == 1);
    }
    CHECK(loaders(KW_BOOT_RESET_SOFTWARE) != 0u && runs() == x);
    CHECK(sweep("running trial", work_running, check_running) == 0);

    put(x, 0);
    CHECK(power_on(3) == KW_OK && trial(x, 10) == 1 && loaders(KW_BOOT_RESET_SOFTWARE) != 0u && runs() == x && start() == KW_OK);
    CHECK(loaders(KW_BOOT_RESET_WATCHDOG) == 3u && runs() == r);
    CHECK(sweep("trial that came back", work_back, check_back) == (marked ? 0u : 1u));
}

/* ---- confirmation ----
 * 확정 */
static void work_confirm(void)
{
    CHECK(start() == KW_OK && kw_update_confirm() == KW_OK && kw_boot_trial_pending() == 0);
}
static void check_confirm(int cut)
{
    uint32_t set = words(x) & CONFIRM, up = version > (type == 1u ? 3u : 10u), left = up || old_header(r);

    row = !cut ? CONFIRMED : hit.slot == x ? CONFIRM_WORD : TIDY;
    rows[row]++;
    CHECK(cut || set);
    CHECK(!cut || (hit.slot == x ? hit.off / 512u == 1u : !up && set && hit.slot == r && hit.off == 0u));
    CHECK(!up || same(r));
    CHECK(hit.slot != x || same(r));                                /* the old image goes only behind the word of the new one
         * 새 이미지의 워드를 쓴 뒤에만 이전 이미지를 제거한다 */
    CHECK(!left || same(r));
    if (!set) {
        starts(r);
        still(with_bl1 && type == 2u ? KW_UPD_TRIED : KW_UPD_PENDING);
        try_again();
        return;
    }
    starts(up || !left ? x : r);
    if (!up && left) {                                              /* the downgrade is not complete, and nobody completes it
         * 다운그레이드가 끝나지 않았고 마저 처리할 주체도 없다 */
        ncalls = 0;
        CHECK(kw_update_confirm() == KW_OK && changes(0) == 0u && state(x) == KW_UPD_CONFIRMED && state(r) == KW_UPD_CONFIRMED);
        next_update(KW_UPDATE_F_DOWNGRADE, version);
    } else if (now_and_then()) {
        next_update(0, 100);
    }
}
static void test_confirm(uint32_t t, uint32_t bl1, uint32_t v)
{
    device(t, bl1);
    the_image(v);
    put(x, 0);
    was_state = KW_UPD_PENDING;
    CHECK(power_on(3) == KW_OK && trial(x, 10) == 1 && loaders(KW_BOOT_RESET_SOFTWARE) != 0u && runs() == x && run_how() == 2u);
    CHECK(sweep("confirmation", work_confirm, check_confirm) == (v > (t == 1u ? 3u : 10u) ? 1u : 2u));
}

/* Neither firmware is confirmed, and a new BL1 is on trial: two words, the one of the BL1 first.
 * 두 펌웨어 모두 확정되지 않았고 새 BL1을 시험 중이다. 워드 두 개 중 BL1 워드를 먼저 쓴다. */
static void check_both(int cut)
{
    uint32_t bl1 = words(2) & CONFIRM, fw = words(3) & CONFIRM;

    row = cut ? CONFIRM_WORD : CONFIRMED;
    rows[row]++;
    CHECK(cut ? hit.off / 512u == 1u && (hit.slot == 2u || bl1) : bl1 && fw);
    CHECK((!fw || bl1) && same(1) && same(4));
    CHECK(power_back() == (bl1 ? 2u : 1u) && handed.bl1_how == 1 && handed.fw_slot == 3u);
    CHECK(handed.fw_how == (fw ? 1 : 3) && start() == KW_OK);
    CHECK(kw_update_result() == (fw ? KW_UPD_R_NONE : KW_UPD_R_LAST_RESORT) && kw_update_confirm() == KW_OK);
    starts(bl1 ? 2 : 1);
    CHECK(handed.fw_how == 1 && kw_update_result() == KW_UPD_R_NONE);
}
static void test_confirm_both(void)
{
    device(1, 1);
    place(3, 10, 0);
    place(4, 9, 0);
    the_image(X_VERSION);
    put(2, 0);
    was_state = KW_UPD_PENDING;
    CHECK(power_on(3) == KW_OK && trial(2, 10) == 1 && loaders(KW_BOOT_RESET_SOFTWARE) == 3 && handed.bl1_slot == 2);
    CHECK(sweep("confirmation of both", work_confirm, check_both) == 2);
}

/* ---- revocation ----
 * 취소 */
static void work_revoke(void)
{
    CHECK(start() == KW_OK && kw_update_revoke(x) == KW_OK);
}
static void check_revoke(int cut)
{
    uint32_t left = old_header(x);

    row = REVOKE;
    rows[row]++;
    CHECK((cut || !left) && (!left || same(x)));
    others_are_same(x);
    starts(left && was_chosen ? x : r);
    CHECK(left ? state(x) == was_state : state(x) < KW_UPD_NEW);
    if (now_and_then())
        next_update(0, 100);
}
static void test_revoke(uint32_t t, uint32_t bl1)
{
    uint32_t v;

    for (v = 1; v <= 50u; v += 49u) {
        device(t, bl1);
        the_image(v);
        put(x, CONFIRM);
        was_state = KW_UPD_CONFIRMED;
        was_chosen = v == 50u;
        CHECK(start_as(MEDIUM, bl1 ? 1 : 0, bl1 ? 1 : 0, 3, 1) == KW_OK);
        boot_stub_reset(&handed);
        CHECK(sweep("revocation", work_revoke, check_revoke) == 1);
    }
}

/* ---- the copy of the BL1 ----
 * BL1 복사 */
static void work_mirror(void)
{
    CHECK(start() == KW_OK && kw_update_mirror_bl1() == KW_OK);
}
static void check_mirror(int cut)
{
    uint32_t is = whole(1), left = old_header(1);

    row = cut ? MIRROR : MIRRORED;
    rows[row]++;
    others_are_same(1);
    CHECK((cut || is) && (!left || same(1)));
    CHECK(!is || complete(1, CONFIRM));                             /* the copy never waits for a word
         * 사본은 워드를 기다리지 않는다 */
    starts(is ? 1 : 2);
    CHECK(handed.bl1_version == X_VERSION);
    CHECK(is || left ? state(1) == KW_UPD_CONFIRMED : state(1) < KW_UPD_NEW);
    CHECK(kw_update_mirror_bl1() == KW_OK);
    if (now_and_then())
        next_update(0, 100);
}
static void test_mirror(void)
{
    device(1, 1);
    the_image(X_VERSION);
    put(2, CONFIRM);
    was_state = KW_UPD_CONFIRMED;
    CHECK(loaders(KW_BOOT_RESET_POWER) == 3u && handed.bl1_slot == 2);
    CHECK(sweep("mirror", work_mirror, check_mirror) > 5u);
}

/* ---- a device fresh from the factory: one BL1, one firmware, no word ----
 * 출고 직후 장치에는 BL1 하나와 펌웨어 하나가 있고 워드는 없다 */
static void check_new_device(int cut)
{
    uint32_t fw = words(3) & CONFIRM;

    row = NEW_DEVICE;
    rows[row]++;
    CHECK((cut || fw) && same(2) && same(4));
    /* Whatever a plain write has left of a state block, there is no other image: both start, and the words are written anew.
     * 일반 쓰기 후 상태 블록이 어떻게 남았든 다른 이미지가 없으므로 둘 다 부팅하고 워드를 새로 쓴다. */
    CHECK((readable(1, 512, 512) && readable(3, 512, 512)) || (!NOR && !KW_CFG_EMMC_RELIABLE));
    CHECK(loaders(KW_BOOT_RESET_POWER) == 3u && loads(3) && handed.bl1_slot == 1);
    CHECK(handed.bl1_how == ((words(1) & CONFIRM) ? 1 : 3) && handed.fw_how == (fw ? 1 : 3));
    CHECK(start() == KW_OK && kw_update_confirm() == KW_OK && readable(1, 512, 512) && readable(3, 512, 512));
    CHECK(loaders(KW_BOOT_RESET_POWER) == 3u && handed.fw_how == 1 && handed.bl1_how == 1);
}
static void test_new_device(void)
{
    device(2, 1);
    blank();
    place(1, 3, 0);
    place(3, 10, 0);
    was_state = KW_UPD_EMPTY;
    CHECK(loaders(KW_BOOT_RESET_POWER) == 3u && handed.bl1_how == 3);
    CHECK(sweep("first confirmation", work_confirm, check_new_device) == 2);
}

/* ---- a write protection that the chip has stored, opened for the update only ----
 * 칩에 저장한 쓰기 보호를 업데이트할 때만 해제한다 */
#if NOR
static int protect(uint32_t len, uint32_t how_long)                 /* the first bytes of the chip; 0: nothing
     * 칩의 첫 바이트들이다. 0이면 없다 */
{
    struct kw_flash_range range = { 0, len };

    return kw_flash_protect(kw_storage[0], &range, how_long);
}
static void work_opened(void)
{
    CHECK(start() == KW_OK && kw_update_begin(&u, 2, 0) == KW_EPROT);
    CHECK(protect(0, KW_FLASH_PROT_VOLATILE) == KW_OK && install(2, 0, 512) == KW_OK);
}
static void check_opened(int cut)
{
    others_are_same(x);
    CHECK(cut || holds_file(x, KW_CFG_BOOT_NO_RETAINED_RAM ? 0 : TRIAL));
    starts(r);
    CHECK(nor_chip_protected(&hw, 0x20000, 1) && nor_chip_protected(&hw, 0x90000, 1) && kw_update_begin(&u, 2, 0) == KW_EPROT);
}
static void test_protection(void)
{
    device(2, 0);
    the_image(X_VERSION);
    was_state = KW_UPD_EMPTY;
    CHECK(loaders(KW_BOOT_RESET_POWER) == 3u && protect(0x100000, KW_FLASH_PROT_STORED) == KW_OK);
    CHECK(sweep("installation behind an opened protection", work_opened, check_opened) > 5u);
    /* A BL1 cannot mark the slot: it does not start the trial.
     * BL1은 slot에 표시할 수 없으면 시험 시동하지 않는다. */
    device(2, 1);
    the_image(X_VERSION);
    put(x, TRIAL);
    starts(r);
    CHECK(get_words(x) == TRIAL && kw_update_confirm() == KW_OK);
    CHECK(protect(0, KW_FLASH_PROT_STORED) == KW_OK);
    CHECK(power_back() == x && get_words(x) == (TRIAL | TRIED));
}
#endif

int main(void)
{
    uint32_t bl1, i, missing = 0;

    set_up();
    test_install(2, 0, KW_CFG_BOOT_NO_RETAINED_RAM ? KW_UPDATE_F_CONFIRMED : 0);
    test_install(2, 1, 0);
    test_install(1, 1, KW_CFG_BOOT_NO_RETAINED_RAM ? KW_UPDATE_F_CONFIRMED : 0);
    for (bl1 = 0; bl1 < 2u && !KW_CFG_BOOT_NO_RETAINED_RAM; bl1++) {
        test_trial(2, bl1);
        test_confirm(2, bl1, X_VERSION);
        test_confirm(2, bl1, 5);
    }
    if (!KW_CFG_BOOT_NO_RETAINED_RAM) {
        test_trial(1, 1);
        test_confirm(1, 1, X_VERSION);
        test_confirm(1, 1, 1);
        test_confirm_both();
    }
    test_new_device();
    test_revoke(2, 0);
    test_revoke(2, 1);
    test_revoke(1, 1);
    test_mirror();
#if NOR
    test_protection();
    CHECK(hw.violations == 0u && hw.one_time_sets == 0u);
#endif
    for (i = 0; i < ROWS; i++) {
        printf("%6u  %s\n", rows[i], row_name[i]);
        /* Without a request no trial.
         * 요청이 없으면 시험하지 않는다. */
        missing += rows[i] == 0u &&
                   !(i >= TRIAL_WORD && i <= TIDY && i != NEW_DEVICE && KW_CFG_BOOT_NO_RETAINED_RAM);
    }
    CHECK(missing == 0u && kw_sim_violations == 0u && failures == 0);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

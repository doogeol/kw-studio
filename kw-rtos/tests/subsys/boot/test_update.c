/* Host test of the updater (kw/update.h), built once per medium of the boot contract.
 * 부트 규약의 매체마다 한 번씩 빌드하는 업데이터(kw/update.h) 호스트 테스트. */
#include "update_run.h"
#include "vectors.h"

static uint8_t before[0x70000];

static uint32_t reject(uint32_t slot) { return look_at(slot).reject; }

/* Slot 3 runs, confirmed, version 10; slot 4 holds version 9, confirmed; no BL1.
 * slot 3에서 확정된 버전 10을 실행 중이다. slot 4에는 확정된 버전 9가 있고 BL1은 없다. */
static void fresh(void)
{
    blank();
    place(3, 10, CONFIRM);
    place(4, 9, CONFIRM);
    CHECK(power_on(3) == KW_OK && kw_update_result() == KW_UPD_R_NONE);
    ncalls = 0;
}
/* The same behind a BL1: slot 1 runs, version 3; slot 2 holds version 2; both confirmed.
 * 같은 구성에 BL1을 추가한다. slot 1에서 버전 3을 실행 중이고 slot 2에는 버전 2가 있다. 둘 다 확정됐다. */
static void fresh_bl1(void)
{
    blank();
    place(1, 3, CONFIRM);
    place(2, 2, CONFIRM);
    place(3, 10, CONFIRM);
    place(4, 9, CONFIRM);
    CHECK(power_on(3) == KW_OK && handed.bl1_slot == 1);
    ncalls = 0;
}

/* ---- the slots are closed for writing (kw/guard.h) ----
 * slot 쓰기 차단(kw/guard.h) */
static int raw_write(uint32_t slot, uint32_t off, uint32_t len)
{
    const struct kw_partition *p = kw_part_find(slot);
#if NOR
    return kw_flash_write(kw_storage[p->storage], p->start + off, before, len);
#else
    return kw_emmc_write(kw_storage[p->storage], p->hw_part, p->start + off / 512u, before, len / 512u);
#endif
}
/* Nobody writes to a slot past the updater, by the partition or by the device.
 * 파티션이나 장치 어느 쪽으로도 업데이터를 거치지 않고 slot에 쓸 수 없다. */
static void nobody_else(void)
{
    uint32_t slot, unit = KW_DT_SLOT_UNIT;

    for (slot = 1; slot <= 4u; slot++) {
        const struct kw_partition *p = kw_part_find(slot);

        CHECK(raw_write(slot, 0, 512) == KW_EPERM && raw_write(slot, STATE_AT, 512) == KW_EPERM && raw_write(slot, room(slot) - 512u, 512) == KW_EPERM);
        CHECK(part_write(p, 0, before, 512u / unit) == KW_EPERM && part_write(p, 4096u / unit, before, 512u / unit) == KW_EPERM);
#if NOR
        CHECK(kw_flash_erase(kw_storage[p->storage], p->start, 4096) == KW_EPERM);
#endif
        CHECK(part_erase(p, 0, 4096u / unit) == (NOR ? KW_EPERM : KW_OK));      /* an eMMC has nothing to erase, and nothing is
             * eMMC에는 지울 것이 없고 실제로 아무것도 지우지 않는다 */
    }
}
static void test_guards(void)
{
    const struct kw_partition *p;
    uint32_t slot, at, i;

    fresh_bl1();
    memset(before, 0, sizeof before);
    nobody_else();
    CHECK(look_at(3).state == KW_UPD_CONFIRMED && look_at(1).state == KW_UPD_CONFIRMED);
    image(2, 11, 1000);
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && u.slot == 4);
    nobody_else();
    for (at = 0; at < 4096u + 512u; at += 512u) {
        CHECK(kw_update_write(&u, file + at, 512) == KW_OK);
        nobody_else();
    }
    /* What the caller holds of the update is overwritten: another slot stays closed all the same.
     * 호출자가 보관한 업데이트 정보를 덮어써도 다른 slot은 계속 쓰기가 차단된다. */
    u.part = kw_part_find(3);
    astray = 1;
    CHECK(kw_update_write(&u, file + at, 512) == KW_EPERM && look_at(3).state == KW_UPD_CONFIRMED && kw_update_finish(&u) == KW_EINVAL);
    astray = 0;
    nobody_else();
    CHECK(install(2, 0, 512) == KW_OK && holds_file(4, word_left(2)));
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && kw_update_write(&u, file, 512) == KW_OK);
    deny = 1;                                           /* the device fails in the middle / 도중에 장치 오류가 발생한다 */
    i = 512;
    while (i < file_len && kw_update_write(&u, file + i, 512) == KW_OK)
        i += 512;
    CHECK(i < file_len && open_slots() == 0u);
    deny = 0;
    nobody_else();

    /* The checks of the offsets, against the sizes of the contract: nothing reaches the partition.
     * 규약의 크기를 기준으로 오프셋을 검사한다. 파티션까지 전달되는 요청은 없다. */
    ncalls = 0;
    for (slot = 1; slot <= 4u; slot++) {
        p = kw_part_find(slot);
        CHECK(guard_open(slot) == KW_OK);
        CHECK(slot_write(p, room(slot), before, 512) == KW_EINVAL && slot_write(p, room(slot) - 512u, before, 1024) == KW_EINVAL);
        CHECK(slot_write(p, 0xFFFFFE00u, before, 1024) == KW_EINVAL && slot_write(p, 512, before, 0xFFFFFE00u) == KW_EINVAL);
        CHECK(slot_read(p, room(slot)) == KW_EINVAL && slot_read(p, 0xFFFFFE00u) == KW_EINVAL && slot_read(p, room(slot) - 512u) == KW_OK);
        CHECK(clear_slot(p, room(slot) + 1u) == KW_EINVAL && clear_slot(p, 0) == KW_EINVAL && clear_slot(p, 4095) == KW_EINVAL);
        CHECK(clear_slot(p, 0xFFFFFFFFu) == KW_EINVAL);
#if NOR
        CHECK(slot_erase(p, room(slot), 4096) == KW_EINVAL && slot_erase(p, 4096, room(slot)) == KW_EINVAL);
#else
        CHECK(slot_write(p, 100, before, 512) == KW_EINVAL && slot_write(p, 0, before, 100) == KW_EINVAL);
#endif
        guard_close();
    }
    CHECK(ncalls == 0u && kw_guard_seen[KW_GUARD_UPDATE_L3] >= 24u);
    /* The slots that run, 1 and 3: open they take their state block and nothing else.
     * 실행 중인 slot 1과 3은 열어도 상태 블록만 쓸 수 있다. */
    for (slot = 1; slot <= 3u; slot += 2u) {
        CHECK(guard_open(slot) == KW_OK);
        CHECK(raw_write(slot, 0, 512) == KW_EPERM && raw_write(slot, 1024, 512) == KW_EPERM && raw_write(slot, 512, 1024) == KW_EPERM);
        CHECK(raw_write(slot, STATE_AT, 512) == KW_OK);
        guard_close();
        CHECK(look_at(slot).state == KW_UPD_NEW);
    }
}

/* A header may say any size: what does not fit is refused, and no slot but the one under work is touched.
 * 헤더에는 어떤 크기든 적힐 수 있다. 들어가지 않는 크기는 거부하고 작업 중인 slot 외에는 건드리지 않는다. */
static void test_sizes(void)
{
    static const uint32_t sizes[] = { 0, 1, 7, 8, 511, 512, 513, 0xFFFF, 0x10000, 0x6EDFF, 0x6EE00, 0x6EE01, 0x6EFFF, 0x6F000, 0x6F001, 0x70000,
                                      0x1C000, 0x1BFFF, 0x1C001, 0xFFFFFF, 0x1000000, 0x7FFFFFFF, 0x80000000, 0xFFFFF000, 0xFFFFFE00, 0xFFFFFFFF },
                          sigs[] = { 0, 1, 512, 4095, 4096, 4097, 0xFFFF };
    uint32_t i, k, bad = 0, taken = 0;

    fresh_bl1();
    memcpy(before, raw(3), room(3));
    for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++)
        for (k = 0; k < sizeof sigs / sizeof sigs[0]; k++) {
            const uint64_t need = ((uint64_t)sizes[i] + 511u) / 512u * 512u + (sigs[k] + 511u) / 512u * 512u;
            const int good = sizes[i] >= 8u && sigs[k] <= 4096u && need <= 0x1C000u;       /* the code RAM below the loader
                 * 로더 아래의 코드 RAM */
            int r;

            image(2, 11, 1000);
            put32(file + AT_SIZE, sizes[i]);
            put16(file + AT_SIG, sigs[k]);
            seal_file();
            CHECK(kw_update_begin(&u, 2, 0) == KW_OK && u.slot == 4);
            ncalls = 0;
            r = kw_update_write(&u, file, 512);
            bad += good != (r == KW_OK) || (good ? u.total != 4096u + need : ncalls != 0u) || open_slots() != 0u;
            if (good) {                             /* one piece that is longer than the rest / 남은 길이보다 긴 조각 하나 */
                ncalls = 0;
                bad += kw_update_write(&u, file + 512, (uint32_t)need + 4096u - 512u + 1u) != KW_EINVAL || ncalls != 0u;
                taken++;
            }
            kw_update_abort(&u);
        }
    CHECK(bad == 0u && taken > 20u && memcmp(before, raw(3), room(3)) == 0 && kw_guard_seen[KW_GUARD_UPDATE_PIECE] >= taken);
    CHECK(look_at(1).state == KW_UPD_CONFIRMED && look_at(2).state == KW_UPD_CONFIRMED);
}

/* ---- U2: states ----
 * U2 상태 */
static void put_vector(uint32_t slot, const uint8_t *head, const uint8_t *payload)
{
    memset(raw(slot), 0xFF, room(slot));
    memcpy(raw(slot), head, 128);
    memset(raw(slot) + 4096, 0, 512);
    memcpy(raw(slot) + 4096, payload, 16);
}
static void test_states(void)
{
    struct kw_update_slot s;
    uint32_t words, want;

    fresh();
    put_vector(4, vector_e1, vector_e1_payload);
    s = look_at(4);
    CHECK(s.state == KW_UPD_NEW && s.type == 2 && s.version == 0x00010002u && s.payload_size == 16 && s.hdr_crc == 0xBE78DC22u);
    CHECK(s.reject == 0 && s.running == 0 && s.tried == 0 && look_at(3).running == 1);
    memcpy(raw(4) + 512, vector_e1_confirm, 4);
    CHECK(state(4) == KW_UPD_CONFIRMED);
    memcpy(raw(4) + 512, vector_e2_confirm, 4);                         /* E5: the word of another image
         * E5는 다른 이미지의 워드다 */
    CHECK(state(4) == KW_UPD_NEW);
    memcpy(raw(4) + 512, vector_e9_state, 48);
    s = look_at(4);
    CHECK(s.state == KW_UPD_TRIED && s.tried == 1);
    for (words = 0; words < 64u; words++) {
        memset(raw(4) + 512, 0xFF, 512);
        set_words(4, words);
        want = (words & CONFIRM) ? KW_UPD_CONFIRMED : !(words & TRIAL) ? KW_UPD_NEW : words >= 4u ? KW_UPD_TRIED : KW_UPD_PENDING;
        s = look_at(4);
        CHECK(s.state == want && s.tried == (uint32_t)__builtin_popcount(words >> 2));
    }
    raw(4)[0x18] ^= 1;                                                  /* E3 / E3 사례 */
    CHECK(reject(4) == 0x13 && state(4) == KW_UPD_INVALID && look_at(4).version == 0);
    put_vector(4, vector_e1, vector_e1_payload);
    raw(4)[4096 + 15] ^= 0x80;                                          /* E4: the payload is not the concern of a state
         * E4에서 상태는 페이로드와 무관하다 */
    CHECK(state(4) == KW_UPD_NEW);
    put_vector(4, vector_e6, vector_e1_payload);
    CHECK(reject(4) == 0x17 && look_at(4).version == 0x00010003u);
    put_vector(4, vector_e7, vector_e1_payload);
    CHECK(reject(4) == 0x18);
    put_vector(4, vector_e8, vector_e1_payload);
    CHECK(reject(4) == 0x17);
    test_board = 2;
    CHECK(reject(4) == 0x1A);                                           /* the ROM starts no firmware that needs a BL1
         * ROM은 BL1이 필요한 펌웨어를 시동하지 않는다 */
    test_board = 0;
    CHECK(reject(4) == 0x1A);
    test_board = 1;
    put_vector(1, vector_e2, vector_e2_payload);
    CHECK(state(1) == KW_UPD_NEW && look_at(1).type == 1);
    memcpy(raw(1) + 512, vector_e2_confirm, 4);
    CHECK(state(1) == KW_UPD_CONFIRMED);
    put_vector(1, vector_e1, vector_e1_payload);
    CHECK(reject(1) == 0x14);
    fresh_bl1();                                                        /* a BL1 of version 3 looks at E8
         * 버전 3의 BL1이 E8을 확인한다 */
    put_vector(4, vector_e8, vector_e1_payload);
    test_board = 2;
    CHECK(state(4) == KW_UPD_NEW);
    test_board = 1;

    memset(raw(4), 0, 512);
    CHECK(state(4) == KW_UPD_EMPTY && reject(4) == 0);
    memset(raw(4), 0xFF, 512);
    CHECK(state(4) == KW_UPD_EMPTY);
    raw(4)[511] = 0;
    CHECK(reject(4) == 0x11);
    place(4, 9, CONFIRM);
    bad_slot = 4;
    bad_result = KW_EIO;
    bad_off = 0;
    CHECK(reject(4) == 0x10 && state(4) == KW_UPD_INVALID);
    bad_off = 512;                                                      /* a loader takes it (contract 2.3), as an unconfirmed one
         * 로더는 미확정 이미지로 받아들인다(규약 2.3). */
    CHECK(reject(4) == 0x10 && state(4) == KW_UPD_NEW && look_at(4).version == 9 && look_at(4).tried == 0);
    bad_off = 0;
    bad_result = KW_ETIMEOUT;                                           /* the device, not the slot / 장치 자체의 문제다 */
    CHECK(kw_update_slot(4, &s) == KW_ETIMEOUT);
    bad_slot = 0;
    CHECK(kw_update_slot(0, &s) == KW_EINVAL && kw_update_slot(5, &s) == KW_EINVAL && kw_update_slot(4, NULL) == KW_EINVAL);
    CHECK(changes(0) == 0);
}

/* ---- U3: which slot runs ----
 * U3 실행 중인 slot 확인 */
static void test_media(void)
{
    static const uint8_t foreign[] = { KW_BOOT_MEDIUM_STREAM, MEDIUM % 3 + 1 }, unknown[] = { 0, 5, 0x10, 0xFF };
    struct kw_update_slot s;
    uint32_t i;

    /* A medium that nobody here knows: the system may run from any of the slots, so none is touched (contract 5.2).
     * 여기서 알 수 없는 매체다. 어느 slot에서든 시스템이 실행 중일 수 있으므로 아무 slot도 건드리지 않는다(규약 5.2). */
    for (i = 0; i < sizeof unknown; i++) {
        fresh_bl1();
        place(2, 4, CONFIRM);
        place(4, 11, TRIAL);
        CHECK(kw_boot_request(KW_BOOT_REQ_TRIAL_SENT, 0) == KW_OK);
        CHECK(start_as(unknown[i], 1, 1, 0, 0) == KW_ENODEV && kw_update_result() == KW_UPD_R_NONE);
        CHECK(kw_update_begin(&u, 1, KW_UPDATE_F_FORCE) == KW_ENODEV && kw_update_slot(1, &s) == KW_ENODEV);
        CHECK(kw_update_confirm() == KW_ENODEV && kw_update_mirror_bl1() == KW_ENODEV && kw_update_revoke(4) == KW_ENODEV);
        CHECK(trial(4, 0) == KW_ENODEV && changes(0) == 0);
    }

    /* A valid information CRC does not make a slot of the wrong pair a safe index.
     * 정보 블록 CRC가 유효해도 다른 쌍의 slot을 인덱스로 쓰면 안전하지 않다. */
    fresh();
    CHECK(start_as(MEDIUM, 3, 1, 4, 1) == KW_ENODEV);
    CHECK(start_as(MEDIUM, 1, 1, 2, 1) == KW_ENODEV);
    CHECK(start_as(MEDIUM, 255, 1, 3, 1) == KW_ENODEV && changes(0) == 0);
    /* The recovery through a BL1: it lies in a slot, and the firmware came by its stream (contract 5.2). It has to be able to
     * write a good firmware.
     * BL1을 통한 복구다. BL1은 slot에 있고 펌웨어는 BL1의 스트림으로 들어왔다(규약 5.2). 이때 정상 펌웨어를 쓸 수 있어야 한다. */
    fresh_bl1();
    CHECK(start_as(MEDIUM, 1, KW_BOOT_HOW_CONFIRMED, 0, KW_BOOT_HOW_STREAM) == KW_OK && look_at(1).running && !look_at(3).running);
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && u.slot == 4);
    kw_update_abort(&u);

    for (i = 0; i < sizeof foreign; i++) {
        fresh();
        CHECK(start_as(foreign[i], 1, 1, 3, 1) == KW_OK);
        CHECK(!look_at(1).running && !look_at(3).running && !look_at(4).running);
        /* both confirmed: the lower version
         * 둘 다 확정됐으면 낮은 버전 */
        CHECK(kw_update_begin(&u, 2, 0) == KW_OK && u.slot == 4);
        kw_update_abort(&u);
        place(3, 8, CONFIRM);
        CHECK(kw_update_begin(&u, 2, 0) == KW_OK && u.slot == 3);
        kw_update_abort(&u);
        place(4, 8, CONFIRM);                                           /* equal: copy B / 같으면 사본 B */
        CHECK(kw_update_begin(&u, 2, 0) == KW_OK && u.slot == 4);
        kw_update_abort(&u);
        place(4, 20, 0);                                                /* the one that is not confirmed / 확정되지 않은 쪽 */
        CHECK(kw_update_begin(&u, 2, 0) == KW_OK && u.slot == 4);
        kw_update_abort(&u);
        /* What runs has the version of this build.
         * 실행 중인 이미지의 버전은 이 빌드의 버전이다. */
        image(2, KW_CFG_BOOT_VERSION, 700);
        CHECK(install(2, 0, 512) == KW_EVERSION);
        image(2, KW_CFG_BOOT_VERSION + 1u, 700);
        CHECK(install(2, 0, 512) == KW_OK && state(4) == state_left(2));
        CHECK(kw_update_confirm() == KW_OK && get_words(3) == CONFIRM && get_words(4) == word_left(2));
        CHECK(kw_update_mirror_bl1() == KW_EPERM);
    }
}

/* ---- U4: updates ----
 * U4 업데이트 */
static void test_update(void)
{
    static const uint32_t chunks[] = { 1, 7, 512, 4096, 5000 }, sizes[] = { 8, 512, 513, 1000, 9000 };
    uint32_t c, type, i, slot, last, before_it, synced, heads;

    for (type = 1; type <= 2u; type++) {
        for (c = 0; c < 5u; c++) {
            fresh_bl1();
            slot = type == 1u ? 2 : 4;
            memset(raw(slot) + 4096, 0x5A, room(slot) - 4096u);
            image(type, 100, sizes[c]);
            memset(file + 128, 0x33, 4096 - 128);                       /* ignored, whatever it is / 값과 관계없이 무시한다 */
            memcpy(before, raw(type == 1u ? 1 : 3), room(slot));
            CHECK(kw_update_begin(&u, type, 0) == KW_OK && u.slot == slot && changes(0) == 0);
            CHECK(send(chunks[c]) == KW_OK);
            CHECK(holds_file(slot, word_left(type)) && state(slot) == state_left(type));
            CHECK(memcmp(before, raw(type == 1u ? 1 : 3), room(slot)) == 0 && changes(slot) == changes(0));
            for (i = 0, last = 0, before_it = 0, heads = 0; i < ncalls; i++) {
                if (calls[i].op == 'w') {
                    before_it = last;
                    last = i;
                    heads += calls[i].off == 0;
                }
            }
            CHECK(calls[0].op == 'w' && calls[0].off == 0 && calls[last].off == 0 && heads == 2);   /* the header: first, last
                 * 헤더의 처음과 끝 */
            for (i = before_it, synced = 0; i < last; i++)
                synced += calls[i].op == 's';
            if (word_left(type))                                        /* contract 4.2: its word is on the medium by then
                 * 규약 4.2에 따라 이 시점에는 워드가 이미 매체에 기록돼 있다 */
                CHECK(calls[before_it].off == (NOR ? 528u : 512u) && synced != 0u);
            if (type == 2u) {                                           /* a BL1 tries it at any reset, without the seconds, once
                 * BL1은 워치독 시간 지정 없이 어떤 리셋에서든 한 번 시험한다 */
                CHECK(power_on(4) == KW_OK && kw_update_result() == KW_UPD_R_TRIAL && !(handed.flags & KW_BOOT_F_WDT));
                CHECK(power_on(3) == KW_OK && kw_update_result() == KW_UPD_R_NONE && state(slot) == KW_UPD_TRIED);
            } else {                                                    /* the ROM starts it for a request only
                 * ROM은 요청이 있을 때만 시동한다 */
                CHECK(power_on(3) == KW_OK && kw_update_result() == KW_UPD_R_NONE && state(slot) == state_left(1));
            }
        }
    }
    /* The largest images: a BL1 fills the loader area, a firmware the code RAM below it. A signature block counts.
     * 최대 크기 이미지다. BL1은 로더 영역을, 펌웨어는 그 아래 코드 RAM을 채운다. 서명 블록도 크기에 포함한다. */
    fresh_bl1();
    image(1, 100, 0x4000);
    CHECK(install(1, 0, 4096) == KW_OK && holds_file(2, word_left(1)));
    image(1, 101, 0x4001);
    CHECK(install(1, 0, 4096) == KW_ENOEXEC && u.reject == 0x18);       /* before the slot changes / slot이 바뀌기 전 */
    if (word_left(1))                                                   /* one stage on trial at a time (contract 4.3)
         * 한 번에 한 단계만 시험한다(규약 4.3) */
        CHECK(kw_update_begin(&u, 2, 0) == KW_EBUSY && kw_update_revoke(2) == KW_OK);
    image(2, 100, 0x1C000 - 512);
    put16(file + AT_SIG, 300);
    memset(file + file_len, 0x77, 512);
    file_len += 512;
    seal_file();
    CHECK(install(2, 0, 4096) == KW_OK && holds_file(4, word_left(2)));
    image(2, 101, 0x1C000);
    put16(file + AT_SIG, 1);
    seal_file();
    CHECK(install(2, 0, 4096) == KW_ENOEXEC && u.reject == 0x18);
}

/* ---- U5: refusals ----
 * U5 거부 사례 */
/* The file in `file` is refused before the slot changes.
 * slot이 바뀌기 전에 `file`의 파일을 거부한다. */
static void refused(uint32_t type, uint32_t flags, int result, uint32_t code, int line)
{
    uint32_t slot;

    CHECK(kw_update_begin(&u, type, flags) == KW_OK);
    slot = u.slot;
    memcpy(before, raw(slot), room(slot));
    ncalls = 0;
    if (kw_update_write(&u, file, 511) != KW_OK || kw_update_write(&u, file + 511, 1) != result ||
        (code != 0u && u.reject != code) || changes(0) != 0u || memcmp(before, raw(slot), room(slot)) != 0) {
        failures++;
        printf("  FAIL line %d: not refused as expected, reject %02x\n", line, u.reject);
    }
    checks++;
    CHECK(kw_update_write(&u, file, 1) == KW_EINVAL && kw_update_finish(&u) == KW_EINVAL);
}
#define REFUSED(type, flags, result, code) refused(type, flags, result, code, __LINE__)
/* A firmware of version 100 with one field changed.
 * 버전 100인 펌웨어에서 필드 하나를 바꾼다. */
#define FIELD(put, at, value, code) do { \
        image(2, 100, 1000); \
        put(file + (at), value); \
        seal_file(); \
        REFUSED(2, 0, KW_ENOEXEC, code); \
    } while (0)
static void put8(uint8_t *p, uint32_t v) { *p = (uint8_t)v; }
static void put_place(uint8_t *p, uint32_t load) { put32(p + AT_LOAD, load); put32(p + AT_ENTRY, load); }

/* Gives the file this header CRC by its free field `stamp`: the CRC is linear in the bits of it.
 * 파일의 빈 필드 `stamp`를 이용해 헤더 CRC가 이 값이 되도록 한다. CRC는 이 필드의 비트에 대해 선형이다. */
static void forge(uint32_t want)
{
    uint32_t change[32], bits[32], base, i, j, t, stamp = 0;

    put32(file + 40, 0);
    base = kw_crc32(0, file, 124);
    for (i = 0; i < 32u; i++) {
        bits[i] = 1u << i;
        put32(file + 40, bits[i]);
        change[i] = kw_crc32(0, file, 124) ^ base;
    }
    for (i = 0; i < 32u; i++) {
        for (j = i; j < 31u && !(change[j] >> i & 1u); j++)
            ;
        t = change[i]; change[i] = change[j]; change[j] = t;
        t = bits[i]; bits[i] = bits[j]; bits[j] = t;
        for (j = 0; j < 32u; j++) {
            if (j != i && (change[j] >> i & 1u)) {
                change[j] ^= change[i];
                bits[j] ^= bits[i];
            }
        }
    }
    for (i = 0; i < 32u; i++)
        if ((base ^ want) >> i & 1u)
            stamp ^= bits[i];
    put32(file + 40, stamp);
    seal_file();
    CHECK(get32(file + 124) == want);
}
static void test_bad_files(void)
{
    uint32_t i;

    fresh_bl1();
    FIELD(put32, 0, 0x474D494Cu, 0x11);
    FIELD(put8, 4, 2, 0x12);
    image(2, 100, 1000);
    file[AT_VERSION] ^= 4;
    REFUSED(2, 0, KW_ENOEXEC, 0x13);
    image(2, 100, 1000);
    file[100] = 1;                                                      /* a reserved byte counts, too / 예약 바이트도 포함된다 */
    REFUSED(2, 0, KW_ENOEXEC, 0x13);
    image(1, 100, 1000);
    REFUSED(2, 0, KW_ENOEXEC, 0x14);
    image(2, 100, 1000);
    REFUSED(1, 0, KW_ENOEXEC, 0x14);
    FIELD(put16, AT_FLAGS_REQ, 0x8000, 0x15);
    FIELD(put8, AT_CPU, 4, 0x16);
    FIELD(put8, AT_CPU, 33, 0x16);                                      /* 33 = 32 + 1, and kind 1 is accepted
         * 33 = 32 + 1이고 종류 1은 허용한다 */
    FIELD(put32, AT_IDS, 0x4B02u, 0x17);
    FIELD(put32, AT_IDS, 0x00024B01u, 0x17);
    FIELD(put8, AT_NIDS, 0, 0x17);
    image(2, 100, 1000);
    put32(file + AT_IDS, 0x00024B01u);
    put32(file + AT_IDS + 4, 0x00014B01u);                              /* an entry that does not count / 무시하는 항목 */
    seal_file();
    REFUSED(2, 0, KW_ENOEXEC, 0x17);
    image(2, 100, 1000);                                                /* there are eight entries, whatever n_ids says
         * n_ids 값과 관계없이 항목은 8개다 */
    memset(file + AT_IDS, 0, 32);
    put32(file + AT_IDS + 32, 0x4B01u);
    file[AT_NIDS] = 9;
    seal_file();
    REFUSED(2, 0, KW_ENOEXEC, 0x17);
    FIELD(put32, AT_SIZE, 7, 0x18);
    FIELD(put_place, 0, 0x10000002u, 0x18);
    FIELD(put_place, 0, 0x0FFFFFFCu, 0x18);
    FIELD(put_place, 0, 0x1001C000u, 0x18);                             /* the loader area, behind a BL1
         * BL1 뒤에서 로더 영역을 가리킨다 */
    FIELD(put_place, 0, 0x1001C000u - 1020u, 0x18);
    FIELD(put_place, 0, 0xFFFFFFFCu, 0x18);
    FIELD(put32, AT_ENTRY, 0x10000002u, 0x18);
    FIELD(put32, AT_ENTRY, 0x0FFFFFFCu, 0x18);
    FIELD(put32, AT_ENTRY, 0x10000000u + 996u, 0x18);
    FIELD(put16, AT_SIG, 4097, 0x18);
    FIELD(put16, AT_MIN_ROM, 2, 0x19);
    FIELD(put32, AT_MIN_BL1, 4, 0x1A);
    image(1, 100, 1000);
    put32(file + AT_LOAD, 0x10000000u);
    put32(file + AT_ENTRY, 0x10000000u);
    seal_file();
    REFUSED(1, 0, KW_ENOEXEC, 0x18);                                    /* a BL1 outside its area / 지정된 영역을 벗어난 BL1 */

    /* A header CRC that turns an erased state record, 0 or 0xFFFFFFFF, into one of the words (contract 2.5).
     * 지워진 상태 레코드의 0이나 0xFFFFFFFF를 워드 중 하나로 만드는 헤더 CRC(규약 2.5). */
    for (i = 0; i < 6u; i++) {
        image(2, 100, 1000);
        forge(word_of(i / 2u) ^ (i % 2u ? 0xFFFFFFFFu : 0u));
        REFUSED(2, 0, KW_ENOEXEC, 0x13);
    }

    image(2, 100, 1000);                                                /* too large for the slot
         * slot에 들어가기에는 너무 크다 */
    put32(file + AT_SIZE, 0xFFFFFFFFu);
    seal_file();
    REFUSED(2, 0, KW_ENOSPC, 0x18);
    put32(file + AT_SIZE, 0x70000u - 4096u + 1u);
    seal_file();
    REFUSED(2, 0, KW_ENOSPC, 0x18);
    put32(file + AT_SIZE, 0x70000u - 4096u);
    put16(file + AT_SIG, 4096);
    seal_file();
    REFUSED(2, 0, KW_ENOSPC, 0x18);

    image(2, 100, 1000);                                                /* one byte in front of the file
         * 파일 앞에 바이트 하나 */
    memmove(file + 1, file, file_len);
    REFUSED(2, 0, KW_ENOEXEC, 0x11);

    image(2, 10, 1000);
    REFUSED(2, 0, KW_EVERSION, 0);
    image(2, 9, 1000);
    REFUSED(2, 0, KW_EVERSION, 0);
    image(1, 3, 1000);
    REFUSED(1, 0, KW_EVERSION, 0);

    /* Accepted: the last addresses that fit, the second identity, flags that a loader may ignore.
     * 허용하는 사례는 범위에 들어가는 마지막 주소, 두 번째 식별 정보, 로더가 무시해도 되는 플래그다. */
    image(2, 100, 1000);
    put32(file + AT_LOAD, 0x1001C000u - 1024u);
    put32(file + AT_ENTRY, 0x1001C000u - 1024u + 992u);
    put32(file + AT_IDS, 0x00024B01u);
    put32(file + AT_IDS + 4, 0x00014B01u);
    file[AT_NIDS] = 2;
    put16(file + AT_FLAGS_OPT, 0xFFFF);
    put16(file + AT_MIN_ROM, 1);
    put32(file + AT_MIN_BL1, 2);
    seal_file();
    CHECK(install(2, 0, 100) == KW_OK && holds_file(4, word_left(2)));
    fresh();                                                            /* without a BL1 all of code RAM
         * BL1이 없으면 코드 RAM 전체 */
    image(2, 100, 1000);
    put32(file + AT_LOAD, 0x10020000u - 1024u);
    put32(file + AT_ENTRY, 0x10020000u - 1024u);
    seal_file();
    CHECK(install(2, 0, 100) == KW_OK);
    fresh();
    put32(file + AT_LOAD, 0x10020000u - 1020u);
    put32(file + AT_ENTRY, 0x10020000u - 1020u);
    seal_file();
    REFUSED(2, 0, KW_ENOEXEC, 0x18);
}

static void test_bad_transfers(void)
{
    /* The header arrived, and it cannot be read back (one error is repeated, not two): what was reported as an error does not start.
     * 헤더가 도착했지만 다시 읽을 수 없다. 같은 오류가 반복된 것이지 서로 다른 두 오류가 아니다. 오류로 보고한 이미지는
     * 시동하지 않는다. */
    fresh();
    image(2, 11, 1000);
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && kw_update_write(&u, file, file_len) == KW_OK);
    bad_slot = 4;
    bad_off = 0;
    bad_result = KW_EIO;
    bad_times = 2;
    CHECK(kw_update_finish(&u) == KW_EIO && bad_slot == 0 && state(4) < KW_UPD_NEW);

    static struct kw_update other_u;
    uint32_t n;

    fresh();
    image(2, 11, 1000);
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && kw_update_begin(&other_u, 2, 0) == KW_EBUSY && kw_update_begin(&u, 2, 0) == KW_EBUSY);
    CHECK(kw_update_write(&other_u, file, 1) == KW_EINVAL && kw_update_finish(&other_u) == KW_EINVAL);
    kw_update_abort(&other_u);                                          /* not the open one / 열려 있는 것과 다르다 */
    CHECK(kw_update_revoke(4) == KW_EBUSY && kw_update_trial(4, 0) == KW_EBUSY && kw_update_mirror_bl1() == KW_EBUSY);
    CHECK(kw_update_write(&u, file, 511) == KW_OK);
    kw_update_abort(&u);
    CHECK(changes(0) == 0 && state(4) == KW_UPD_CONFIRMED && kw_update_write(&u, file, 1) == KW_EINVAL);
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && kw_update_finish(&u) == KW_EINVAL && changes(0) == 0);
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && kw_update_write(&u, file, 511) == KW_OK && kw_update_finish(&u) == KW_EINVAL);
    CHECK(changes(0) == 0 && state(4) == KW_UPD_CONFIRMED);

    /* The thread that held the update is gone: anybody may give it up, and a holder that is alive after all is told.
     * 업데이트를 소유한 스레드가 사라지면 누구나 포기할 수 있다. 실제로 소유자가 살아 있다면 이를 통보한다. */
    kw_update_abort(NULL);                                              /* nothing is open / 열려 있는 것이 없다 */
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && kw_update_write(&u, file, 511) == KW_OK);
    CHECK(kw_update_begin(&other_u, 2, 0) == KW_EBUSY);
    kw_update_abort(NULL);
    CHECK(kw_update_begin(&other_u, 2, 0) == KW_OK);
    CHECK(kw_update_write(&u, file + 511, 1) == KW_EINVAL && kw_update_finish(&u) == KW_EINVAL);
    kw_update_abort(&u);
    CHECK(kw_update_write(&other_u, file, 511) == KW_OK && changes(0) == 0 && state(4) == KW_UPD_CONFIRMED);
    kw_update_abort(NULL);
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && kw_update_write(&u, file, 4096u + 600u) == KW_OK);
    CHECK(kw_update_revoke(4) == KW_EBUSY && kw_update_mirror_bl1() == KW_EBUSY);
    kw_update_abort(NULL);
    CHECK(state(4) < KW_UPD_NEW && kw_update_revoke(4) != KW_EBUSY && kw_update_mirror_bl1() != KW_EBUSY);
    CHECK(kw_update_begin(&other_u, 2, 0) == KW_OK && kw_update_write(&other_u, file, file_len) == KW_OK);
    CHECK(kw_update_finish(&other_u) == KW_OK && state(4) == state_left(2) && holds_file(4, word_left(2)));

    for (n = 512; n < file_len; n += 1001u) {                           /* too short / 너무 짧다 */
        fresh();
        image(2, 11, 1000);
        CHECK(kw_update_begin(&u, 2, 0) == KW_OK && kw_update_write(&u, file, n) == KW_OK && kw_update_finish(&u) == KW_EINVAL);
        CHECK(state(4) == KW_UPD_EMPTY && power_on(3) == KW_OK);
    }
    fresh();                                                            /* too long / 너무 길다 */
    image(2, 11, 1000);
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && kw_update_write(&u, file, file_len) == KW_OK);
    CHECK(kw_update_write(&u, file, 1) == KW_EINVAL && kw_update_finish(&u) == KW_EINVAL && state(4) == KW_UPD_EMPTY);
    file[4096 + 999] ^= 1;                                              /* the payload is not that of the header
         * 페이로드가 헤더와 맞지 않는다 */
    CHECK(install(2, 0, 512) == KW_EIO && state(4) == KW_UPD_EMPTY);
    image(2, 11, 1000);
    for (n = 1; n <= 12u; n++) {                                        /* the medium swallows a write
         * 매체가 쓰기 한 건을 누락한다 */
        fresh();
        image(2, 11, 1000);
        lose = n;
        if (install(2, 0, 512) == KW_OK)                                /* a write that another one makes good
             * 다른 쓰기 작업이 보완하는 쓰기 */
            CHECK(state(4) == state_left(2) && look_at(4).version == 11 && loads(4));
        else
            CHECK(lose == 0u && (n == 1u ? state(4) == KW_UPD_CONFIRMED && look_at(4).version == 9 : state(4) < KW_UPD_NEW));
        lose = 0;
        CHECK(install(2, 0, 512) == KW_OK && holds_file(4, word_left(2)));      /* and once more / 한 번 더 */
    }
    fresh();                                                            /* a payload block that cannot be read back
         * 다시 읽을 수 없는 페이로드 블록 */
    image(2, 11, 1000);
    bad_slot = 4;
    bad_off = 4096 + 512;
    bad_result = KW_EIO;
    CHECK(install(2, 0, 512) == KW_EIO);
    bad_slot = 0;
    CHECK(state(4) == KW_UPD_EMPTY);
}

static void test_who_may_write(void)
{
    fresh();
    CHECK(kw_update_begin(&u, 0, 0) == KW_EINVAL && kw_update_begin(&u, 3, 0) == KW_EINVAL && kw_update_begin(NULL, 2, 0) == KW_EINVAL);
    CHECK(kw_update_begin(&u, 2, 8) == KW_EINVAL);
    /* The running slot is not confirmed.
     * 실행 중인 slot이 확정되지 않았다. */
    blank();
    place(3, 10, 0);
    CHECK(power_on(3) == KW_OK && kw_update_result() == KW_UPD_R_LAST_RESORT);
    CHECK(kw_update_begin(&u, 2, 0) == KW_EPERM);
    CHECK(kw_update_begin(&u, 2, KW_UPDATE_F_FORCE) == KW_OK && u.slot == 4);
    kw_update_abort(&u);
    /* ... and the target is the last confirmed one of its pair.
     * 대상은 이 쌍에서 마지막으로 남은 확정 slot이다. */
    place(4, 9, CONFIRM);
    CHECK(start_as(MEDIUM, 0, 0, 3, 3) == KW_OK);
    CHECK(kw_update_begin(&u, 2, 0) == KW_EPERM && kw_update_begin(&u, 2, KW_UPDATE_F_FORCE) == KW_EPERM);
    CHECK(kw_update_revoke(4) == KW_EPERM);
    /* A trial of the other pair is waiting.
     * 다른 쌍의 시험 시동이 대기 중이다. */
    fresh();
    place(2, 5, TRIAL);
    CHECK(kw_update_begin(&u, 2, 0) == KW_EBUSY && kw_update_begin(&u, 1, 0) == KW_OK);
    kw_update_abort(&u);
    place(2, 5, TRIAL | TRIED);
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK);
    kw_update_abort(&u);
    /* In advance: only a chip that cannot try.
     * 미리 확정하는 것은 시험할 수 없는 칩에서만 허용한다. */
    CHECK(kw_update_begin(&u, 1, KW_UPDATE_F_CONFIRMED | KW_UPDATE_F_DOWNGRADE) == KW_EPERM);
    CHECK(kw_update_begin(&u, 1, KW_UPDATE_F_CONFIRMED) == (KW_CFG_BOOT_NO_RETAINED_RAM ? KW_OK : KW_EPERM));
    kw_update_abort(&u);
    CHECK(kw_update_begin(&u, 2, KW_UPDATE_F_CONFIRMED) == (KW_CFG_BOOT_NO_RETAINED_RAM ? KW_OK : KW_EPERM));
    kw_update_abort(&u);
    fresh_bl1();
    CHECK(kw_update_begin(&u, 2, KW_UPDATE_F_CONFIRMED) == KW_EPERM);   /* the BL1 tries firmware by itself
         * BL1이 펌웨어를 직접 시험한다 */
    CHECK(changes(0) == 0);
}

/* A slot that cannot be read may hold the last confirmed image. A single error is none.
 * 읽을 수 없는 slot에 마지막 확정 이미지가 있을 수 있다. 한 번만 발생한 오류는 무시한다. */
static void test_read_errors(void)
{
    uint32_t off;

    bad_result = KW_EIO;
    for (off = 0; off <= 512u; off += 512u) {
        bad_off = off;
        blank();
        place(3, 10, CONFIRM);
        place(4, 5, 0);
        CHECK(start_as(KW_BOOT_MEDIUM_STREAM, 0, 0, 0, 4) == KW_OK);
        bad_slot = 3;                                                   /* for ever: the other slot, although it is the higher number
             * 계속 실패하면 번호가 더 크더라도 다른 slot을 쓴다 */
        CHECK(kw_update_begin(&u, 2, KW_UPDATE_F_DOWNGRADE) == KW_OK && u.slot == 4);
        kw_update_abort(&u);
        CHECK(kw_update_revoke(3) == KW_EIO);
        bad_slot = 3;                                                   /* once: nobody notices
             * 한 번만 실패하면 드러나지 않는다 */
        bad_times = 1;
        CHECK(state(3) == KW_UPD_CONFIRMED && bad_slot == 0);

        /* The running image is not confirmed: FORCE may not take the partner either.
         * 실행 중인 이미지가 확정되지 않았으면 FORCE로도 짝이 되는 slot을 사용할 수 없다. */
        place(4, 9, CONFIRM);
        place(3, 10, 0);
        CHECK(start_as(MEDIUM, 0, 0, 3, 3) == KW_OK);
        bad_slot = 4;
        CHECK(kw_update_begin(&u, 2, KW_UPDATE_F_FORCE) == KW_EIO && kw_update_revoke(4) == KW_EIO);
        /* Beside a confirmed one it is only a bad slot, which an update repairs.
         * 확정 slot이 따로 있으면 이 slot은 손상된 것일 뿐이므로 업데이트로 복구한다. */
        bad_slot = 0;
        place(3, 10, CONFIRM);
        CHECK(start_as(MEDIUM, 0, 0, 3, 1) == KW_OK);
        bad_slot = 4;
        CHECK(kw_update_begin(&u, 2, 0) == KW_OK && u.slot == 4);
        kw_update_abort(&u);
        bad_slot = 0;
    }
    ncalls = 0;
}

/* The header is good, and the state record cannot be read: what a power cut in the write of a state word leaves on an eMMC without
 * reliable writes (contract 4.4).
 * 헤더는 정상이지만 상태 레코드를 읽을 수 없다. eMMC에서 신뢰 쓰기 없이 상태 워드를 쓰다가 전원이 끊기면 이렇게 된다(규약
 * 4.4). */
static void test_lost_record(void)
{
#if !NOR
    uint32_t bl1, i;

    for (bl1 = 0; bl1 < 2u; bl1++) {                                    /* story C11: there is no other image
         * 시나리오 C11에는 다른 이미지가 없다. */
        blank();
        if (bl1)
            place(1, 3, CONFIRM);
        place(3, 10, 0);
        memset(raw(3) + 512, 0x5A, 512);
        *bad_block(3, 512) = 1;
        CHECK(power_on(3) == KW_OK && handed.fw_how == 3 && kw_update_result() == KW_UPD_R_LAST_RESORT);
        CHECK(state(3) == KW_UPD_NEW && look_at(3).reject == 0x10 && look_at(3).running && look_at(3).version == 10);
        CHECK(kw_update_begin(&u, 2, 0) == KW_EPERM && changes(0) == 0);
        lose = 1;
        CHECK(kw_update_confirm() == KW_EIO);
        ncalls = 0;
        CHECK(kw_update_confirm() == KW_OK && changes(3) == 1 && changes(0) == 1 && get_words(3) == CONFIRM);
        for (i = 516; i < 1024u; i++)
            CHECK(raw(3)[i] == 0xFF);
        CHECK(state(3) == KW_UPD_CONFIRMED && look_at(3).reject == 0);
        CHECK(power_on(3) == KW_OK && handed.fw_how == 1 && kw_update_result() == KW_UPD_R_NONE);
        ncalls = 0;
    }
    /* An image whose record is lost may have been confirmed: the higher one, which did not load this time, stays.
     * 레코드가 유실된 이미지는 이미 확정됐을 수 있다. 이번에 로드되지 않은 상위 버전 이미지는 그대로 둔다. */
    fresh();
    *bad_block(4, 512) = 1;
    CHECK(start_as(MEDIUM, 0, 0, 4, 3) == KW_OK && kw_update_confirm() == KW_OK && get_words(4) == CONFIRM);
    CHECK(state(3) == KW_UPD_CONFIRMED && changes(3) == 0 && kw_update_confirm() == KW_OK && changes(0) == 1);
#endif
    /* The loader alone could not read the record: the image is confirmed, and its better partner stays. The same for the BL1.
     * 로더만 레코드를 읽지 못했다. 이미지는 확정된 상태이고 우선순위가 더 높은 반대쪽 이미지도 유지한다. BL1도 마찬가지다. */
    fresh();
    CHECK(start_as(MEDIUM, 0, 0, 4, 3) == KW_OK && kw_update_result() == KW_UPD_R_LAST_RESORT);
    CHECK(kw_update_confirm() == KW_OK && changes(0) == 0 && state(3) == KW_UPD_CONFIRMED);
    fresh_bl1();
    CHECK(start_as(MEDIUM, 2, 3, 3, 1) == KW_OK && kw_update_confirm() == KW_OK && changes(0) == 0 && state(1) == KW_UPD_CONFIRMED);
    place(3, 10, 0);                                                    /* and one type does not speak for the other
         * 한 종류의 이미지 상태로 다른 종류의 이미지 상태를 판단하지 않는다. */
    CHECK(start_as(MEDIUM, 2, 3, 3, 3) == KW_OK && kw_update_confirm() == KW_OK && changes(0) == 1 && state(1) == KW_UPD_CONFIRMED);

    /* No trial: it may have had one, and that must not be forgotten.
     * 이미 시험 부팅했을 수 있다. 그 기록을 잃으면 안 되므로 시험 부팅하지 않는다. */
    fresh();
    place(4, 11, TRIAL | TRIED);
    bad_slot = 4;
    bad_off = 512;
    bad_result = KW_EIO;
    CHECK(trial(4, 0) == (KW_CFG_BOOT_NO_RETAINED_RAM ? KW_EPERM : KW_EIO) && changes(0) == 0 && get_words(4) == (TRIAL | TRIED));
    bad_off = 0;
    CHECK(trial(4, 0) == KW_ENOENT);

    /* A loader starts it, so it counts as one of its pair (contract 4.2).
     * 로더가 이 이미지로 부팅하므로 해당 쌍의 하나로 본다(규약 4.2). */
    fresh_bl1();
    place(2, 1, CONFIRM);
    image(2, 11, 1000);
    put32(file + AT_MIN_BL1, 2);
    seal_file();
    bad_slot = 2;
    bad_off = 512;
    CHECK(install(2, 0, 512) == KW_EVERSION && changes(0) == 0);
    bad_slot = 0;
    CHECK(install(2, 0, 512) == KW_EVERSION);
    ncalls = 0;
}

/* The start of doc/boot.md, as it stands there.
 * doc/boot.md에 적힌 그대로 시동한다. */
static int healthy = 1;
static int self_test(void) { return healthy; }
static void bring_up(int r)
{
    if (kw_boot_trial_pending() || kw_update_result() == KW_UPD_R_LAST_RESORT) {
        if (r == KW_OK && self_test())
            (void)kw_update_confirm();
        else if (kw_boot_trial_pending())
            kw_boot_reset();
    }
}
/* A device whose firmware came without a confirm word (contract 4.3).
 * 확정 워드 없이 펌웨어가 설치된 장치(규약 4.3). */
static void test_factory(void)
{
    blank();
    place(3, 10, 0);
    bring_up(power_on(3));
    CHECK(get_words(3) == CONFIRM && kw_boot_trial_pending() == 0);
    image(2, 11, 1000);
    CHECK(install(2, 0, 512) == KW_OK && power_on(3) == KW_OK && handed.fw_how == 1);   /* now it is not started by itself
         * 이제 자동으로 시동하지 않는다 */
    healthy = 0;                                                    /* there is nothing to come back to: no reset, no word
         * 되돌아갈 이미지가 없으므로 리셋도 워드 기록도 하지 않는다 */
    blank();
    place(3, 10, 0);
    resets = 0;
    bring_up(power_on(3));
    CHECK(get_words(3) == 0 && resets == 0);
    if (!KW_CFG_BOOT_NO_RETAINED_RAM) {
        fresh();
        place(4, 11, 0);
        CHECK(trial(4, 0) == 1);
        resets = 0;
        if (setjmp(at_reset) == 0)
            bring_up(boot(KW_BOOT_RESET_SOFTWARE, 4));
        CHECK(resets == 1 && get_words(4) == TRIAL);
    }
    healthy = 1;
    /* What kw/update.h says about FORCE: without a confirmed image the next reset starts the new one, and there is no way back.
     * kw/update.h의 FORCE 설명대로 확정 이미지가 없으면 다음 리셋에서 새 이미지를 시동하며 되돌릴 수 없다. */
    blank();
    place(3, 10, 0);
    CHECK(power_on(3) == KW_OK);
    image(2, 11, 1000);
    CHECK(install(2, 0, 512) == KW_EPERM && install(2, KW_UPDATE_F_FORCE, 512) == KW_OK && state(4) == state_left(2));
    CHECK(power_on(4) == KW_OK && kw_update_result() == KW_UPD_R_LAST_RESORT && !(handed.flags & KW_BOOT_F_WDT));
    CHECK(boot(KW_BOOT_RESET_WATCHDOG, 4) == KW_OK);
    blank();                                                        /* a BL1 calls the first of these starts a trial
         * BL1은 이 중 첫 시동을 시험으로 본다 */
    place(1, 3, CONFIRM);
    place(3, 10, 0);
    CHECK(power_on(3) == KW_OK);
    image(2, 11, 1000);
    CHECK(install(2, KW_UPDATE_F_FORCE, 512) == KW_OK && power_on(4) == KW_OK && kw_update_result() == KW_UPD_R_TRIAL);
    CHECK(power_on(4) == KW_OK && kw_update_result() == KW_UPD_R_LAST_RESORT && state(4) == KW_UPD_TRIED);
    resets = 0;
}

/* A firmware for another pair of BL1 copies, a BL1 for another firmware (F15), and the mirror (U11).
 * 다른 BL1 사본 쌍에 맞는 펌웨어, 다른 펌웨어에 맞는 BL1(F15), 미러링(U11). */
static void test_pairs(void)
{
    fresh_bl1();                                                        /* BL1 3 runs, 2 lies beside it
         * BL1 버전 3이 실행 중이며 그 옆에 버전 2가 있다 */
    image(2, 11, 1000);
    put32(file + AT_MIN_BL1, 3);
    seal_file();
    REFUSED(2, 0, KW_EVERSION, 0);
    ncalls = 0;
    CHECK(kw_update_mirror_bl1() == KW_OK && changes(1) == 0 && changes(2) > 0 && get_words(2) == CONFIRM);
    CHECK(memcmp(raw(1), raw(2), 128) == 0 && memcmp(raw(1) + 4096, raw(2) + 4096, 1024) == 0);
    ncalls = 0;
    CHECK(kw_update_mirror_bl1() == KW_OK && changes(0) == 0);
    image(2, 11, 1000);
    put32(file + AT_MIN_BL1, 3);
    seal_file();
    CHECK(install(2, 0, 512) == KW_OK && holds_file(4, TRIAL));
    CHECK(kw_update_begin(&u, 1, 0) == KW_EBUSY);                       /* it waits for its trial / 시험을 기다린다 */
    set_words(4, TRIED);
    image(1, 2, 1000);                                                  /* now no BL1 below 3 / 이제 버전 3보다 낮은 BL1은 없다 */
    REFUSED(1, KW_UPDATE_F_DOWNGRADE, KW_EVERSION, 0);
    CHECK(kw_update_revoke(4) == KW_OK);
    CHECK(install(1, KW_UPDATE_F_DOWNGRADE, 512) == KW_OK && holds_file(2, word_left(1)));

    fresh_bl1();                                                        /* the other way round: BL1 2 in slot 1
         * 반대로 slot 1에 BL1 버전 2를 둔다 */
    place(1, 2, CONFIRM);
    place(2, 3, CONFIRM);
    CHECK(power_on(3) == KW_OK && handed.bl1_slot == 2 && kw_update_mirror_bl1() == KW_OK);
    CHECK(look_at(1).version == 3 && state(1) == KW_UPD_CONFIRMED);
    place(1, 2, CONFIRM);                                               /* a decayed original costs nothing: 1 may be the last good one
         * 원본이 손상돼도 손실이 없어야 한다. slot 1이 마지막 정상 사본일 수 있다 */
    raw(2)[4096] ^= 1;
    ncalls = 0;
    CHECK(kw_update_mirror_bl1() == KW_EIO && state(1) == KW_UPD_CONFIRMED && changes(0) == 0);
    CHECK(loaders(KW_BOOT_RESET_POWER) == 3 && handed.bl1_slot == 1);
    raw(2)[4096] ^= 1;
    CHECK(power_on(3) == KW_OK && handed.bl1_slot == 2);
    ncalls = 0;
    bad_slot = 2;
    bad_off = 4096 + 512;
    bad_result = KW_EIO;
    CHECK(kw_update_mirror_bl1() == KW_EIO && state(1) == KW_UPD_CONFIRMED && changes(0) == 0);
    bad_slot = 0;
    place(2, 3, 0);
    CHECK(kw_update_mirror_bl1() == KW_EPERM);
    fresh();
    CHECK(kw_update_mirror_bl1() == KW_EPERM);                          /* no BL1 runs / 실행 중인 BL1이 없다 */
}

/* ---- U7: trials ----
 * U7 시험 시동 */
static void test_trial_refusals(void)
{
    struct kw_boot_req *rq = &KW_BOOT_SHARE->req;

    fresh();
    CHECK(trial(4, 256) == KW_EINVAL && trial(4, 300) == KW_EINVAL && trial(0, 0) == KW_EINVAL && trial(5, 0) == KW_EINVAL);
    CHECK(trial(3, 0) == KW_EPERM && trial(4, 0) == KW_EPERM && trial(1, 0) == KW_ENOENT);
    place(4, 11, TRIAL | TRIED);
    CHECK(trial(4, 0) == KW_EPERM);
    raw(4)[30] ^= 1;
    CHECK(trial(4, 0) == KW_ENOENT && changes(0) == 0);
    if (KW_CFG_BOOT_NO_RETAINED_RAM)
        return;
    place(4, 11, 0);
    place(2, 11, TRIAL);
    CHECK(trial(4, 0) == KW_EBUSY && changes(0) == 0);
    place(2, 11, TRIAL | TRIED);
    lose = 1;
    CHECK(trial(4, 0) == KW_EIO && get_words(4) == 0 && resets == 0);   /* the trial word did not get there
         * 시험 워드가 기록되지 않았다 */
    CHECK(trial(4, 10) == 1 && resets == 1 && get_words(4) == TRIAL);
    CHECK(memcmp(rq, vector_r1, 4) == 0 && rq->cmd == (get32(vector_r1 + 4) | 0x20000u) && rq->check == ~rq->cmd);
}

/* Old image R in slot 3, new image X in slot 4; with and without a BL1.
 * slot 3에 이전 이미지 R, slot 4에 새 이미지 X를 둔다. BL1이 있는 경우와 없는 경우를 모두 시험한다. */
static void test_trials(uint32_t bl1)
{
    if (bl1)
        fresh_bl1();
    else
        fresh();
    image(2, 11, 1000);
    CHECK(install(2, 0, 512) == KW_OK);
    if (bl1) {                                      /* a reset in between: the BL1 tries X, without seconds, and R comes back
                                                     * 도중에 리셋하면 BL1이 워치독 시간 지정 없이 X를 시험한 뒤 R로 돌아온다 */
        CHECK(boot(KW_BOOT_RESET_SOFTWARE, 4) == KW_OK && kw_update_result() == KW_UPD_R_TRIAL && !(handed.flags & KW_BOOT_F_WDT));
        CHECK(boot(KW_BOOT_RESET_WATCHDOG, 3) == KW_OK && kw_update_result() == KW_UPD_R_NONE && state(4) == KW_UPD_TRIED);
        CHECK(trial(4, 255) == KW_EPERM && install(2, 0, 512) == KW_OK);
    } else {                                        /* the ROM starts R / ROM이 R을 시동한다 */
        CHECK(boot(KW_BOOT_RESET_SOFTWARE, 3) == KW_OK && kw_update_result() == KW_UPD_R_NONE && state(4) == KW_UPD_PENDING);
    }

    /* X confirms.
     * X가 자신을 확정한다. */
    ncalls = 0;
    CHECK(trial(4, 255) == 1 && changes(0) == 0u && boot(KW_BOOT_RESET_SOFTWARE, 4) == KW_OK);      /* the word is there already
         * 워드가 이미 있다 */
    CHECK(kw_update_result() == KW_UPD_R_TRIAL && kw_boot_trial_pending() == 1 && look_at(4).running == 1);
    CHECK((handed.flags & KW_BOOT_F_WDT) && state(4) == (bl1 ? KW_UPD_TRIED : KW_UPD_PENDING));
    CHECK(kw_update_begin(&u, 2, 0) == KW_EPERM);
    /* One stage on trial at a time (contract 4.3), whoever has started it: a BL1 beside X would be marked if X came back.
     * 누가 시동했든 한 번에 한 단계만 시험한다(규약 4.3). X와 함께 BL1도 시험하면 X가 되돌아왔을 때 BL1에 표시가 남는다. */
    ncalls = 0;
    CHECK(kw_update_begin(&u, 1, 0) == KW_EBUSY && changes(0) == 0u);
    if (bl1) {
        place(2, 11, 0);
        CHECK(trial(2, 0) == KW_EBUSY && changes(0) == 0u && state(2) == KW_UPD_NEW);
        place(2, 2, CONFIRM);
    }
    CHECK(kw_update_confirm() == KW_OK && kw_boot_trial_pending() == 0 && state(4) == KW_UPD_CONFIRMED && state(3) == KW_UPD_CONFIRMED);
    CHECK(kw_update_begin(&u, 1, 0) == KW_OK);
    kw_update_abort(&u);
    CHECK(boot(KW_BOOT_RESET_WATCHDOG, 4) == KW_OK && kw_update_result() == KW_UPD_R_NONE);
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && u.slot == 3);
    kw_update_abort(&u);

    /* X hangs: the watchdog brings R back, the slot is marked, and no trial starts any more.
     * X가 멈추면 워치독이 R을 복구한다. 해당 slot에 표시가 남고 더는 시험 시동하지 않는다. */
    image(2, 12, 1000);
    CHECK(install(2, 0, 512) == KW_OK && trial(3, 10) == 1 && boot(KW_BOOT_RESET_SOFTWARE, 3) == KW_OK);
    CHECK(kw_update_result() == KW_UPD_R_TRIAL);
    CHECK(boot(KW_BOOT_RESET_WATCHDOG, 4) == KW_OK && kw_update_result() == KW_UPD_R_RETURNED);
    CHECK(state(3) == KW_UPD_TRIED && look_at(3).tried == 1 && trial(3, 0) == KW_EPERM);
    CHECK(kw_boot_trial_pending() == 0 && kw_update_confirm() == KW_OK);
    CHECK(boot(KW_BOOT_RESET_SOFTWARE, 4) == KW_OK && kw_update_result() == KW_UPD_R_NONE);

    /* X is refused by the loader.
     * 로더가 X를 거부한다. */
    CHECK(install(2, 0, 512) == KW_OK && kw_update_finish(&u) == KW_EINVAL && state(3) == KW_UPD_PENDING);
    raw(3)[4096] ^= 1;
    CHECK(trial(3, 0) == 1 && boot(KW_BOOT_RESET_SOFTWARE, 4) == KW_OK && kw_update_result() == KW_UPD_R_RETURNED);
    CHECK(state(3) == KW_UPD_TRIED);

    /* The power fails while X runs: nobody knows of a trial but the slot.
     * X 실행 중 전원이 끊기면 slot에만 시험 기록이 남는다. */
    CHECK(install(2, 0, 512) == KW_OK && trial(3, 0) == 1 && boot(KW_BOOT_RESET_SOFTWARE, 3) == KW_OK && !(handed.flags & KW_BOOT_F_WDT));
    CHECK(power_on(4) == KW_OK && kw_update_result() == KW_UPD_R_NONE && state(3) == (bl1 ? KW_UPD_TRIED : KW_UPD_PENDING));
    if (!bl1)                                                           /* once more, as nothing has recorded it
         * 기록이 없으므로 한 번 더 시험한다 */
        CHECK(trial(3, 0) == 1 && boot(KW_BOOT_RESET_SOFTWARE, 3) == KW_OK && kw_update_confirm() == KW_OK);
}

/* A reset between the confirm word and the end of the request (F8): the trial has ended well, and nobody says that it came back.
 * 확정 워드를 쓴 뒤 요청을 마치기 전에 리셋한다(F8). 시험은 성공했고 되돌아온 것으로 보고하지 않는다. */
static void test_reset_after_word(uint32_t bl1)
{
    uint32_t req[3];

    if (bl1)
        fresh_bl1();
    else
        fresh();
    image(2, 11, 1000);
    CHECK(install(2, 0, 512) == KW_OK && trial(4, 9) == 1 && boot(KW_BOOT_RESET_SOFTWARE, 4) == KW_OK);
    memcpy(req, &KW_BOOT_SHARE->req, sizeof req);
    CHECK(kw_update_confirm() == KW_OK && memcmp(req, &KW_BOOT_SHARE->req, sizeof req) != 0);
    memcpy(&KW_BOOT_SHARE->req, req, sizeof req);
    ncalls = 0;
    CHECK(boot(KW_BOOT_RESET_WATCHDOG, 4) == KW_OK && kw_update_result() == KW_UPD_R_NONE && state(4) == KW_UPD_CONFIRMED);
    CHECK(changes(0) == 0 && boot(KW_BOOT_RESET_SOFTWARE, 4) == KW_OK && kw_update_result() == KW_UPD_R_NONE);
}

/* Two slots wait, which this updater never leaves behind: nobody can say which of them was tried, so none is marked.
 * 이 업데이터가 만들지 않는 상황인 두 slot 동시 대기다. 어느 slot을 시험했는지 알 수 없어서 둘 다 표시하지 않는다. */
static void test_two_wait(void)
{
    fresh();
    place(4, 11, 0);
    CHECK(trial(4, 0) == 1);
    place(2, 5, TRIAL);
    CHECK(boot(KW_BOOT_RESET_SOFTWARE, 4) == KW_OK && kw_update_result() == KW_UPD_R_TRIAL);
    ncalls = 0;
    CHECK(boot(KW_BOOT_RESET_WATCHDOG, 3) == KW_OK && kw_update_result() == KW_UPD_R_RETURNED && changes(0) == 0);
    CHECK(state(2) == KW_UPD_PENDING && state(4) == KW_UPD_PENDING);
}

/* The ROM knows no board: it has tried a BL1 that this firmware would refuse. Its mark is due all the same (contract 4.3).
 * ROM은 보드 정보를 몰라 이 펌웨어라면 거부할 BL1을 시험했다. 그래도 표시해야 한다(규약 4.3). */
static void test_foreign_trial(void)
{
    struct kw_update_slot s;

    fresh_bl1();
    image(1, 4, 1000);
    put32(file + AT_IDS, 0x00024B01u);
    seal_file();
    put(2, TRIAL);
    CHECK(kw_boot_request(KW_BOOT_REQ_TRIAL_SENT, 0) == KW_OK);
    CHECK(start_as(MEDIUM, 1, 1, 3, 1) == KW_OK && kw_update_result() == KW_UPD_R_RETURNED && get_words(2) == (TRIAL | TRIED));
    s = look_at(2);
    CHECK(s.state == KW_UPD_INVALID && s.reject == 0x17 && s.tried == 1 && changes(0) == 1);
    CHECK(kw_boot_request(0, KW_BOOT_REQ_TRIAL_SENT) == KW_OK);
    bad_slot = 2;                                                       /* the record cannot be read: the header says enough
         * 레코드를 읽을 수 없어도 헤더만으로 충분하다 */
    bad_off = 512;
    bad_result = KW_EIO;
    CHECK(reject(2) == 0x17);
    bad_slot = 0;
}

/* The mark of a trial that came back cannot be written: the start is not over before it is.
 * 시험에서 되돌아왔다는 표시를 쓸 수 없다. 표시를 쓸 때까지 시동은 끝나지 않는다. */
static void test_mark_fails(void)
{
    fresh();
    image(2, 11, 1000);
    CHECK(install(2, 0, 512) == KW_OK && trial(4, 0) == 1 && loaders(KW_BOOT_RESET_SOFTWARE) == 4);
    CHECK(kw_boot_init() == KW_OK && loaders(KW_BOOT_RESET_WATCHDOG) == 3);
    memset(&upd, 0, sizeof upd);
    kw_mutex_init(&lock);
    CHECK(kw_boot_init() == KW_OK);
    lose = 1;
    CHECK(kw_update_init() == KW_EIO && kw_update_result() == KW_UPD_R_NONE && kw_update_confirm() == KW_ENODEV);
    CHECK(kw_update_init() == KW_OK && kw_update_result() == KW_UPD_R_RETURNED && state(4) == KW_UPD_TRIED);
    CHECK(kw_update_init() == KW_OK);
}

/* ---- U8: confirmation ----
 * U8 확정 */
static void test_confirm_bl1(void)
{
    fresh_bl1();
    image(1, 4, 1000);
    CHECK(install(1, 0, 512) == KW_OK && trial(2, 5) == 1 && boot(KW_BOOT_RESET_SOFTWARE, 3) == KW_OK);
    CHECK(handed.bl1_slot == 2 && handed.bl1_how == 2 && handed.fw_how == 1 && kw_update_result() == KW_UPD_R_TRIAL);
    place(3, 10, 0);                                                    /* both without their word: the BL1 gets it first
         * 둘 다 워드가 없으면 BL1에 먼저 기록한다 */
    ncalls = 0;
    CHECK(kw_update_confirm() == KW_OK && changes(2) == 1 && changes(3) == 1 && calls[0].slot == 2);
    CHECK(get_words(2) == (CONFIRM | TRIAL) && get_words(3) == CONFIRM && kw_boot_trial_pending() == 0);
    ncalls = 0;
    CHECK(kw_update_confirm() == KW_OK && changes(0) == 0);
    CHECK(kw_update_mirror_bl1() == KW_OK && kw_update_confirm() == KW_OK && state(1) == KW_UPD_CONFIRMED);     /* the mirror stays
         * 미러는 남는다 */
    CHECK(boot(KW_BOOT_RESET_SOFTWARE, 3) == KW_OK && handed.bl1_slot == 1 && handed.bl1_version == 4);

    /* A BL1 that comes back: the request shows it, no BL1 has marked it.
     * 시험에서 되돌아온 BL1이다. 요청으로 이를 알 수 있고 어떤 BL1도 표시하지 않았다. */
    image(1, 5, 1000);
    CHECK(install(1, 0, 512) == KW_OK && trial(2, 5) == 1 && boot(KW_BOOT_RESET_SOFTWARE, 3) == KW_OK && handed.bl1_slot == 2);
    CHECK(boot(KW_BOOT_RESET_WATCHDOG, 3) == KW_OK && handed.bl1_slot == 1 && kw_update_result() == KW_UPD_R_RETURNED);
    CHECK(state(2) == KW_UPD_TRIED);
}

static void test_confirm_errors(void)
{
    blank();                                                            /* a device fresh from the factory confirms itself
         * 출고 직후 장치가 스스로 확정한다 */
    place(1, 3, 0);
    place(3, 10, 0);
    CHECK(power_on(3) == KW_OK && kw_update_result() == KW_UPD_R_LAST_RESORT);
    ncalls = 0;
    lose = 1;
    CHECK(kw_update_confirm() == KW_EIO && changes(3) == 0 && get_words(3) == 0);       /* no firmware before its BL1
         * BL1을 확정하기 전에 펌웨어를 확정하지 않는다 */
    CHECK(kw_update_confirm() == KW_OK && get_words(1) == CONFIRM && get_words(3) == CONFIRM);
    fresh_bl1();
    memset(raw(3), 0, 512);
    CHECK(kw_update_confirm() == KW_EIO);                               /* what runs is gone / 실행 중인 이미지가 사라졌다 */

    /* A loader that does not know the board (contract 0x17) has started images that this firmware would refuse.
     * 보드 정보를 모르는 로더(규약 0x17)가 이 펌웨어라면 거부할 이미지를 시동했다. */
    blank();
    image(1, 3, 1000);
    put32(file + AT_IDS, 0x00014B01u);
    seal_file();
    put(1, CONFIRM);
    image(2, 10, 1000);
    put32(file + AT_IDS, 0x00014B01u);
    file[AT_CPU] = 4;
    seal_file();
    put(3, 0);
    put(4, 0);
    test_board = 2;
    CHECK(start_as(MEDIUM, 1, 1, 3, 3) == KW_OK && state(1) == KW_UPD_CONFIRMED && state(3) == KW_UPD_NEW);
    CHECK(reject(4) == 0x16);                                           /* what does not run is judged as before
         * 실행 중이 아닌 이미지는 계속 기존 기준으로 판정한다 */
    CHECK(kw_update_confirm() == KW_OK && get_words(3) == CONFIRM);
    CHECK(kw_update_mirror_bl1() == KW_OK && get_words(2) == CONFIRM && memcmp(raw(1) + 4096, raw(2) + 4096, 1024) == 0);
    test_board = 1;
}

/* The word of the BL1 is refused once: the firmware has its own all the same, and the repeated call does all that is left.
 * BL1의 워드 기록이 한 번 거부된다. 그래도 펌웨어에는 자체 워드가 기록되고 다시 호출하면 남은 작업을 모두 처리한다. */
static void test_confirm_again(void)
{
    fresh_bl1();
    image(1, 1, 900);
    CHECK(install(1, KW_UPDATE_F_DOWNGRADE, 512) == KW_OK && trial(2, 1) == 1 && loaders(KW_BOOT_RESET_SOFTWARE) == 3);
    place(3, 10, 0);
    CHECK(start() == KW_OK && look_at(2).running == 1);
    deny = 1;
    CHECK(kw_update_confirm() == KW_EPERM && get_words(3) == CONFIRM && !(get_words(2) & CONFIRM));
    CHECK(kw_boot_trial_pending() == 1 && state(1) == KW_UPD_CONFIRMED);
    CHECK(kw_update_confirm() == KW_OK && state(2) == KW_UPD_CONFIRMED && kw_boot_trial_pending() == 0);
    CHECK(state(1) < KW_UPD_NEW);                                       /* the higher BL1 would win at the next reset
         * 다음 리셋에서는 버전이 높은 BL1이 선택된다 */
}

/* A lower or equal version, installed on purpose, stays (F9).
 * 의도적으로 설치한 같거나 낮은 버전은 유지한다(F9). */
static void test_downgrade(uint32_t type, uint32_t version)
{
    uint32_t slot = type == 1u ? 2 : 4, old = type == 1u ? 1 : 3;

    fresh_bl1();
    image(type, version, 900);
    CHECK(install(type, KW_UPDATE_F_DOWNGRADE, 512) == KW_OK && trial(slot, 1) == 1 && loaders(KW_BOOT_RESET_SOFTWARE) != 0u);
    CHECK(start() == KW_OK && look_at(slot).running == 1 && state(old) == KW_UPD_CONFIRMED);
    CHECK(kw_update_confirm() == KW_OK && state(slot) == KW_UPD_CONFIRMED && state(old) < KW_UPD_NEW);
    CHECK(loaders(KW_BOOT_RESET_SOFTWARE) != 0u && start() == KW_OK && look_at(slot).running == 1);
}
static void test_tidy(void)
{
    test_downgrade(2, 5);
    test_downgrade(2, 10);
    test_downgrade(1, 1);
    test_downgrade(1, 3);
    /* An equal version in the lower slot wins by itself: the old image stays as the way back.
     * 번호가 낮은 slot에 같은 버전이 있으면 자동으로 선택된다. 이전 이미지는 복귀용으로 남긴다. */
    blank();
    place(4, 10, CONFIRM);
    CHECK(power_on(4) == KW_OK);
    image(2, 10, 900);
    CHECK(install(2, KW_UPDATE_F_DOWNGRADE, 512) == KW_OK && trial(3, 1) == 1 && boot(KW_BOOT_RESET_SOFTWARE, 3) == KW_OK);
    CHECK(kw_update_confirm() == KW_OK && state(3) == KW_UPD_CONFIRMED && state(4) == KW_UPD_CONFIRMED);
    CHECK(power_on(3) == KW_OK);
    /* In a start of a confirmed image nothing is tidied: its better partner may have been unreadable that one time.
     * 확정 이미지로 시동할 때는 아무것도 정리하지 않는다. 더 좋은 짝을 이번에만 읽지 못했을 수 있다. */
    fresh();
    place(4, 50, CONFIRM);
    CHECK(start_as(MEDIUM, 0, 0, 3, 1) == KW_OK && kw_update_confirm() == KW_OK && state(4) == KW_UPD_CONFIRMED && changes(0) == 0);
    /* Nor is what comes after the confirmation.
     * 확정 이후에 생긴 것도 정리하지 않는다. */
    place(3, 10, 0);
    place(4, 9, 0);
    CHECK(start_as(MEDIUM, 0, 0, 3, 3) == KW_OK && kw_update_confirm() == KW_OK);
    place(4, 50, CONFIRM);
    CHECK(kw_update_confirm() == KW_OK && state(4) == KW_UPD_CONFIRMED);
    /* Nor the same image in the other slot.
     * 다른 slot의 같은 이미지도 정리하지 않는다. */
    place(4, 10, CONFIRM);
    place(3, 10, 0);
    CHECK(start_as(MEDIUM, 0, 0, 3, 3) == KW_OK && kw_update_confirm() == KW_OK && state(4) == KW_UPD_CONFIRMED);
}

static void test_floors(void)
{
#if KW_CFG_BOOT_ROLLBACK
    uint32_t slot, type;

    fresh_bl1();
    CHECK(kw_update_confirm() == KW_OK && raises == 0);                 /* level 0 / 레벨 0 */
    for (slot = 1; slot <= 3u; slot++) {                                /* a device whose floors are at 5
         * 최저 허용 수준이 5인 장치 */
        image(slot <= 2u ? 1 : 2, slot == 3u ? 10 : 4 - slot, 1000);
        put32(file + AT_ROLLBACK, 5);
        seal_file();
        put(slot, CONFIRM);
    }
    fuse[1] = fuse[2] = 5;
    CHECK(power_on(3) == KW_OK && reject(4) == 0x1B);
    for (type = 1; type <= 2u; type++) {
        image(type, 11, 1000);
        put32(file + AT_ROLLBACK, 4);
        seal_file();
        REFUSED(type, 0, KW_EVERSION, 0x1B);
    }
    put32(file + AT_ROLLBACK, 6);
    seal_file();
    CHECK(install(2, 0, 512) == KW_OK && look_at(4).rollback == 6);
    CHECK(trial(4, 0) == 1 && boot(KW_BOOT_RESET_SOFTWARE, 4) == KW_OK && raises == 0 && fuse[2] == 5);
    CHECK(kw_update_confirm() == KW_OK && raises == 1 && fuse[2] == 6 && fuse[1] == 5);
    CHECK(kw_update_confirm() == KW_OK && raises == 1);
    CHECK(reject(3) == 0x1B);                                           /* the old image has had its time
         * 이전 이미지는 역할을 다했다 */
    fuse[1] = 0;
    fuse[2] = 0;
#else
    CHECK(raises == 0 && fuse[2] == 0);
#endif
}

/* A chip that cannot try: installed confirmed.
 * 시험할 수 없는 칩에서는 확정 상태로 설치한다. */
static void test_in_advance(void)
{
#if KW_CFG_BOOT_NO_RETAINED_RAM
    fresh();
    image(2, 11, 1000);
    CHECK(install(2, KW_UPDATE_F_CONFIRMED, 512) == KW_OK && holds_file(4, CONFIRM) && state(4) == KW_UPD_CONFIRMED);
    CHECK(power_on(4) == KW_OK && kw_update_result() == KW_UPD_R_NONE);
    fresh();
    place(4, 11, 0);
    CHECK(trial(4, 0) == KW_EPERM && get_words(4) == 0);
    image(2, 11, 1000);                                                 /* nor does a word wait for ever, in the way of a BL1
         * 워드가 무한히 대기하며 BL1을 막는 일도 없다 */
    CHECK(install(2, 0, 512) == KW_OK && holds_file(4, 0) && state(4) == KW_UPD_NEW && power_on(3) == KW_OK);
    CHECK(kw_update_begin(&u, 1, 0) == KW_OK);
    kw_update_abort(&u);
    fresh();                                                            /* the word does not get there: no image that is not
         * 워드 기록에 실패하면 미확정 이미지도 남지 않는다 */
    image(2, 11, 1000);
    CHECK(kw_update_begin(&u, 2, KW_UPDATE_F_CONFIRMED) == KW_OK && kw_update_write(&u, file, file_len) == KW_OK);
    lose = 1;                 /* the confirm word itself, before the header / 헤더보다 먼저 쓰는 확정 워드 자체 */
    CHECK(kw_update_finish(&u) == KW_EIO && state(4) < KW_UPD_NEW);
    CHECK(kw_update_begin(&u, 2, KW_UPDATE_F_CONFIRMED) == KW_OK && kw_update_write(&u, file, file_len) == KW_OK);
    lose = NOR ? 1 : 2;
    CHECK(kw_update_finish(&u) == KW_EIO && state(4) < KW_UPD_NEW);
#endif
}

/* ---- U9: revocation ----
 * U9 취소 */
static void test_revoke(void)
{
    fresh();
    CHECK(kw_update_revoke(3) == KW_EPERM && kw_update_revoke(0) == KW_EINVAL && kw_update_revoke(5) == KW_EINVAL && changes(0) == 0);
    CHECK(kw_update_revoke(4) == KW_OK && state(4) < KW_UPD_NEW && changes(0) == 1 && calls[0].op == 'w' && calls[0].off == 0);
    CHECK(get32(raw(4)) == 0 && get32(raw(4) + 124) == 0 && get_words(4) == 0);
    CHECK(get32(raw(4) + 4096) == get32(file + 4096));                  /* no erase / 지우지 않는다 */
    CHECK(kw_update_revoke(4) == KW_OK && power_on(3) == KW_OK);
    fresh();
    lose = 1;
    CHECK(kw_update_revoke(4) == KW_EIO && state(4) == KW_UPD_CONFIRMED);
    CHECK(kw_update_revoke(4) == KW_OK);
    /* No slot runs: the last confirmed one of the pair stays.
     * 실행 중인 slot이 없으면 그 쌍의 마지막 확정 slot을 유지한다. */
    CHECK(start_as(KW_BOOT_MEDIUM_STREAM, 0, 0, 0, 4) == KW_OK && kw_update_revoke(3) == KW_EPERM);
    place(4, 9, CONFIRM);
    CHECK(kw_update_revoke(3) == KW_OK && kw_update_revoke(4) == KW_EPERM);
}

/* ---- U5a: write protection of the flash chip ----
 * U5a 플래시 칩 쓰기 보호 */
#if NOR
static uint32_t write_commands(void)                /* write enable, page program, erase / 쓰기 허용, 페이지 프로그램, 지우기 */
{
    static const uint8_t op[] = { 0x06, 0x02, 0x32, 0x38, 0x20, 0x52, 0xD8, 0x60, 0xC7 };
    uint32_t i, n = 0;

    for (i = 0; i < sizeof op; i++)
        n += hw.count[op[i]];
    return n;
}
/* The board protects this range, or the smallest one that contains it. Returns how, for the way back.
 * 보드는 이 범위나 이를 포함하는 가장 작은 범위를 보호한다. 원래대로 되돌릴 때 쓸 보호 방식을 반환한다. */
static uint32_t protect(uint32_t off, uint32_t len)
{
    static const uint32_t ways[] = { KW_FLASH_PROT_VOLATILE, KW_FLASH_PROT_STORED };
    struct kw_flash_range r;
    uint32_t i;
    int e;

    for (i = 0; i < 2u; i++) {
        r = (struct kw_flash_range){ off, len };
        e = kw_flash_protect(kw_storage[0], &r, ways[i]);
        if (e == KW_ERANGE)
            e = kw_flash_protect(kw_storage[0], &r, ways[i]);
        if (e == KW_OK)
            return ways[i];
    }
    CHECK(!"no way to protect");
    return ways[0];
}
static void test_protection(void)
{
    const struct kw_device *nor = kw_storage[0];
    struct kw_flash_range r;
    uint32_t n, way;

    fresh();
    way = protect(0x20000, 0xE0000);                                    /* both slots, from their heads on
         * 두 slot 모두 맨 앞부터 */
    CHECK(nor_chip_protected(&hw, 0x20000, 1) && nor_chip_protected(&hw, 0x90000, 1));
    n = write_commands();
    CHECK(kw_update_begin(&u, 2, 0) == KW_EPROT && kw_update_revoke(4) == KW_EPROT);
    place(4, 11, 0);
    if (!KW_CFG_BOOT_NO_RETAINED_RAM)
        CHECK(trial(4, 0) == KW_EPROT);
    place(4, 9, CONFIRM);
    place(3, 9, 0);
    CHECK(start_as(MEDIUM, 0, 0, 3, 3) == KW_OK && kw_update_confirm() == KW_EPROT && get_words(3) == 0);
    CHECK(write_commands() == n);
    r = (struct kw_flash_range){ 0, 0 };                                /* the application opens the slots
         * 애플리케이션이 slot을 연다 */
    CHECK(kw_flash_protect(nor, &r, way) == KW_OK && kw_update_confirm() == KW_OK && get_words(3) == CONFIRM);
    CHECK(kw_update_begin(&u, 2, 0) == KW_OK && u.slot == 4);
    image(2, 11, 1000);
    CHECK(send(512) == KW_OK && holds_file(4, word_left(2)));

    /* Only the last 64 KiB of the slot, which a small image would never reach.
     * 작은 이미지로는 닿지 않는 slot의 마지막 64 KiB만 보호한다. */
    if (kw_flash_protect(nor, NULL, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_SCHEME_UNITS) == KW_OK) {
        r = (struct kw_flash_range){ 0xF0000, 0x10000 };
        CHECK(kw_flash_protect(nor, &r, KW_FLASH_PROT_VOLATILE) == KW_OK);
        CHECK(nor_chip_protected(&hw, 0xF0000, 0x10000) && !nor_chip_protected(&hw, 0x90000, 0x60000));
        CHECK(kw_update_begin(&u, 2, 0) == KW_EPROT && kw_update_revoke(4) == KW_OK);
        r = (struct kw_flash_range){ 0, 0 };
        CHECK(kw_flash_protect(nor, &r, KW_FLASH_PROT_VOLATILE) == KW_OK);
        CHECK(kw_update_begin(&u, 2, 0) == KW_OK);
        kw_update_abort(&u);
        /* The rear half of a BL1 slot: the copy asks before it destroys the header.
         * BL1 slot의 뒤쪽 절반이다. 복사할 때 헤더를 무효화하기 전에 묻는다. */
        fresh_bl1();
        place(1, 2, CONFIRM);
        place(2, 3, CONFIRM);
        CHECK(power_on(3) == KW_OK && handed.bl1_slot == 2);
        r = (struct kw_flash_range){ 0x8000, 0x8000 };
        CHECK(kw_flash_protect(nor, &r, KW_FLASH_PROT_VOLATILE) == KW_OK);
        CHECK(nor_chip_protected(&hw, 0x8000, 0x8000) && !nor_chip_protected(&hw, 0, 0x8000));
        ncalls = 0;
        CHECK(kw_update_mirror_bl1() == KW_EPROT && changes(0) == 0 && state(1) == KW_UPD_CONFIRMED);
        r = (struct kw_flash_range){ 0, 0 };
        CHECK(kw_flash_protect(nor, &r, KW_FLASH_PROT_VOLATILE) == KW_OK && kw_update_mirror_bl1() == KW_OK);
        CHECK(kw_flash_protect(nor, NULL, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_SCHEME_RANGE) == KW_OK);
    } else {
        CHECK(strcmp(UPDATE_NOR_PART, "W25Q128JV") != 0);
    }
    CHECK(hw.violations == 0 && hw.one_time_sets == 0);
}
#else
static void test_protection(void) { }
#endif

/* ---- a board that updates less: the only test with update_readonly.overlay.dts ----
 * 업데이트 기능이 제한된 보드에서 update_readonly.overlay.dts를 쓰는 유일한 테스트 */
#ifndef UPDATE_READONLY
#define UPDATE_READONLY 0
#endif
static void test_readonly(void)
{
    struct kw_update_slot s;

    blank();
    place(1, 3, 0);
    place(3, 10, 0);
    place(4, 9, CONFIRM);
    CHECK(start_as(MEDIUM, 1, 3, 3, 3) == KW_OK);
    ncalls = 0;
    CHECK(kw_update_confirm() == KW_EPERM && get_words(3) == CONFIRM && get_words(1) == 0 && kw_boot_trial_pending() == 0);
    CHECK(kw_update_slot(2, &s) == KW_ENODEV && kw_update_revoke(2) == KW_ENODEV && trial(2, 0) == KW_ENODEV);
    CHECK(kw_update_begin(&u, 1, 0) == KW_ENODEV && kw_update_mirror_bl1() == KW_EPERM);
    CHECK(kw_update_begin(&u, 2, 0) == KW_EPERM && kw_update_revoke(4) == KW_EPERM && state(4) == KW_UPD_CONFIRMED);
    place(3, 10, 0);
    CHECK(start_as(MEDIUM, 2, 1, 3, 2) == KW_OK && kw_boot_trial_pending() == 1);   /* from a copy that the board does not name
         * 보드가 지정하지 않은 사본에서 */
    CHECK(kw_update_confirm() == KW_OK && get_words(3) == CONFIRM && kw_boot_trial_pending() == 0);
    place(3, 10, 0);
    CHECK(start_as(MEDIUM, 1, 2, 3, 3) == KW_OK && kw_update_confirm() == KW_EPERM);
    CHECK(kw_boot_trial_pending() == 1);                                /* the BL1 is on trial and has no word
         * BL1이 시험 중이고 워드가 없다 */
}

/* ---- before kw_update_init() ----
 * kw_update_init() 호출 전 */
static void test_not_ready(void)
{
    struct kw_update_slot s;
    const struct kw_device *dev = kw_storage[0];
    uint8_t was = dev->state->state;

    CHECK(kw_update_result() == KW_UPD_R_NONE);
    CHECK(kw_boot_info() == NULL && kw_update_init() == KW_ENODEV);     /* no loader ran / 실행된 로더가 없다 */
    blank();
    place(3, 10, CONFIRM);
    dev->state->state = KW_DEV_FAILED;
    CHECK(power_on(3) == KW_ENODEV);
    CHECK(kw_update_slot(3, &s) == KW_ENODEV && kw_update_begin(&u, 2, 0) == KW_ENODEV && kw_update_write(&u, file, 1) == KW_ENODEV);
    CHECK(kw_update_finish(&u) == KW_ENODEV && trial(3, 0) == KW_ENODEV && kw_update_confirm() == KW_ENODEV);
    CHECK(kw_update_revoke(3) == KW_ENODEV && kw_update_mirror_bl1() == KW_ENODEV);
    kw_update_abort(&u);
    kw_update_abort(NULL);
    dev->state->state = was;
    CHECK(kw_update_init() == KW_OK && look_at(3).running == 1);
}

int main(void)
{
    set_up();
    if (UPDATE_READONLY) {
        test_readonly();
    } else {
        test_not_ready();
        test_guards();
        test_sizes();
        test_states();
        test_media();
        test_update();
        test_bad_files();
        test_bad_transfers();
        test_who_may_write();
        test_read_errors();
        test_lost_record();
        test_factory();
        test_pairs();
        test_trial_refusals();
        if (!KW_CFG_BOOT_NO_RETAINED_RAM) {
            test_trials(0);
            test_trials(1);
            test_reset_after_word(0);
            test_reset_after_word(1);
            test_two_wait();
            test_foreign_trial();
            test_mark_fails();
            test_confirm_bl1();
            test_confirm_again();
            test_tidy();
            test_floors();
        }
        test_confirm_errors();
        test_in_advance();
        test_revoke();
        test_protection();
    }
    CHECK(kw_sim_violations == 0u && failures == 0);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

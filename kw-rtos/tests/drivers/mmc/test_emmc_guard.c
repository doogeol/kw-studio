/* The guards of the eMMC subsystem, one by one (kw/guard.h): what the size of a device is made of, the last check before a command
 * alone and behind memory that somebody has overwritten, the refusal of the device itself, and the stop of all writes. The sweep
 * over the whole of kw/emmc.h is test_emmc_ranges.c, in the same program. Without a layer (KW_GUARD_MUT) some of this fails, and
 * still nothing leaves its area. On the one-thread stand-in.
 * eMMC 서브시스템의 보호 검사(kw/guard.h)를 하나씩 시험한다. 장치 크기의 근거, 명령 직전의 마지막 검사 단독 실행과 메모리를
 * 덮어쓴 뒤의 실행, 장치 자체의 거부, 모든 쓰기 중단을 확인한다. 같은 프로그램의 test_emmc_ranges.c가 kw/emmc.h 전체를 훑는다.
 * 한 단계를 빼면(KW_GUARD_MUT) 일부 테스트가 실패하지만 여전히 어떤 요청도 해당 영역을 벗어나지 않는다. 단일 스레드 대역에서
 * 실행한다. */
#include <kw/storage.h>
#include "kw_sweep.h"
#include "mmc_fixture.h"
#include "../../../subsys/emmc/kw_emmc.c"       /* compiled here: nobody gets past the entry to the last check
                                                 * 진입 검사를 지나 마지막 검사까지 갈 수 없으므로 여기서 직접 컴파일한다. */
#include "../../../subsys/emmc/kw_emmc_erase.c"
static void (*in_front)(void);                  /* what others do while a caller waits for the lock of the host, once
                                                 * 호출자가 호스트 잠금을 기다리는 동안 다른 쪽이 한 번 하는 일 */
static int hooked_lock(const struct kw_device *dev)
{
    void (*f)(void) = in_front;

    in_front = NULL;
    if (f != NULL)
        f();
    return kw_mmc_host_lock(dev);
}
#define kw_mmc_host_lock hooked_lock
#include "../../../subsys/emmc/kw_emmc_storage.c"
#undef kw_mmc_host_lock

static uint8_t nothing[1];
static struct kw_sweep_medium medium = { nothing, nothing, 0, &mmc_card.nlog, 0, 0 };

static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}
/* The record says `site`. A build without a record has none.
 * 기록에 `site`가 표시된다. 기록 기능이 빠진 빌드에는 없다. */
static int tripped(uint32_t site) { return KW_CFG_STORAGE_GUARD < 2 ? trip().trips == 0u : trip().trips != 0u && trip().site == site; }

enum { READ, WRITE, TRIM, OPS };
static int ask(uint32_t op, uint32_t area, uint32_t block, uint32_t count)
{
    return op == READ ? kw_emmc_read(HOST, area, block, mmc_back, count) :
           op == WRITE ? kw_emmc_write(HOST, area, block, mmc_buf, count) :
#if KW_CFG_EMMC_ERASE
           kw_emmc_erase(HOST, area, block, count, KW_EMMC_ERASE_TRIM);
#else
           KW_ENOTSUP;
#endif
}

/* 1: the call ends so, nothing forbidden has happened, and if it was refused the device has seen no command.
 * 1이면 호출이 지정한 결과로 끝났고 금지된 일이 없었으며 거부된 경우 장치에 명령이 전달되지 않았다. */
static int ends(uint32_t op, uint32_t area, uint32_t block, uint32_t count, int want)
{
    int r = KW_OK, ok;

    if (op == TRIM && !KW_CFG_EMMC_ERASE)
        return 1;
    medium.seen = mmc_card.nlog;
    r = ask(op, area, block, count);
    ok = want == KW_OK ? kw_sweep_accepted(&medium, "eMMC", op << 4 | area, block, count, 0) :
                         kw_sweep_refused(&medium, "eMMC", op << 4 | area, block, count, 0);
    mmc_card.violations = 0;
    if (!ok || r != want)
        printf("  call %u, area %u, block 0x%x, count %u: %d, not %d\n", op, area, block, count, r, want);
    return ok && r == want;
}

/* ---- the size of the device ----
 * 장치 크기 */
#define MIB2048 0x400000u

/* A size in one register that the other does not confirm: the device works, the smaller one holds, and get_info() tells.
 * 한 레지스터의 크기를 다른 레지스터에서 확인할 수 없다. 장치는 동작하고 작은 값이 적용되며 get_info()가 알려 준다. */
static void test_capacity(void)
{
    static const struct { char part; uint32_t blocks, stated, csd, size, doubt; } t[] = {
        { 'B', 2097152u, 2097152u, 2097152u, 2097152u, 0 },
        { 'B', 2097152u, 0u, 2097152u, 2097152u, 0 },               /* only the CSD states it / CSD에만 표시된다. */
        { 'B', 2097152u + 1000u, 2097152u + 1000u, 2097152u, 2097152u + 1000u, 0 },     /* the CSD is not finer than 1 MiB
             * CSD의 최소 단위는 1 MiB다. */
        { 'B', 2097152u - 1000u, 2097152u - 1000u, 2097152u, 2097152u - 1000u, 0 },
        { 'B', 2097152u, 2097152u * 2u, 2097152u, 2097152u, 1 },
        { 'B', 2097152u, 2097152u + 1024u, 2097152u, 2097152u, 1 },
        { 'B', 1048576u, 1048576u, 2097152u, 1048576u, 1 },
        { 'B', MIB2048, MIB2048, MIB2048, MIB2048, 0 },
        { 'A', MIB2048 + 1u, MIB2048 + 1u, 0u, MIB2048 + 1u, 0 },
        { 'A', MIB2048, MIB2048, 0u, MIB2048, 1 },                  /* small, with sector addresses: such devices exist
             * 작지만 섹터 주소를 쓰는 장치도 있다. */
        { 'A', 30535680u, 30535680u, 2097152u, 30535680u, 1 },
    };
    struct kw_emmc_info info;
    uint32_t i, op;

    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        mmc_power_on_sized(t[i].part, t[i].blocks, t[i].stated, t[i].csd, 2);
        CHECK(mmc_probe() == 0 && kw_emmc_get_info(HOST, &info) == KW_OK);
        CHECK(info.sec_count == t[i].size && info.size_doubt == t[i].doubt && info.boot_blocks == 512u);
        for (op = READ; op < OPS; op++) {
            CHECK(ends(op, USER, t[i].size - 1u, 1, KW_OK) && ends(op, USER, 0, 1, KW_OK));
            CHECK(ends(op, USER, t[i].size, 1, KW_EINVAL) && ends(op, USER, t[i].size - 1u, 2, KW_EINVAL));
        }
        CHECK(trip().trips == 0u);
    }
}

/* What the first reading of EXT_CSD says and the second does not.
 * EXT_CSD를 처음 읽을 때와 두 번째 읽을 때 값이 달라진 경우 */
static uint32_t lie_at, lies, readings;
static uint8_t lie, truth;
static void liar(void *arg, struct emmc_card *c, uint8_t index, uint32_t cmd_arg)
{
    (void)arg; (void)cmd_arg;
    if (index != 8u)
        return;
    c->ext_csd[lie_at] = (readings & 1u) == 0u && readings / 2u < lies ? lie : truth;
    readings++;
}

static void test_second_reading(void)
{
    static const struct { uint8_t at, says; uint32_t area, end; } t[] = {
        { 215, 0x7F, USER, A_BLOCKS }, { 226, 9, BOOT1, A_BOOT },
    };
    uint32_t i;

    for (i = 0; i < 2u; i++) {
        mmc_power_on('A');
        lie_at = t[i].at;
        lie = t[i].says;
        truth = mmc_card.ext_csd[lie_at];
        readings = 0;
        lies = 1;
        mmc_card.hook = liar;
        CHECK(mmc_probe() == 0 && kw_dev_is_ready(HOST) && mmc_card.commands[0] == 2u && mmc_sound());      /* once: again
             * 한 번이면 다시 시도한다. */
        CHECK(ends(WRITE, t[i].area, t[i].end, 1, KW_EINVAL));

        mmc_power_on('A');
        readings = 0;
        lies = 1000;
        mmc_card.hook = liar;
        CHECK(mmc_probe() == 1 && kw_dev_error(HOST) == KW_EIO && mmc_card.commands[0] == KW_CFG_EMMC_RETRIES + 1u);
        if (kw_dev_is_ready(HOST))              /* a layer is missing. The next one was made of the other reading
                                                 * 한 단계가 빠졌다. 다음 단계는 다른 읽기 결과로 구성했다. */
            CHECK(ends(WRITE, t[i].area, t[i].end, 1, KW_EINVAL));
    }
}

/* A host that says it takes no block: every transfer would last for ever.
 * 한 블록도 받지 못한다고 알리는 호스트다. 모든 전송이 끝나지 않을 것이다. */
static void test_host_without_blocks(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    H->max_blocks = 0;
    CHECK(life_start(HOST, kw_emmc_attach) == KW_EINVAL && mmc_card.nlog == 0u && H->lock.owner == NULL);
    H->max_blocks = 256;
}

/* ---- the entry ----
 * 진입 검사 */
static void test_buffer(void)
{
    uint8_t *const end = (uint8_t *)(UINTPTR_MAX - 1000u);

    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_card.fault.absent = 1;                  /* nobody touches these addresses, whatever is missing
                                                 * 어떤 단계가 빠졌어도 이 주소에는 아무도 접근하지 않는다. */
    CHECK(kw_emmc_read(HOST, USER, 0, end, 2) == KW_EINVAL && kw_emmc_write(HOST, USER, 0, end, 2) == KW_EINVAL);
    CHECK(kw_emmc_read(HOST, USER, 0, mmc_back, 1u << 23) == KW_EINVAL && kw_emmc_write(HOST, USER, 0, mmc_buf, 1u << 23) == KW_EINVAL);
    CHECK(mmc_card.nlog == 0u);
    mmc_card.fault.absent = 0;
#if KW_CFG_EMMC_ERASE                           /* it has no buffer: 4 GiB and more in one call are good
                                                 * 버퍼가 없어 한 번에 4 GiB 이상도 가능하다. */
    CHECK(mmc_start('A') == KW_DEV_READY && ends(TRIM, USER, 0, A_BLOCKS, KW_OK));
#endif
}

/* A block of the device into the running firmware, whichever call reads it.
 * 어떤 호출로 읽든 장치의 한 블록을 실행 중인 펌웨어로 읽어 들이는 경우 */
static void test_dest(void)
{
    uint32_t i, k;

    CHECK(mmc_start('A') == KW_DEV_READY);
    memset(mmc_back, 0x5A, 2048);
    kw_guard_code[0] = (uintptr_t)mmc_back + 512u;
    kw_guard_code[1] = (uintptr_t)mmc_back + 1024u;
    for (k = 1u; k < 1024u; k += 511u)              /* over its start, all of it, over its end
                                                     * 시작을 걸치거나 전체를 덮거나 끝을 걸치는 경우 */
        CHECK(kw_emmc_read(HOST, USER, 0, mmc_back + k, 1) == KW_EINVAL && kw_emmc_get_ext_csd(HOST, mmc_back + k) == KW_EINVAL);
    CHECK(mmc_card.nlog == 0u);
    for (i = 0, k = 0; i < 2048u; i++)
        k += mmc_back[i] != 0x5Au;
    CHECK(k == 0u && kw_emmc_get_ext_csd(HOST, mmc_back) == KW_OK && kw_emmc_get_ext_csd(HOST, mmc_back + 1024) == KW_OK);
    CHECK(mmc_back[1024 + 192] == mmc_card.ext_csd[192] && mmc_back[512] == 0x5A && mmc_back[1023] == 0x5A);
    kw_guard_code[0] = kw_guard_code[1] = 0u;
}

/* ---- the last check alone ----
 * 마지막 검사만 실행 */
static void test_issue(void)
{
    static struct kw_sweep_set blocks, counts;
    static const struct { char part; uint32_t size, boot; } parts[] = { { 'A', A_BLOCKS, 4 }, { 'B', 4096u, 1 } };
    uint32_t p, area, now, i, j, bad = 0, refused = 0;

    for (p = 0; p < 2u; p++) {
        mmc_power_on_sized(parts[p].part, parts[p].size, parts[p].size, p != 0u ? parts[p].size : 0u, parts[p].boot);
        CHECK(mmc_probe() == 0 && kw_mmc_host_lock(HOST) == KW_OK);
        mmc_guard_forget();
        for (area = 0; area < 4u; area++)
            for (now = 0; now < 3u; now++) {
                const uint32_t limit = area > BOOT2 ? 0u : area != USER ? parts[p].boot * 256u : parts[p].size;

                if (now != USER)
                    CHECK(kw_emmc_area_begin(HOST, now) == KW_OK);
                kw_sweep_edges(&blocks, limit, 8);
                kw_sweep_wraps(&blocks, 512);
                kw_sweep_edges(&counts, 256, 8);
                kw_sweep_add(&counts, 1024);
                kw_sweep_add(&counts, 1025);
                for (i = 0; i < blocks.n; i++)
                    for (j = 0; j < counts.n; j++) {
                        const uint32_t b = blocks.v[i], n = counts.v[j], seen = mmc_card.nlog;
                        int good = area == now && n != 0u && kw_sweep_in(b, n, limit), r;

                        if (KW_GUARD_MUT != 0u && (!good || n > 256u))
                            continue;           /* without a layer this is not only a question
                                                 * 한 단계가 없으면 단순한 조회로 끝나지 않는다. */
                        mmc_card.nchunks = 0;   /* an empty medium: the pool would not hold all of them
                                                 * 풀에 모두 들어가지 않으므로 빈 매체를 쓴다. */
                        mmc_guard_forget();     /* the door behind this check lets no write pass after a trip
                                                 * 이 검사 뒤의 진입점은 보호 기능 작동 후 어떤 쓰기도 통과시키지 않는다. */
                        r = emmc_attempt(HOST, area, b, mmc_buf, n, EMMC_OP_WRITE);
                        refused += !good || n > 256u;
                        bad += good && n <= 256u ? r != KW_OK : r != KW_EGUARD || mmc_card.nlog != seen;
#if KW_CFG_EMMC_ERASE
                        mmc_guard_forget();
                        if (good && n <= 1024u) {
                            bad += p == 0u && emmc_erase_piece(HOST, area, b, b + n - 1u, KW_EMMC_ERASE_TRIM) != KW_OK;
                        } else {
                            const uint32_t before = mmc_card.nlog;

                            refused++;
                            bad += emmc_erase_piece(HOST, area, b, b + n - 1u, KW_EMMC_ERASE_TRIM) != KW_EGUARD || mmc_card.nlog != before;
                        }
#endif
                    }
                if (now != USER)
                    CHECK(kw_emmc_area_end(HOST, KW_OK) == KW_OK);
            }
        kw_mmc_host_unlock(HOST);
        CHECK(kw_sim_violations == 0u);
    }
    CHECK(bad == 0u && (KW_GUARD_MUT != 0u || refused > 10000u));
}

/* Seals that are whole and wrong, and one block too many for the host.
 * 온전한 봉인과 잘못된 봉인, 호스트의 한도보다 한 블록 많은 경우 */
static void test_ceilings(void)
{
    uint32_t arg = 7;

    CHECK(mmc_start('B') == KW_DEV_READY && kw_mmc_host_lock(HOST) == KW_OK);
    CHECK(kw_emmc_issue(HOST, USER, 5, 3, 8, &arg) == KW_OK && arg == 5u * 512u);
    arg = 7;
    kw_seal_set(&H->card.top_user, 0xFFFFFFFFu);        /* 32 bits of byte address are 4 GiB: block 0 again behind it
                                                         * 32비트 바이트 주소의 범위는 4 GiB다. 그다음은 다시 블록 0이다. */
    CHECK(kw_emmc_issue(HOST, USER, 0x7FFFFF, 1, 8, &arg) == KW_OK && arg == 0xFFFFFE00u);
    CHECK(kw_emmc_issue(HOST, USER, 0x800000, 1, 8, &arg) == KW_EGUARD && kw_emmc_issue(HOST, USER, 0x7FFFFF, 2, 8, &arg) == KW_EGUARD);
    CHECK(kw_emmc_issue(HOST, USER, 0, 9, 8, &arg) == KW_EGUARD && arg == 0xFFFFFE00u);
    CHECK(emmc_attempt(HOST, USER, 0x800000, mmc_buf, 1, EMMC_OP_WRITE) == KW_EGUARD && mmc_card.nlog == 0u);
    kw_mmc_host_unlock(HOST);
}

/* ---- memory that somebody has overwritten ----
 * 다른 쪽이 덮어쓴 메모리 */
/* A larger size in the plain limits, and the card is asked for what lies behind its end. With that the entry is gone; in a build
 * without the last check nobody is left, which says nothing about the others: what gets through is not counted.
 * 일반 한도에 더 큰 크기를 넣고 카드 끝의 뒤쪽을 요청한다. 이로써 진입 검사는 무력해진다. 마지막 검사까지 빠진 빌드에서는 남은
 * 검사가 없으며 다른 검사에 대해서는 알 수 없으므로 통과한 것을 세지 않는다. */
static void test_wild_write(void)
{
    const uint32_t harm = kw_sweep_harm;
    uint32_t op, area;

    for (area = USER; area <= BOOT2; area++)
        for (op = READ; op < OPS; op++) {
            const uint32_t end = area == USER ? A_BLOCKS : A_BOOT;

            if (op == TRIM && !KW_CFG_EMMC_ERASE)
                continue;
            CHECK(mmc_start('A') == KW_DEV_READY);
            H->card.sec_count = H->card.boot_blocks = 0xFFFFFFFFu;
            CHECK(ends(op, area, end - 1u, 1, KW_OK) && trip().trips == 0u);
            CHECK(ends(op, area, end - 3u, 4, KW_EGUARD) && tripped(KW_GUARD_SITE_EMMC));   /* nothing of it, not its front
                 * 앞부분을 포함해 어느 부분도 허용하지 않는다. */
            CHECK(ends(op, area, end, 1, KW_EGUARD));
            CHECK(ends(op, area, 0xFFFFFFFEu, 1, KW_EGUARD) && mmc_sound());
            if (KW_CFG_STORAGE_GUARD > 1)
                CHECK(trip().start == end - 3u && trip().count == 4u);
        }
    if (KW_SWEEP_MUTANT == 1)
        kw_sweep_harm = harm;
}

/* Sector or byte addresses: with the wrong answer block 8 is block 0x1000, or block 2048 block 4. Nobody else would see it: both
 * are good places of the device.
 * 섹터 주소인지 바이트 주소인지 잘못 알리면 블록 8이 블록 0x1000이 되거나 블록 2048이 블록 4가 된다. 두 위치가 모두 유효해
 * 다른 검사로는 찾지 못한다. */
static void test_mode(void)
{
    uint32_t op, k;

    for (op = READ; op < OPS; op++)
        for (k = 0; k < 4u; k++) {
            const int large = (k & 1u) == 0u;

            if (op == TRIM && !KW_CFG_EMMC_ERASE)
                continue;
            if (k >= 2u && ((KW_GUARD_MUT) & KW_GUARD_BIT(EMMC_MODE)) != 0u)
                continue;                       /* what the command is made of: this check alone looks at it
                                                 * 명령을 만드는 데 쓰는 값은 이 검사만 확인한다. */
            CHECK(mmc_start(large ? 'A' : 'B') == KW_DEV_READY);
            CHECK(ends(op, USER, large ? 8u : 2048u, 1, KW_OK));
            emmc_card_forbid(&mmc_card, USER, large ? 0x1000u : 4u, large ? 0x1100u : 5u);
            if (k < 2u)
                H->card.flags ^= KW_EMMC_F_SECTOR;      /* one wild write / 엉뚱한 곳에 한 번 쓴다. */
            else
                H->card.shift = large ? 9u : 0u;
            CHECK(ends(op, USER, large ? 8u : 2048u, 1, KW_EGUARD) && tripped(KW_GUARD_SITE_SEAL));
            CHECK(ends(op, USER, large ? 8u : 2048u, large ? 0x28u : 8u, KW_EGUARD));
            emmc_card_forbid(&mmc_card, USER, 0, 0);
            H->card.flags = 0;                  /* the next attach finds it out anew / 다음 연결 때 다시 알아낸다. */
            CHECK(mmc_reattach() == KW_DEV_READY);
            mmc_guard_forget();
            CHECK(ends(op, USER, large ? 8u : 2048u, 1, KW_OK));
        }
}

/* The area that is selected is not the one of the call.
 * 선택된 영역이 호출에서 지정한 영역과 다르다. */
static void test_wrong_area(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    H->card.area = BOOT1;
    CHECK(ends(WRITE, USER, 5, 1, KW_EGUARD) && tripped(KW_GUARD_SITE_EMMC) && mmc_card.commands[24] == 0u);
    CHECK(mmc_start('A') == KW_DEV_READY);
    CHECK(kw_mmc_host_lock(HOST) == KW_OK);
    mmc_card.fault.switch_error_index = 179;
    CHECK(emmc_area_set(HOST, BOOT1) != KW_OK && H->card.area == EMMC_AREA_UNSURE);
    CHECK(emmc_attempt(HOST, BOOT1, 5, mmc_buf, 1, EMMC_OP_WRITE) == KW_EGUARD);
    CHECK(emmc_attempt(HOST, USER, 5, mmc_buf, 1, EMMC_OP_WRITE) == KW_EGUARD && mmc_card.commands[24] == 0u);
    kw_mmc_host_unlock(HOST);
    mmc_card.fault.switch_error_index = 0;
    CHECK(kw_emmc_restart(HOST) == KW_OK && H->card.area == USER && mmc_sound());
}

#if KW_CFG_STORAGE_GUARD > 1
static void test_broken_seal(void)
{
    uint32_t op;

    for (op = READ; op < OPS; op++) {
        if (op == TRIM && !KW_CFG_EMMC_ERASE)
            continue;
        CHECK(mmc_start('A') == KW_DEV_READY);
        H->card.top_user.v = 0xFFFFFFFFu;       /* no limit is known: no transfer, not even a read
                                                 * 한도를 알 수 없어 읽기까지 모든 전송을 막는다. */
        CHECK(ends(op, USER, 5, 1, KW_EGUARD) && tripped(KW_GUARD_SITE_SEAL) && mmc_card.nlog == 0u);
        CHECK(ends(READ, BOOT1, 5, 1, KW_OK));  /* the other one is whole / 다른 하나는 온전하다. */
        CHECK(mmc_start('A') == KW_DEV_READY);
        H->card.top_boot.n = 0u;
        CHECK(ends(op, BOOT2, 5, 1, KW_EGUARD) && tripped(KW_GUARD_SITE_SEAL) && ends(READ, USER, 5, 1, KW_OK));
    }
}
#endif

static int open_area(uint32_t id) { return kw_guard_open(id, KW_GUARD_KEY(id)); }

/* ---- behind a trip ----
 * 보호 기능 작동 뒤 */
/* The device refuses an address that both checks have accepted: then the size is wrong, and that is recorded.
 * 두 검사에서 모두 통과한 주소를 장치가 거부한다. 이때는 크기가 잘못되었으므로 기록에 남긴다. */
static void test_card_refuses(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_card.fault.range_err_cmd = 0;
    CHECK(kw_emmc_read(HOST, USER, 77, mmc_back, 3) == KW_EINVAL && tripped(KW_GUARD_SITE_EMMC_CARD) && mmc_sound());
    if (KW_CFG_STORAGE_GUARD > 1)
        CHECK(trip().start == 77u && trip().count == 3u && trip().trips == 1u);
#if KW_CFG_EMMC_ERASE
    CHECK(mmc_start('A') == KW_DEV_READY && kw_mmc_host_lock(HOST) == KW_OK);
    mmc_card.cfg.sec_count = 1000;              /* it has less than it has stated / 장치가 알린 것보다 실제 용량이 작다. */
    CHECK(emmc_erase_piece(HOST, USER, 990, 1010, KW_EMMC_ERASE_TRIM) == KW_EINVAL && tripped(KW_GUARD_SITE_EMMC_CARD));
    kw_mmc_host_unlock(HOST);
    mmc_forgive();
#endif
}

static void test_latch(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_put(USER, 40, 2, 3);
    CHECK(kw_guard_trip(KW_GUARD_SITE_NOR, 0, 0) == KW_EGUARD);         /* any storage / 모든 저장장치 */
    emmc_card_log_clear(&mmc_card);
#if KW_CFG_STORAGE_GUARD_LATCH
    CHECK(ends(WRITE, USER, 40, 1, KW_EGUARD) && ends(WRITE, BOOT1, 40, 2, KW_EGUARD) && ends(TRIM, USER, 40, 1, KW_EGUARD));
#if KW_CFG_EMMC_RELIABLE
    CHECK(kw_emmc_write_reliable(HOST, USER, 40, mmc_buf, 1) == KW_EGUARD);
#endif
    CHECK(mmc_card.nlog == 0u && trip().trips == 1u);
#else
    CHECK(ends(WRITE, USER, 50, 1, KW_OK));
#endif
    CHECK(ends(READ, USER, 40, 2, KW_OK) && mmc_same(mmc_back, 2, 3) && kw_emmc_sync(HOST) == KW_OK && mmc_sound());
    CHECK(kw_emmc_quiesce(HOST) == KW_OK && kw_emmc_restart(HOST) == KW_OK);
}

#if KW_CFG_STORAGE_GUARD_LATCH && KW_CFG_STORAGE_GUARD > 1
static void somebody_trips(void) { (void)kw_guard_trip(KW_GUARD_SITE_NOR, 1, 1); }
static void slot_closes(void) { kw_guard_close(KW_GUARD_ID_FW_A); }
static void (*happens)(void);
static uint8_t happens_at;
static void in_the_middle(void *arg, struct emmc_card *c, uint8_t index, uint32_t cmd_arg)
{
    void (*f)(void) = happens;

    (void)arg; (void)c; (void)cmd_arg;
    if (index != happens_at || f == NULL)
        return;
    happens = NULL;
    f();
}

/* Another driver trips, or the owner of an area closes it: while a caller waits for the lock, and between two pieces of his request.
 * 호출자가 잠금을 기다리는 동안이나 요청의 두 조각 사이에 다른 드라이버에서 보호 기능이 작동하거나 영역 소유자가 쓰기를
 * 막는다. */
static void test_meanwhile(void)
{
    void (*const what[2])(void) = { somebody_trips, slot_closes };
    uint32_t op, k;

    for (op = WRITE; op < OPS; op++)
        for (k = 0; k < 2u; k++) {
            const int want = k == 0u ? KW_EGUARD : KW_EPERM;

            if (op == TRIM && !KW_CFG_EMMC_ERASE)
                continue;
            CHECK(mmc_start('A') == KW_DEV_READY);
            kw_guard_all_open = 0;
            CHECK(open_area(KW_GUARD_ID_FW_A) == KW_OK);
            in_front = what[k];
            CHECK(ends(op, BOOT1, 0x80, 1, want) && in_front == NULL && mmc_card.nlog == 0u);
            CHECK(mmc_start('A') == KW_DEV_READY);      /* forgets the trip / 보호 기능 작동 기록을 지운다. */
            kw_guard_all_open = 0;
            CHECK(open_area(KW_GUARD_ID_FW_A) == KW_OK);
            happens = what[k];
            happens_at = op == WRITE ? 25 : 38;
            mmc_card.hook = in_the_middle;
            if (op == WRITE) {
                CHECK(kw_emmc_write(HOST, BOOT1, 0x80, mmc_buf, 0x300) == want && mmc_card.commands[25] == 1u);
            } else if (k == 0u) {               /* a slot is not longer than one piece / slot의 길이는 한 조각을 넘지 않는다. */
                CHECK(ask(op, USER, 0x2000, 2500) == want && mmc_card.commands[38] == 1u);
            } else {
                happens = NULL;
            }
            CHECK(happens == NULL && mmc_sound());
            mmc_card.hook = NULL;
        }
    kw_guard_close(KW_GUARD_ID_FW_A);
    kw_guard_all_open = 1;
}
#endif

/* ---- what no partition covers ----
 * 어떤 파티션에도 속하지 않는 곳 */
/* Partitions do not restrict kw/emmc.h: the first and the last block of every gap between them, and of the device, can be read,
 * written and trimmed; in the boot areas behind kw_guard_open().
 * 파티션은 kw/emmc.h의 접근을 제한하지 않는다. 파티션 사이의 모든 빈 구간과 장치의 첫 블록 및 마지막 블록을 읽고 쓰고 trim할
 * 수 있다. 부팅 영역은 kw_guard_open() 뒤에 가능하다. */
static void test_gaps(void)
{
    static const uint32_t ends_at[3] = { A_BLOCKS, A_BOOT, A_BOOT };
    uint32_t area, at, i, gaps = 0;

    CHECK(mmc_start('A') == KW_DEV_READY);
    kw_guard_all_open = 0;
    CHECK(open_area(KW_GUARD_ID_EMMC0_BOOT1) == KW_OK && open_area(KW_GUARD_ID_EMMC0_BOOT2) == KW_OK);
    for (area = USER; area <= BOOT2; area++)
        for (at = 0; at < ends_at[area]; ) {
            uint32_t next = ends_at[area], behind = next, k;

            for (i = 0; i < KW_DT_NUM_PARTITIONS; i++) {      /* the next partition from `at` on / `at`부터 찾은 다음 파티션 */
                const struct kw_partition *p = &kw_partitions[i];

                if (kw_storage[p->storage] == HOST && p->hw_part == area && p->start >= at && p->start < next) {
                    next = p->start;
                    behind = p->start + p->count;
                }
            }
            for (k = 0; k < 2u && next > at; k++) {
                const uint32_t b = k == 0u ? at : next - 1u;

                gaps += k;
                mmc_fill(mmc_buf, 1, b);
                CHECK(ends(WRITE, area, b, 1, KW_OK) && mmc_holds(area, b, 1, b));
                CHECK(ends(READ, area, b, 1, KW_OK) && mmc_same(mmc_back, 1, b) && ends(TRIM, area, b, 1, KW_OK));
                CHECK(!KW_CFG_EMMC_ERASE || !mmc_holds(area, b, 1, b));
            }
            at = behind;
        }
    CHECK(gaps == 5u && trip().trips == 0u && mmc_sound());
    kw_guard_close(KW_GUARD_ID_EMMC0_BOOT1);
    kw_guard_close(KW_GUARD_ID_EMMC0_BOOT2);
}

/* ---- what is closed for writing ----
 * 쓰기 금지 영역 */
/* Boot area 1 holds the slot fw-a in the blocks 0x80 to 0x3FF, boot area 2 the slot fw-b; 0x1020 to 0x1027 of the user area is a
 * read-only partition. A write and a trim end as `want`; a refused one has sent nothing.
 * 부팅 영역 1의 블록 0x80~0x3FF에는 slot fw-a가 있고 부팅 영역 2에는 slot fw-b가 있다. 사용자 영역 0x1020~0x1027은 읽기 전용
 * 파티션이다. 쓰기와 trim은 `want`의 결과로 끝나며 거부 시 아무것도 보내지 않는다. */
static void changes(uint32_t area, uint32_t block, uint32_t count, int want)
{
    /* The device model watches as well: without the check it would see a write where nothing may arrive.
     * 장치 모델도 확인한다. 검사가 빠지면 아무것도 오면 안 되는 곳에서 쓰기를 보게 된다. */
    emmc_card_forbid(&mmc_card, area, want == KW_OK ? 0u : block, want == KW_OK ? 0u : block + count);
    CHECK(ends(WRITE, area, block, count, want) && ends(TRIM, area, block, count, want));
#if KW_CFG_EMMC_RELIABLE
    CHECK(kw_emmc_write_reliable(HOST, area, block, mmc_buf, count) == want);
#endif
    emmc_card_forbid(&mmc_card, area, 0, 0);
    CHECK(ends(READ, area, block, count, KW_OK));
}

static void test_closed_areas(void)
{
    static const uint32_t slots[] = { KW_GUARD_ID_FW_A, KW_GUARD_ID_FW_B }, whole[] = { KW_GUARD_ID_EMMC0_BOOT1, KW_GUARD_ID_EMMC0_BOOT2 };
    uint32_t k;

    CHECK(mmc_start('A') == KW_DEV_READY);
    kw_guard_all_open = 0;
    changes(USER, 0x1010, 16, KW_OK);
    changes(USER, 0x101F, 2, KW_EPERM);         /* over the border of a read-only partition: not a part of it either
                                                 * 읽기 전용 파티션의 경계를 넘으면 일부분도 허용하지 않는다. */
    changes(USER, 0x1020, 8, KW_EPERM);
    changes(USER, 0x1027, 1, KW_EPERM);
    changes(USER, 0x1028, 1, KW_OK);
    CHECK(open_area(KW_GUARD_ID_FACTS) == KW_EPERM && kw_part_write(&kw_partitions[KW_PART_FACTS], 0, mmc_buf, 1) == KW_EPERM);
    for (k = 0; k < 2u; k++) {
        const uint32_t area = k == 0u ? BOOT1 : BOOT2, other = 3u - area;
        const struct kw_partition *slot = &kw_partitions[k == 0u ? KW_PART_FW_A : KW_PART_FW_B];

        changes(area, 0, 1, KW_EPERM);
        changes(area, 0x80, 4, KW_EPERM);
        changes(area, A_BOOT - 1u, 1, KW_EPERM);
        CHECK(kw_part_write(slot, 0, mmc_buf, 1) == KW_EPERM);
        CHECK(open_area(whole[k]) == KW_OK);    /* the area alone: not its partitions / 영역만 해당하고 파티션은 제외한다. */
        changes(area, 0, 0x10, KW_OK);
        changes(area, 0x7F, 1, KW_OK);
        changes(area, 0x7F, 2, KW_EPERM);
        changes(area, 0x3FF, 1, KW_EPERM);
        changes(other, 0, 1, KW_EPERM);
        CHECK(open_area(slots[k]) == KW_OK);    /* both / 둘 다 */
        changes(area, 0x7F, 2, KW_OK);
        kw_guard_close(whole[k]);               /* the slot alone / slot만 해당한다. */
        changes(area, 0x7F, 2, KW_EPERM);
        changes(area, 0x80, 0x10, KW_OK);
        changes(area, 0x3FF, 1, KW_OK);
        changes(area, 0x7F, 1, KW_EPERM);
        changes(other, 0x80, 1, KW_EPERM);
        CHECK(kw_part_write(slot, 0x37F, mmc_buf, 1) == KW_OK && kw_part_write(slot, 0x380, mmc_buf, 1) == KW_EINVAL);
        kw_guard_close(slots[k]);
        changes(area, 0x80, 1, KW_EPERM);
    }
#if KW_CFG_EMMC_ERASE
    CHECK(ends(TRIM, USER, 0, 0x2000, KW_EPERM) && ends(TRIM, BOOT1, 0, A_BOOT, KW_EPERM));
#endif
    CHECK(trip().trips == 0u && mmc_sound());
}

static void test_verdict(void) { kw_sweep_verdict(); }

MMC_SUITE_BEGIN(emmc_guard)
    KW_TEST(test_capacity)
    KW_TEST(test_second_reading)
    KW_TEST(test_host_without_blocks)
    KW_TEST(test_buffer)
    KW_TEST(test_dest)
    KW_TEST(test_issue)
    KW_TEST(test_ceilings)
    KW_TEST(test_wild_write)
    KW_TEST(test_mode)
    KW_TEST(test_wrong_area)
#if KW_CFG_STORAGE_GUARD > 1
    KW_TEST(test_broken_seal)
#endif
    KW_TEST(test_card_refuses)
    KW_TEST(test_latch)
#if KW_CFG_STORAGE_GUARD_LATCH && KW_CFG_STORAGE_GUARD > 1
    KW_TEST(test_meanwhile)
#endif
    KW_TEST(test_gaps)
    KW_TEST(test_closed_areas)
    KW_TEST(test_verdict)
MMC_SUITE_END(emmc_guard)

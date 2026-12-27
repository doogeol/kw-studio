/* The world of the update tests: a medium with four slots, image files, and the stages before the firmware as the boot contract
 * describes them (4.1), read by this test from the bytes of the medium. No loader, and nothing of one.
 * 업데이트 테스트 환경은 slot 4개가 있는 매체, 이미지 파일, 부트 규약(4.1)대로 동작하는 펌웨어 이전 단계로 구성된다. 테스트가
 * 매체의 바이트를 직접 읽는다. 로더나 그 일부도 사용하지 않는다. */
#ifndef UPDATE_WORLD_H
#define UPDATE_WORLD_H

#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "boot_stub.h"
#include <devicetree_generated.h>
#include <kw/boot.h>
#include <kw/crc.h>
#include <kw/guard.h>
#include <kw/storage.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"

static int checks, failures;
#define CHECK(cond) do { \
        checks++; \
        if (!(cond) && ++failures < 40) \
            printf("  FAIL %s:%d: %s   [%s]\n", __FILE__, __LINE__, #cond, kw_sim_last_violation()); \
    } while (0)

/* ---- medium ----
 * 매체 */
#if KW_DT_CLASS_FLASH > 0
#include <kw/drivers/flash.h>
#include "nor_chip_model.h"
#include "spi_world.h"
#ifndef UPDATE_NOR_PART
#define UPDATE_NOR_PART "W25Q128JV"
#endif
#define MEDIUM KW_BOOT_MEDIUM_NOR
#define NOR    1
static struct nor_chip hw;
static uint8_t nor_bytes[1 << 24];
static uint8_t *raw(uint32_t slot)
{
    static const uint32_t at[5] = { 0, 0x00000, 0x10000, 0x20000, 0x90000 };

    return nor_bytes + at[slot];
}
static int readable(uint32_t slot, uint32_t off, uint32_t len) { (void)slot; (void)off; (void)len; return 1; }
#else
#include <kw/emmc.h>
#define NOR 0
#if KW_DT_SLOT3_HWPART == 1
#define MEDIUM KW_BOOT_MEDIUM_EMMC_BOOT
#else
#define MEDIUM KW_BOOT_MEDIUM_EMMC_USER
#endif
static uint8_t area_bytes[3][0x200000];
static uint8_t unreadable[3][0x200000 / 512];       /* 1: the device answers a read of the block with an error, until it is written
                                                     * 1이면 해당 블록을 쓸 때까지 장치가 그 블록의 읽기 요청에 오류를 반환한다 */
/* The write cache of the device, for a test that cuts the power: the blocks that were written since the last kw_emmc_sync(), and
 * what they held then. In front of a medium that is not cut the cache cannot be seen.
 * 전원 차단 테스트용 장치 쓰기 캐시다. 마지막 kw_emmc_sync() 이후 쓴 블록과 동기화 당시의 내용을 보관한다. 전원을 끊지 않으면
 * 캐시의 영향이 보이지 않는다. */
#define CACHE_BLOCKS 64u
static struct { uint8_t *at; uint8_t old[512]; } cache[CACHE_BLOCKS];
static uint32_t ncache;
static void cache_note(uint8_t *at)
{
    uint32_t i;

    for (i = 0; i < ncache; i++)
        if (cache[i].at == at)
            return;
    CHECK(ncache < CACHE_BLOCKS);
    if (ncache < CACHE_BLOCKS) {
        cache[ncache].at = at;
        memcpy(cache[ncache++].old, at, 512);
    }
}
static uint8_t *raw(uint32_t slot)
{
    static const uint32_t boot[5] = { 0, 0, 0, 0x10000, 0x10000 }, user[5] = { 0, 0x100000, 0x110000, 0x120000, 0x190000 };

    return MEDIUM == KW_BOOT_MEDIUM_EMMC_BOOT ? area_bytes[2u - slot % 2u] + boot[slot] : area_bytes[0] + user[slot];
}
static uint8_t *bad_block(uint32_t slot, uint32_t off)
{
    return unreadable[0] + (uint32_t)(raw(slot) - area_bytes[0] + off) / 512u;
}
static int readable(uint32_t slot, uint32_t off, uint32_t len)
{
    return memchr(bad_block(slot, off), 1, (len + 511u) / 512u) == NULL;
}
static void (*power)(uint32_t slot, uint32_t off, const uint8_t *what, uint32_t len);
int kw_emmc_read(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count)
{
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if (memchr(unreadable[area] + block, 1, count) != NULL)
        return KW_EIO;
    memcpy(buf, area_bytes[area] + block * 512u, count * 512u);
    return KW_OK;
}
int kw_emmc_write(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count)
{
    uint32_t n;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if (kw_guard_write(dev, area, block, count) != KW_OK)       /* as the eMMC subsystem asks / eMMC 서브시스템의 요청대로 */
        return KW_EPERM;
    for (n = 0; power != NULL && n < count; n++)
        cache_note(area_bytes[area] + (block + n) * 512u);
    memcpy(area_bytes[area] + block * 512u, buf, count * 512u);
    memset(unreadable[area] + block, 0, count);
    return KW_OK;
}
int kw_emmc_sync(const struct kw_device *dev) { (void)dev; ncache = 0; return KW_OK; }
int kw_emmc_quiesce(const struct kw_device *dev) { return kw_emmc_sync(dev); }
int kw_emmc_get_info(const struct kw_device *dev, struct kw_emmc_info *info)
{
    memset(info, 0, sizeof *info);
    info->sec_count = info->boot_blocks = sizeof area_bytes[0] / 512u;
    return kw_dev_is_ready(dev) ? KW_OK : KW_ENODEV;
}
#endif

static uint32_t room(uint32_t slot) { return slot <= 2u ? 0x10000u : 0x70000u; }

/* A test that cuts the power puts its function here. It sees every write (what) and every erase (what is NULL) of a slot before
 * the medium does, in bytes, those of a BL1 included. If the power fails in this one it changes the medium itself and does not
 * return.
 * 전원 차단 테스트가 여기에 함수를 등록한다. 매체에 반영되기 전에 BL1을 포함한 slot의 모든 쓰기(what)와 지우기(what이 NULL)를
 * 바이트 단위로 확인한다. 해당 작업에서 전원이 끊기면 매체를 직접 변경하고 복귀하지 않는다. */
static void (*power)(uint32_t slot, uint32_t off, const uint8_t *what, uint32_t len);

/* The calls that the updater makes, in their order; faults come in here.
 * 업데이터가 호출한 순서대로 기록한다. 여기서 오류를 주입한다. */
struct call { char op; uint8_t slot; uint32_t off, len; };
static struct call calls[2048];
static uint32_t ncalls;
static uint32_t bad_slot, bad_off;      /* reads of this block of the slot give bad_result
                                         * slot의 이 블록을 읽으면 bad_result를 반환한다 */
static int bad_result;
static uint32_t bad_times;              /* so many of them; 0: all / 해당 횟수만큼 적용하며 0이면 모두 적용한다 */
static uint32_t lose;                   /* the n-th write from now changes nothing and says KW_OK, 0: none
                                         * 지금부터 n번째 쓰기는 아무것도 바꾸지 않고 KW_OK를 반환한다. 0이면 적용하지 않는다 */
static uint32_t deny;                   /* the n-th write from now changes nothing and says KW_EPERM, 0: none
                                         * 지금부터 n번째 쓰기는 아무것도 바꾸지 않고 KW_EPERM을 반환한다. 0이면 적용하지
                                         * 않는다 */

static uint32_t astray;                 /* 1: the test has made the updater name a slot that is not the one under work
                                         * 1이면 테스트가 업데이터에서 작업 중인 slot과 다른 slot을 지정하게 했다 */
/* The slots that are open for writing, slot n as bit n (kw/guard.h).
 * 쓰기가 허용된 slot을 나타낸다. 비트 n은 slot n이다(kw/guard.h). */
extern uint32_t kw_guard_open_bits;
static uint32_t open_slots(void)
{
    uint32_t i, found = 0;

    for (i = 0; i < KW_DT_NUM_GUARDS; i++)
        found |= (kw_guard_open_bits >> i & 1u) << kw_guards[i].slot;
    return found;
}
static uint32_t note(char op, const struct kw_partition *p, uint32_t unit, uint32_t count)
{
    /* While a slot is written it is the only one that is open.
     * slot에 쓰는 동안에는 그 slot만 열린다. */
    CHECK(op == 's' || astray != 0u || open_slots() == ((p->flags & KW_PART_RO) ? 0u : 1u << p->index));
    if (ncalls < 2048u)
        calls[ncalls] = (struct call){ op, p->index, unit * KW_DT_SLOT_UNIT, count * KW_DT_SLOT_UNIT };
    return ncalls++;
}
static int t_read(const struct kw_partition *p, uint32_t unit, void *buf, uint32_t count)
{
    if (p->index == bad_slot && unit * KW_DT_SLOT_UNIT == bad_off) {
        if (bad_times != 0u && --bad_times == 0u)
            bad_slot = 0;
        return bad_result;
    }
    return kw_part_read(p, unit, buf, count);
}
static int t_write(const struct kw_partition *p, uint32_t unit, const void *buf, uint32_t count)
{
    note('w', p, unit, count);
    if (lose != 0u && --lose == 0u)
        return KW_OK;
    if (deny != 0u && --deny == 0u)
        return KW_EPERM;
    if (power != NULL)
        power(p->index, unit * KW_DT_SLOT_UNIT, buf, count * KW_DT_SLOT_UNIT);
    return kw_part_write(p, unit, buf, count);
}
#if NOR
static int t_erase(const struct kw_partition *p, uint32_t unit, uint32_t count)
{
    note('e', p, unit, count);
    if (power != NULL)
        power(p->index, unit * KW_DT_SLOT_UNIT, NULL, count * KW_DT_SLOT_UNIT);
    return kw_part_erase(p, unit, count);
}
#endif
static int t_sync(const struct kw_partition *p)
{
    note('s', p, 0, 0);
    return kw_part_sync(p);
}
/* Writes and erases of a slot since the calls were counted anew; slot 0: of all.
 * 호출 횟수를 다시 세기 시작한 뒤 해당 slot에 쓰고 지운 횟수다. slot 0이면 전체를 센다. */
static uint32_t changes(uint32_t slot)
{
    uint32_t i, n = 0;

    for (i = 0; i < ncalls && i < 2048u; i++)
        n += calls[i].op != 's' && (slot == 0u || calls[i].slot == slot);
    return n;
}

/* ---- image files ----
 * 이미지 파일 */
#define FILE_MAX 0x71000u
static uint8_t file[FILE_MAX];
static uint32_t file_len;

static uint32_t get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static uint32_t blocks(uint32_t n) { return (n + 511u) / 512u * 512u; }
static void seal_file(void) { put32(file + 124, kw_crc32(0, file, 124)); }

enum { AT_TYPE = 5, AT_CPU = 6, AT_NIDS = 7, AT_FLAGS_OPT = 8, AT_FLAGS_REQ = 10, AT_SIZE = 12, AT_LOAD = 16, AT_ENTRY = 20, AT_VERSION = 24,
       AT_ROLLBACK = 28, AT_MIN_BL1 = 32, AT_MIN_ROM = 36, AT_SIG = 38, AT_PCRC = 44, AT_IDS = 48 };
/* A good image: type 1 at the loader area, type 2 at the start of code RAM, for chip 4B01 and every board.
 * 정상 이미지다. 종류 1은 로더 영역에, 종류 2는 코드 RAM 시작점에 놓으며 칩 4B01과 모든 보드에 맞는다. */
static void image(uint32_t type, uint32_t version, uint32_t size)
{
    uint32_t i, load = type == 1u ? 0x1001C000u : 0x10000000u;

    memset(file, 0xFF, sizeof file);
    memset(file, 0, 128);
    put32(file, 0x474D494Bu);
    file[4] = 1;
    file[AT_TYPE] = (uint8_t)type;
    file[AT_CPU] = 3;
    file[AT_NIDS] = 1;
    put32(file + AT_SIZE, size);
    put32(file + AT_LOAD, load);
    put32(file + AT_ENTRY, load);
    put32(file + AT_VERSION, version);
    put32(file + AT_IDS, 0x4B01u);
    for (i = 0; i < size; i++)
        file[4096u + i] = (uint8_t)(i * 7u + (i >> 8) + version);
    memset(file + 4096u + size, 0, blocks(size) - size);
    put16(file + AT_SIG, 0);
    put32(file + AT_PCRC, kw_crc32(0, file + 4096, size));
    file_len = 4096u + blocks(size);
    seal_file();
}

/* ---- slots ----
 * 부팅 slot */
enum { CONFIRM = 1, TRIAL = 2, TRIED = 4 };         /* TRIED << n: word n / TRIED << n은 워드 n이다 */
static uint32_t word_of(uint32_t n) { return n == 0u ? 0x4B4F4B4Fu : n == 1u ? 0x4C495254u : 0x44495254u; }
static void set_words(uint32_t slot, uint32_t words)
{
    uint32_t n;

    for (n = 0; n < 6u; n++)
        if ((words >> n) & 1u)
            put32(raw(slot) + 512u + 16u * n, get32(raw(slot) + 124) ^ word_of(n));
}
static uint32_t get_words(uint32_t slot)
{
    uint32_t n, words = 0;

    for (n = 0; n < 6u; n++)
        words |= (uint32_t)(get32(raw(slot) + 512u + 16u * n) == (get32(raw(slot) + 124) ^ word_of(n))) << n;
    return words;
}
/* The file lies in the slot, with these state words.
 * 파일이 이 상태 워드들과 함께 slot에 있다. */
static void put(uint32_t slot, uint32_t words)
{
    memset(raw(slot), 0xFF, room(slot));
    memcpy(raw(slot), file, file_len);
    set_words(slot, words);
}
static void place(uint32_t slot, uint32_t version, uint32_t words)
{
    image(slot <= 2u ? 1 : 2, version, 1000);
    put(slot, words);
}
static void blank(void)
{
    uint32_t slot;

    for (slot = 1; slot <= 4u; slot++)
        memset(raw(slot), NOR ? 0xFF : 0, room(slot));
}

/* ---- the stages before the firmware ----
 * 펌웨어 이전 단계 */
static struct kw_boot_info handed;      /* what they hand over / 이 단계에서 넘기는 정보 */

/* What a loader takes from the state block: one that cannot be read has no word set (contract 2.3).
 * 로더는 상태 블록을 읽을 수 없으면 설정된 워드가 없는 것으로 본다(규약 2.3). */
static uint32_t words_read(uint32_t slot) { return readable(slot, 512, 512) ? get_words(slot) : 0; }
static int usable(uint32_t slot, uint32_t by_bl1, uint32_t bl1_version)
{
    const uint8_t *h = raw(slot);
    uint32_t t = blocks(get32(h + AT_SIZE)), end = by_bl1 ? 0x1001C000u : 0x10020000u;

    return readable(slot, 0, 512) && get32(h) == 0x474D494Bu && h[4] == 1 && get32(h + 124) == kw_crc32(0, h, 124) &&
           h[AT_TYPE] == (slot <= 2u ? 1 : 2) &&
           get32(h + AT_IDS) << 16 == 0x4B010000u && get32(h + AT_LOAD) >= 0x10000000u && t <= end - get32(h + AT_LOAD) &&
           (slot <= 2u || (by_bl1 ? get32(h + AT_MIN_BL1) <= bl1_version : get32(h + AT_MIN_BL1) == 0u));
}
static int loads(uint32_t slot)
{
    const uint8_t *h = raw(slot);

    return readable(slot, 4096, get32(h + AT_SIZE)) && kw_crc32(0, h + 4096, get32(h + AT_SIZE)) == get32(h + AT_PCRC);
}
/* A BL1 sets the first tried word and reads it back.
 * BL1이 첫 번째 시험 완료 워드를 설정하고 다시 읽는다. */
static int mark(uint32_t slot)
{
    uint32_t word = get32(raw(slot) + 124) ^ word_of(2);
#if NOR
    uint8_t what[4], *at = raw(slot) + 544;
    uint32_t i;

    put32(what, word);
    if (power != NULL)
        power(slot, 544, what, 4);
    for (i = 0; i < 4u && !nor_chip_protected(&hw, (uint32_t)(at - nor_bytes), 4); i++)
        at[i] &= what[i];
#else
    uint8_t what[512];

    memcpy(what, raw(slot) + 512, 512);
    put32(what + 32, word);
    if (power != NULL)
        power(slot, 512, what, 512);
    memcpy(raw(slot) + 512, what, 512);
#endif
    return get32(raw(slot) + 544) == word;
}
/* The best slot of a pair among the classes down to `least` (3 trial, 2 confirmed, 1 the rest), or 0. asked: the slot that the
 * request names. by_bl1: a BL1 looks, which goes by the trial word and records the start. *how as in the information block.
 * 한 쌍에서 `least` 이상 등급(3 시험, 2 확정, 1 나머지) 중 가장 좋은 slot 또는 0이다. asked는 요청에 지정된 slot이다.
 * by_bl1이면 BL1이 시험 워드에 따라 선택하고 시동을 기록한다. *how는 정보 블록과 같다. */
static uint32_t choose_from(uint32_t a, uint32_t least, uint32_t asked, uint32_t by_bl1, uint32_t bl1_version, uint8_t *how_)
{
    uint32_t cls, slot, words, c, best, unmarked = 0;

    for (cls = 3; cls >= least; cls--) {
        uint32_t left = 3;

        while (left != 0u) {
            best = 0;
            for (slot = a; slot <= a + 1u; slot++) {
                if (!((left >> (slot - a)) & 1u))
                    continue;
                words = usable(slot, by_bl1, bl1_version) ? words_read(slot) : 0;
                c = !usable(slot, by_bl1, bl1_version) ? 0u :
                    (by_bl1 ? (words & 0x3Fu) == TRIAL && !((unmarked >> slot) & 1u) : slot == asked) ? 3u :
                    (words & CONFIRM) ? 2u : 1u;
                if (c == cls && (best == 0u || get32(raw(slot) + AT_VERSION) > get32(raw(best) + AT_VERSION)))
                    best = slot;
            }
            if (best == 0u)
                break;
            left &= ~(1u << (best - a));
            if (by_bl1 && cls == 3u && !mark(best)) {   /* no start without the mark: one of the rest
                                                         * 표시 없이는 시동할 수 없으므로 나머지 중 하나를 고른다 */
                unmarked |= 1u << best;
                continue;
            }
            if (loads(best)) {
                *how_ = (words_read(best) & CONFIRM) ? 1 : cls == 3u ? 2 : 3;
                return best;
            }
        }
    }
    return 0;
}
/* A reset, up to the first instruction of the firmware. Returns the firmware slot that was started, 0: none.
 * 리셋 후 펌웨어의 첫 명령 직전까지 진행한다. 시동한 펌웨어 slot을 반환하고 없으면 0을 반환한다. */
static uint32_t loaders(uint32_t reason)
{
    const struct kw_boot_req *rq = &KW_BOOT_SHARE->req;
    uint32_t cmd = rq->magic == KW_BOOT_REQ_MAGIC && rq->check == ~rq->cmd ? rq->cmd : 0, pass, bl1 = 0, fw = 0;
    uint32_t want_fw = (cmd >> 2) & 3u;

    memset(&handed, 0, sizeof handed);
    for (pass = 0; pass < 2u && fw == 0u; pass++) {
        bl1 = choose_from(1, pass ? 1 : 2, cmd & 3u, 0, 0, &handed.bl1_how);
        if (bl1 != 0u) {
            handed.bl1_version = get32(raw(bl1) + AT_VERSION);
            fw = choose_from(3, 1, 0, 1, handed.bl1_version, &handed.fw_how);
            break;
        }
        fw = choose_from(3, pass ? 1 : 2, want_fw ? want_fw + 2u : 0, 0, 0, &handed.fw_how);
    }
    handed.version = 1;
    handed.rom = 0x4B010001u;
    handed.medium = MEDIUM;
    handed.reset = (uint8_t)reason;
    handed.cores = 1;
    handed.flags = (uint8_t)(((cmd & 0xFFu) ? KW_BOOT_F_REQ : 0) |
                           ((handed.fw_how == 2u || handed.bl1_how == 2u) && (cmd & 0xFF00u) ? KW_BOOT_F_WDT : 0));
    handed.bl1_slot = (uint8_t)bl1;
    handed.fw_slot = (uint8_t)fw;
    boot_stub_reset(&handed);
    return fw;
}
#endif /* UPDATE_WORLD_H / UPDATE_WORLD_H 끝 */

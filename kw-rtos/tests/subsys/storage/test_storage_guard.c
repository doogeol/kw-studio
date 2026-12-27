/* Areas that are closed for writing (kw/guard.h): boot slots, kw,guarded and read-only partitions of a NOR flash and of a RAM disk.
 * Whichever way a write or an erase takes, it is refused with KW_EPERM and the device sees no command as long as it touches one of
 * them; opened, exactly that one can be written; and nothing else on the device is concerned. Of the slot that the system runs
 * from only the state block can be written, open or not. What is right is computed here from a table of its own. eMMC:
 * tests/drivers/mmc/test_emmc_guard.c. The kernel stand-in, one thread.
 * NOR 플래시와 RAM 디스크의 쓰기 금지 영역(kw/guard.h)인 부트 slot, kw,guarded 및 읽기 전용 파티션을 검사한다. 쓰기나 지우기가
 * 어떤 경로로든 금지 영역 하나에 걸치면 KW_EPERM으로 거부하고 장치에 명령을 보내지 않는다. 열면 해당 영역만 쓸 수 있고 장치의
 * 다른 부분에는 영향이 없다. 시스템이 실행 중인 slot은 열었는지와 관계없이 상태 블록만 쓸 수 있다. 예상 결과는 여기서 자체
 * 표로 계산한다. eMMC는 tests/drivers/mmc/test_emmc_guard.c 참조. 커널 대체 구현에서 스레드 하나를 쓴다. */
#include <devicetree_generated.h>
#include <kw/boot.h>
#include <kw/drivers/block.h>
#include <kw/drivers/flash.h>
#include <kw/guard.h>
#include <kw/kw_atomic.h>
#include <kw/kw_fs.h>
#include <kw/storage.h>
#include "block/ramdev.h"
#include "kw_stub_kernel.h"
#include "kw_sweep.h"
#include "nor_chip_model.h"
#include "spi_world.h"

KW_SWEEP_MAIN

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 40) printf("FAIL %s:%d %s   [%s]\n", __FILE__, __LINE__, #c, \
        kw_sim_last_violation()); } } while (0)

extern kw_atomic_t kw_guard_open_bits;

/* ---- how the system was started ----
 * 시스템 시동 방식 */
static struct kw_boot_info boot;
static int started;
const struct kw_boot_info *kw_boot_info(void) { return started ? &boot : NULL; }
static void runs_from(uint32_t medium, uint32_t bl1, uint32_t fw)
{
    started = 1;
    boot.medium = (uint8_t)medium;
    boot.bl1_slot = (uint8_t)bl1;
    boot.fw_slot = (uint8_t)fw;
}

void kw_busy_wait(uint32_t us) { (void)us; }                /* of kw/spinor.h, which this test does not use
                                                             * 이 테스트에서 쓰지 않는 kw/spinor.h의 정의 */

/* ---- the devices ----
 * 장치 */
#define NOR  (&kw_dev_nor0)
#define DISK (&kw_dev_ramdisk0)
#define SIZE (1u << 22)
static struct nor_chip hw;
static uint8_t array[SIZE], should[SIZE], disk_should[KW_CFG_RAMDISK_BYTES], data[0x30000], back[0x1000];
static struct kw_sweep_medium flash = { array, should, SIZE, &hw.cycles, 0, 0 }, disk = { NULL, disk_should, sizeof disk_should, NULL, 0, 0 };

/* ---- what is closed, in bytes ----
 * 쓰기 금지 범위(바이트) */
struct closed { const struct kw_device *dev; uint32_t lo, hi, id, slot, fixed; };
static const struct closed areas[] = {
    { NOR,  0x000000, 0x010000, KW_GUARD_ID_BL1_A, 1, 0 },
    { NOR,  0x010000, 0x020000, KW_GUARD_ID_BL1_B, 2, 0 },
    { NOR,  0x020000, 0x090000, KW_GUARD_ID_FW_A, 3, 0 },
    { NOR,  0x090000, 0x100000, KW_GUARD_ID_FW_B, 4, 0 },
    { NOR,  0x110000, 0x120000, KW_GUARD_ID_FACTORY, 0, 0 },
    { NOR,  0x120000, 0x130000, KW_GUARD_ID_FACTS, 0, 1 },
    { DISK, 0x1000, 0x2000, KW_GUARD_ID_RAM_CLOSED, 0, 0 },
    { DISK, 0x3000, 0x4000, KW_GUARD_ID_RAM_FIXED, 0, 1 },
};
#define AREAS (sizeof areas / sizeof areas[0])
static uint32_t opened;                                     /* bit i: areas[i] / 비트 i는 areas[i]다 */

static int allowed(const struct kw_device *dev, uint64_t at, uint64_t len)
{
    uint32_t i;

    for (i = 0; i < AREAS; i++) {
        const struct closed *c = &areas[i];
        const int runs = started && boot.medium == KW_BOOT_MEDIUM_NOR && c->slot != 0u && (c->slot == boot.bl1_slot || c->slot == boot.fw_slot);

        if (c->dev == dev && at < c->hi && at + len > c->lo &&
            ((opened >> i & 1u) == 0u || (runs && (at < c->lo + 512u || at + len > c->lo + 1024u))))
            return 0;
    }
    return 1;
}
static int set(uint32_t i, int open)
{
    int r = KW_OK;

    if (open)
        r = kw_guard_open(areas[i].id, KW_GUARD_KEY(areas[i].id));
    else
        kw_guard_close(areas[i].id);
    if (r == KW_OK)
        opened = (opened & ~(1u << i)) | (uint32_t)open << i;
    return r;
}

/* ---- the ways to the medium ----
 * 매체 접근 경로 */
enum way { RAW, PART, PB, CMD, WAYS };
enum { WRITE, ERASE };

/* The partition that holds all of it, NULL: none does.
 * 전체 범위가 들어가는 파티션이며 없으면 NULL이다. */
static const struct kw_partition *holder(const struct kw_device *dev, uint32_t at, uint32_t len)
{
    uint32_t i, unit = dev == NOR ? 1u : RAMDEV_BLOCK;

    for (i = 0; i < KW_DT_NUM_PARTITIONS; i++) {
        const struct kw_partition *p = &kw_partitions[i];

        if (kw_storage[p->storage] == dev && at / unit >= p->start && at / unit + len / unit <= p->start + p->count)
            return p;
    }
    return NULL;
}

/* Writes or erases, and judges. 1: right.
 * 쓰거나 지운 뒤 판정한다. 1이면 올바른 결과다. */
static int request(enum way way, const struct kw_device *dev, int op, uint32_t at, uint32_t len)
{
    struct kw_sweep_medium *m = dev == NOR ? &flash : &disk;
    const struct kw_partition *p = holder(dev, at, len);
    struct kw_part_blockdev pb;
    uint32_t i, unit = dev == NOR ? 1u : RAMDEV_BLOCK, reach = len, from = at, in;
    int r, good;

    if (way == CMD) {                                       /* judged by the blocks of 64 KiB that it touches
                                                             * 접근한 64 KiB 블록을 기준으로 판정한다 */
        from = at & ~0xFFFFu;
        reach = ((at + len + 0xFFFFu) & ~0xFFFFu) - from;
    }
    good = allowed(dev, from, reach);
    if (way == RAW) {
        r = dev == NOR ? op == ERASE ? kw_flash_erase(dev, at, len) : kw_flash_write(dev, at, data, len) :
            kw_block_write(dev, at / RAMDEV_BLOCK, data, len / RAMDEV_BLOCK);
    } else if (way == CMD) {
        const struct kw_flash_cmd c = { .opcode = op == ERASE ? 0x20 : 0x02, .addr_len = 3, .addr = at, .data = op == ERASE ? NULL : data,
                                        .len = op == ERASE ? 0u : len, .flags = KW_FLASH_CMD_WREN | (op == ERASE ? 0u : KW_SPI_MEM_OUT) };
        r = kw_flash_cmd(dev, &c);
    } else if (p == NULL) {
        return 1;
    } else {
        in = at - p->start * unit;
        if (way == PART) {
            r = op == ERASE ? kw_part_erase(p, in / unit, len / unit) : kw_part_write(p, in / unit, data, len / unit);
        } else {
            if (len > 4096u || in / 4096u != (in + len - 1u) / 4096u)
                return 1;
            kw_sweep_begin(m);
            if (kw_blockdev_from_partition(p, &pb, 4096) != KW_OK)
                return 0;
            m->seen = m->commands != NULL ? *m->commands : 0u;
            r = op == ERASE ? pb.bd.erase(pb.bd.ctx, in / 4096u) : pb.bd.prog(pb.bd.ctx, in / 4096u, in % 4096u, data, len);
        }
    }
    if (r != KW_OK)
        return kw_sweep_refused(m, "closed", way << 8 | (uint32_t)op, at, len, 1) && !good && r == KW_EPERM;
    if (good)
        for (i = 0; i < len; i++)
            m->should[at + i] = op == ERASE ? 0xFF : dev == NOR ? m->should[at + i] & data[i] : data[i];
    return kw_sweep_accepted(m, "closed", way << 8 | (uint32_t)op, at, len, 1) && good;
}

/* Around every border, by every way.
 * 모든 경계 주변을 모든 경로로 시험한다. */
static uint32_t sweep(void)
{
    static const uint32_t nor_at[] = { 0x0, 0x10000, 0x20000, 0x90000, 0x100000, 0x110000, 0x120000, 0x130000, 0x140000, SIZE },
                          disk_at[] = { 0x0, 0x1000, 0x2000, 0x3000, 0x4000, 0x5000 };
    uint32_t i, way, bad = 0;

    for (i = 0; i < sizeof nor_at / sizeof nor_at[0]; i++)
        for (way = 0; way < WAYS; way++) {
            const uint32_t b = nor_at[i];

            if (b != 0u) {
                bad += !request(way, NOR, WRITE, b - 1u, 1) + !request(way, NOR, ERASE, b - 0x1000u, 0x1000);
                if (b != SIZE && way != CMD)
                    bad += !request(way, NOR, WRITE, b - 1u, 2) + !request(way, NOR, ERASE, b - 0x1000u, 0x2000) +
                           !request(way, NOR, WRITE, b - 3u, 7);
            }
            if (b == SIZE)
                break;
            bad += !request(way, NOR, WRITE, b, 1) + !request(way, NOR, WRITE, b + 300u, 40) + !request(way, NOR, ERASE, b, 0x1000);
            bad += !request(way, NOR, WRITE, b + 512u, 4) + !request(way, NOR, WRITE, b + 1020u, 4);       /* the state block of a slot
                 * slot의 상태 블록 */
            if (way != CMD)
                bad += !request(way, NOR, WRITE, b + 511u, 4) + !request(way, NOR, WRITE, b + 1020u, 5) + !request(way, NOR, WRITE, b + 512u, 512);
        }
    bad += !request(RAW, NOR, ERASE, 0x100000, 0x20000) + !request(RAW, NOR, WRITE, 0x10F000, 0x23000);     /* over a whole area
         * 영역 전체를 걸쳐서 */
    for (i = 0; i < sizeof disk_at / sizeof disk_at[0]; i++)
        for (way = 0; way < CMD; way++) {
            const uint32_t b = disk_at[i];

            if (b != 0u)
                bad += !request(way, DISK, WRITE, b - 512u, 512) + (b < 0x5000u ? !request(way, DISK, WRITE, b - 512u, 1024) : 0);
            if (b < 0x5000u)
                bad += !request(way, DISK, WRITE, b, 512) + !request(way, DISK, WRITE, b, 4096);
        }
    bad += !request(RAW, DISK, WRITE, 0x800, 0x2000);
    return bad;
}

static void test_closed(void)
{
    uint32_t i, k;

    CHECK(sweep() == 0u);                                   /* closed from the start / 처음부터 쓰기 금지 */
    for (i = 0; i < AREAS; i++) {
        int r = set(i, 1);

        CHECK(r == (areas[i].fixed ? KW_EPERM : KW_OK));
        CHECK(sweep() == 0u);
        for (k = i + 1u; k < AREAS && i == 2u; k++)         /* some at once / 여러 개를 동시에 */
            CHECK(set(k, 1) == (areas[k].fixed ? KW_EPERM : KW_OK));
        if (i == 2u)
            CHECK(sweep() == 0u);
        for (k = 0; k < AREAS; k++)
            (void)set(k, 0);
    }
    CHECK(sweep() == 0u && opened == 0u);
}

/* The slots that the system runs from, open and closed.
 * 시스템이 실행 중인 slot을 연 상태와 닫은 상태에서 검사한다. */
static void test_running(void)
{
    uint32_t i;

    runs_from(KW_BOOT_MEDIUM_NOR, 1, 4);
    CHECK(sweep() == 0u);
    for (i = 0; i < 4u; i++)
        CHECK(set(i, 1) == KW_OK);
    CHECK(sweep() == 0u);
    CHECK(kw_guard_write(NOR, 0, 0x200, 512) == KW_OK && kw_guard_write(NOR, 0, 0x1FF, 1) == KW_EPERM && kw_guard_write(NOR, 0, 0x400, 1) == KW_EPERM);
    CHECK(kw_guard_write(NOR, 0, 0x90200, 4) == KW_OK && kw_guard_write(NOR, 0, 0x90000, 0x70000) == KW_EPERM);
    CHECK(kw_guard_write(NOR, 0, 0x20000, 0x70000) == KW_OK);       /* the other firmware / 다른 펌웨어 */
    runs_from(KW_BOOT_MEDIUM_EMMC_BOOT, 1, 4);              /* another medium: no slot of this one
                                                             * 다른 매체이므로 이 매체의 slot은 해당하지 않는다 */
    CHECK(sweep() == 0u);
    started = 0;                                            /* loaded by a debugger / 디버거로 적재했다 */
    CHECK(sweep() == 0u);
    for (i = 0; i < 4u; i++)
        (void)set(i, 0);
}

static void test_calls(void)
{
    const uint32_t id = KW_GUARD_ID_FACTORY;
    uint32_t i, good;

    CHECK(kw_guard_open(id, 0) == KW_EINVAL && kw_guard_open(id, KW_GUARD_KEY(id + 1u)) == KW_EINVAL && kw_guard_open(id, id) == KW_EINVAL);
    CHECK(kw_guard_open(KW_DT_NUM_GUARDS, KW_GUARD_KEY(KW_DT_NUM_GUARDS)) == KW_EINVAL && kw_guard_open(0xFFFFFFFFu, KW_GUARD_KEY(0xFFFFFFFFu)) == KW_EINVAL);
    CHECK(kw_guard_open(KW_GUARD_ID_FACTS, KW_GUARD_KEY(KW_GUARD_ID_FACTS)) == KW_EPERM);
    CHECK(kw_guard_write(NOR, 0, 0x110000, 1) == KW_EPERM && kw_guard_write(NOR, 0, 0x110000, 0) == KW_OK);
    CHECK(kw_guard_write(NOR, 1, 0x110000, 1) == KW_OK && kw_guard_write(DISK, 0, 0x110000, 1) == KW_OK);    /* another area, another device
         * 다른 영역과 다른 장치 */
    CHECK(kw_guard_write(NOR, 0, 0xFFFFFFF0u, 0x20) == KW_EPERM);           /* a range that goes round reaches the first slot
         * 범위가 오버플로하면 첫 slot까지 닿는다 */
    for (i = 0; i < KW_DT_NUM_PARTITIONS; i++)
        CHECK(((kw_partitions[i].flags & KW_PART_GUARDED) != 0u) == (kw_guard_write(kw_storage[kw_partitions[i].storage], 0, kw_partitions[i].start, 1) == KW_EPERM));
    kw_guard_close(id);                                     /* closed already, and one that does not exist
                                                             * 이미 닫힌 것과 존재하지 않는 것 */
    kw_guard_close(KW_DT_NUM_GUARDS);
    kw_guard_close(0xFFFFFFFFu);
    CHECK(kw_guard_open(id, KW_GUARD_KEY(id)) == KW_OK && kw_guard_open(id, KW_GUARD_KEY(id)) == KW_OK);
    CHECK(kw_guard_write(NOR, 0, 0x110000, 0x10000) == KW_OK && kw_guard_write(NOR, 0, 0x10FFFF, 2) == KW_OK);
    /* A word that nobody has written in this way: all closed.
     * 이 방식으로 아무도 쓰지 않은 워드라면 모두 닫는다. */
    good = kw_guard_open_bits;
    for (i = 0; i < 32u; i++) {
        kw_guard_open_bits = good ^ 1u << i;
        CHECK(kw_guard_write(NOR, 0, 0x110000, 1) == KW_EPERM && kw_guard_write(NOR, 0, 0x90000, 1) == KW_EPERM);
    }
    kw_guard_open_bits = 0xFFFFFFFFu;
    CHECK(kw_guard_write(NOR, 0, 0, 1) == KW_EPERM && kw_guard_open(KW_GUARD_ID_FW_A, KW_GUARD_KEY(KW_GUARD_ID_FW_A)) == KW_OK);
    CHECK(kw_guard_write(NOR, 0, 0x20000, 1) == KW_OK && kw_guard_write(NOR, 0, 0x110000, 1) == KW_EPERM);      /* only the new one
         * 새것만 해당한다 */
    kw_guard_close(KW_GUARD_ID_FW_A);
    CHECK(kw_guard_write(NOR, 0, 0x20000, 1) == KW_EPERM);
}

/* A file system on a closed partition cannot be made; on the opened one it lives, and closed again it can be read only.
 * 닫힌 파티션에는 파일 시스템을 만들 수 없다. 열면 동작하고 다시 닫으면 읽기만 가능하다. */
static void test_file_system(void)
{
    static kw_fs_t fs;
    static struct kw_part_blockdev pb;

    kw_sweep_begin(&flash);
    CHECK(kw_blockdev_from_partition(&kw_partitions[KW_PART_FACTORY], &pb, 0) == KW_OK && kw_fs_format(&fs, &pb.bd) != KW_OK);
    CHECK(kw_sweep_accepted(&flash, "file system", 0, 0, 0, 1));
    CHECK(set(4, 1) == KW_OK && kw_fs_format(&fs, &pb.bd) == KW_OK && kw_fs_mount(&fs, &pb.bd, 0) == KW_OK);
    CHECK(kw_fs_write_file(&fs, "/a", "kept", 4) == KW_OK && set(4, 0) == KW_OK);
    memcpy(should + 0x110000, array + 0x110000, 0x10000);
    CHECK(kw_sweep_accepted(&flash, "file system", 1, 0, 0, 1));
    CHECK(kw_fs_write_file(&fs, "/a", "lost", 4) != KW_OK && kw_fs_read_file(&fs, "/a", back, 4) == 4 && memcmp(back, "kept", 4) == 0);
    CHECK(kw_sweep_accepted(&flash, "file system", 2, 0, 0, 1));
    (void)kw_fs_unmount(&fs);
}

/* The address of an erase or a program where the driver does not look for it: as data, or behind a byte too many. 0x140000 is open,
 * but in four bytes the chip reads it as 0x001400, the first boot slot.
 * 지우기나 프로그램 주소가 데이터로 오거나 바이트 하나가 더 앞에 있어 드라이버가 찾는 위치와 다르다. 0x140000은 열려 있지만
 * 4바이트로 보내면 칩은 첫 부트 slot인 0x001400으로 읽는다. */
static void test_hidden_address(void)
{
    static uint8_t where[4] = { 0x02, 0x00, 0x00, 0x00 }, low[9 + 16];
    static const uint8_t op[] = { 0x20, 0x02 };
    static const uint32_t slot[] = { 0x020000, 0x000040 };
    struct kw_flash_cmd c;
    uint32_t i, k, n;

    for (i = 0; i < 2u; i++)
        for (n = 0; n <= 5u; n++) {
            if (n == 3u)
                continue;
            c = (struct kw_flash_cmd){ .opcode = op[i], .addr_len = (uint8_t)n, .addr = n == 0u ? 0u : 0x140000u,
                                       .data = where, .len = i == 0u && n != 0u ? 0u : 4u, .flags = KW_FLASH_CMD_WREN | KW_SPI_MEM_OUT };
            flash.seen = hw.cycles;
            CHECK(kw_flash_cmd(NOR, &c) == KW_EINVAL && kw_sweep_refused(&flash, "hidden", op[i], n, 0, 1));
        }
    /* An address on four or two lines of which the chip reads one: the data say the rest of it, here a closed slot.
     * 주소를 4개 또는 2개 라인에 보내는데 칩은 한 라인만 읽는다. 나머지 주소는 데이터가 채우며 여기서는 닫힌 slot을 가리킨다. */
    for (i = 0; i < 3u; i++) {
        const uint32_t four = i < 2u;

        memset(low, 0, sizeof low);
        for (k = 0; four && k < 9u; k++)
            low[k] = (uint8_t)(0xEEu | (slot[i] >> (17u - 2u * k) & 1u) << 4 | (slot[i] >> (16u - 2u * k) & 1u));
        c = (struct kw_flash_cmd){ .opcode = op[i & 1u], .addr_len = 3, .addr = four ? 0x2E0000 : 0x2A0000, .data = low,
                                   .len = i == 0u ? 9u : i == 1u ? sizeof low : 3u,
                                   .flags = KW_FLASH_CMD_WREN | KW_SPI_MEM_OUT |
                                            (four ? KW_SPI_MEM_ADDR_4 | KW_SPI_MEM_DATA_4 : KW_SPI_MEM_ADDR_2 | KW_SPI_MEM_DATA_2) };
        if (i == 2u)
            c.opcode = 0x20;
        flash.seen = hw.cycles;
        CHECK(kw_flash_cmd(NOR, &c) == KW_EINVAL && kw_sweep_refused(&flash, "lines", c.opcode, i, 0, 1));
    }
}

int main(void)
{
    const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find("W25Q32JV") }, .link = { array } };
    struct kw_flash_cmd c = { .opcode = 0x20, .addr_len = 3, .addr = 0x20000, .flags = 0 };
    struct kw_guard_trip t;
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    spi_world_map(&kw_sim_host_env);
    nor_chip_init(&hw, &kw_sim_host_env, &cfg);
    hw.t_w = hw.t_pp = hw.t_4k = hw.t_64k = 20;
    xspi_model_attach(&spi_hw[0], 0, &hw.pins);
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(NOR) && kw_dev_is_ready(DISK));
    disk.is = ((struct ramdev_data *)DISK->data)->mem;
    for (i = 0; i < sizeof data; i++)
        data[i] = (uint8_t)(i * 31u + 5u);
    CHECK(kw_storage_attach() == KW_OK);
    kw_sweep_begin(&flash);
    kw_sweep_begin(&disk);
    test_closed();
    test_running();
    test_calls();
    c.flags = 0;                                            /* also without the write enable, which may be left over from before
                                                             * 이전 쓰기 허용 상태가 남을 수 있으므로 쓰기 허용 명령 없이도
                                                             * 시험한다 */
    flash.seen = hw.cycles;
    CHECK(kw_flash_cmd(NOR, &c) == KW_EPERM && kw_sweep_refused(&flash, "command", 0x20, 0x20000, 0, 1));
    test_hidden_address();
    test_file_system();
    CHECK(hw.violations == 0u);
    kw_guard_get(&t);
    CHECK(t.trips == 0u && kw_guard_seen[KW_GUARD_POLICY] > 500u);
    kw_sweep_verdict();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

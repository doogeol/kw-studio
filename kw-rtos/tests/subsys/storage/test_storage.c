/* Host test of the partition layer on the real kernel: windows, arguments, geometry, littlefs on partitions of a NOR chip and
 * of a RAM disk, two file systems on one chip, and a power cut at many places of a write and in every program and erase.
 * 실제 커널에서 파티션 계층을 검사하는 호스트 테스트다. 접근 범위, 인수, 장치 구조, NOR 칩과 RAM 디스크 파티션의 littlefs, 한
 * 칩에 파일 시스템 두 개를 둔 경우를 다룬다. 쓰기의 여러 지점과 모든 프로그램 및 지우기 작업에서 전원을 끊는다. */
#include "kw_test_pool.h"
#include <devicetree_generated.h>
#include <kw/guard.h>
#include <kw/drivers/flash.h>
#include <kw/typed.h>
#include <kw/kw_fs.h>
#include <kw/storage.h>
#include "kw_sim_bus.h"
#include "nor_chip_model.h"
#include "spi_world.h"
#include "../../../doc/examples/flash_read.c"

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

static struct nor_chip hw0, hw1;
static uint8_t array0[1 << 22], array1[1 << 18], copy[1 << 18];
static struct kw_sim_env env;
/* The clock of the chips: it goes on with every look at it, so a wait for a chip ends without host time.
 * 칩 클록은 읽을 때마다 진행되므로 호스트 시간이 흐르지 않아도 칩 대기가 끝난다. */
static uint64_t chip_us;
static uint64_t now(void *host) { (void)host; return __atomic_add_fetch(&chip_us, 1u, __ATOMIC_SEQ_CST); }

static const struct kw_partition *const a = &kw_partitions[KW_PART_A], *const b = &kw_partitions[KW_PART_B],
                                 *const c = &kw_partitions[KW_PART_C], *const ram = &kw_partitions[KW_PART_RAM],
                                 *const ram_head = &kw_partitions[KW_PART_RAM_HEAD];
static struct kw_storage_geometry g;
static struct kw_part_blockdev pb, pb2;
static kw_fs_t fs, fs2;
static uint8_t buf[8192], back[8192];

static void chip(struct nor_chip *hw, const char *name, uint8_t *array, uint32_t cs)
{
    const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find(name) }, .link = { array } };

    nor_chip_init(hw, &env, &cfg);
    hw->t_w = hw->t_pp = 3;
    hw->t_4k = hw->t_64k = 20;
    hw->t_rst = 0;                      /* the driver waits for it by the time of the kernel, which this clock does not follow
                                         * 드라이버는 커널 시간에 따라 기다리지만 이 클록은 커널 시간을 따르지 않는다 */
    xspi_model_attach(&spi_hw[0], cs, &hw->pins);
}

void kw_test_boot(void)
{
    kw_sim_bus_reset();
    env = kw_sim_host_env;
    env.now_us = now;
    spi_world_map(&env);
    chip(&hw0, "W25Q32JV", array0, 0);
    chip(&hw1, "old-256K", array1, 1);
    CHECK(kw_dev_init(0) == 0);
}

static uint32_t count_of(const uint8_t *p, uint32_t len, uint8_t v)
{
    uint32_t i, n = 0;

    for (i = 0; i < len; i++)
        n += p[i] == v;
    return n;
}

static void test_not_ready(void)
{
    CHECK(read_fixed(buf) == KW_ENODEV);
    CHECK(kw_part_read(b, 0, buf, 1) == KW_ENODEV && kw_part_geometry(b, &g) == KW_ENODEV && kw_part_geometry(ram, &g) == KW_ENODEV);
    CHECK(kw_blockdev_from_partition(b, &pb, 0) == KW_ENODEV);
    CHECK(kw_storage_attach() == KW_ENODEV);
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_nor0) && kw_dev_is_ready(&kw_dev_nor1) && kw_dev_is_ready(&kw_dev_ramdisk0));
}

/* Use the published app unchanged. Make both the chip and the byte offset observable.
 * 문서의 앱을 그대로 실행한다. 어느 칩의 어느 오프셋에서 읽었는지 값으로 확인한다. */
static void test_read_example(void)
{
    struct settings_reader reader = {0};
    uint8_t saved[16], *data = array0 + 0x1000u;
    kw_flash_t flash = KW_HANDLE(NOR0);
    uint32_t i, held = 0u;
    uint32_t refs = kw_dev_nor0.state->refs, other = kw_dev_nor1.state->refs;

    memcpy(saved, data, sizeof saved);
    for (i = 0; i < sizeof saved; i++)
        data[i] = (uint8_t)(0x40u + i);
    memset(buf, 0xa5, 17u);
    _Static_assert(sizeof(struct settings_reader) == 1u, "one-byte reader");
    CHECK(settings_select(NULL, "nor0") == KW_EINVAL);
    CHECK(read16(reader.flash, buf) == KW_ENODEV);
    CHECK(settings_select(&reader, "nor0") == KW_OK && kw_dev_nor0.state->refs == refs);
    CHECK(read16(reader.flash, buf) == KW_OK && memcmp(buf, data, 16u) == 0 && buf[16] == 0xa5u);
    CHECK(read16(reader.flash, buf) == KW_OK && kw_dev_nor0.state->refs == refs);
    memset(buf, 0xa5, 17u);
    CHECK(settings_select(&reader, "nor1") == KW_ENODEV && reader.flash.slot == 0u);
    CHECK(read16(reader.flash, buf) == KW_ENODEV && count_of(buf, 17u, 0xa5) == 17u);
    CHECK(settings_select(&reader, "nor0") == KW_OK && settings_select(&reader, NULL) == KW_ENODEV);
    CHECK(read16(reader.flash, buf) == KW_ENODEV && count_of(buf, 17u, 0xa5) == 17u);
    CHECK(settings_select(&reader, "nor0") == KW_OK && settings_select(&reader, "ram0") == KW_ENODEV);
    CHECK(read16(reader.flash, buf) == KW_ENODEV && count_of(buf, 17u, 0xa5) == 17u);
    CHECK(kw_dev_nor0.state->refs == refs && kw_dev_nor1.state->refs == other);
    CHECK(read_named(NULL, buf) == KW_ENODEV && read_named("", buf) == KW_ENODEV);
    CHECK(read_named("missing", buf) == KW_ENODEV && read_named("ram0", buf) == KW_ENODEV);
    CHECK(read16((kw_flash_t){ KW_HANDLE(RAM0).slot }, buf) == KW_ENODEV);
    CHECK(read16((kw_flash_t){ UINT8_MAX }, buf) == KW_ENODEV);
    CHECK(read_only_nor0("nor1", buf) == KW_ENODEV && count_of(buf, 17u, 0xa5) == 17u);
    CHECK(read_named("nor1", buf) == KW_OK && memcmp(buf, array1 + 0x1000u, 16u) == 0);
    CHECK(read_fixed(buf) == KW_OK && memcmp(buf, data, 16u) == 0 && buf[16] == 0xa5u);
    CHECK(read_named("nor0", NULL) == KW_EINVAL && kw_dev_nor0.state->refs == refs);
    CHECK(kw_dev_nor1.state->refs == other);

    /* Reach the limit through the API. A failed get must never put another caller's reference.
     * API로 참조 수를 채운다. 획득에 실패한 호출이 다른 호출자의 참조를 반납하면 안 된다. */
    while (held < UINT8_MAX && kw_dev_get(flash) == KW_OK)
        held++;
    memset(buf, 0xa5, 17u);
    CHECK(refs + held == UINT8_MAX && read_only_nor0("nor0", buf) == KW_EBUSY);
    CHECK(kw_dev_nor0.state->refs == UINT8_MAX && count_of(buf, 17u, 0xa5) == 17u);
    for (; held != 0u; held--)
        kw_dev_put(flash);
    CHECK(read_only_nor0("nor0", buf) == KW_OK && memcmp(buf, data, 16u) == 0 && buf[16] == 0xa5u);
    CHECK(kw_dev_nor0.state->refs == refs && kw_dev_nor1.state->refs == other);
    memcpy(data, saved, sizeof saved);
}

/* No wrong-class or foreign object may reach a method, even through the raw ABI.
 * 기존 포인터 API에서도 다른 종류의 장치 또는 등록되지 않은 객체로 드라이버를 호출할 수 없다. */
static void test_device_types(void)
{
    struct kw_device copy_dev = kw_dev_nor0;
    struct kw_partition copy_part = *b;
    const struct kw_device *bad[] = { NULL, &kw_dev_ramdisk0, &kw_dev_spi0, &copy_dev };
    kw_flash_t flash = KW_HANDLE(NOR0);
    kw_flash_t dynamic = kw_flash_find("nor0");
    kw_flash_t selected[] = { flash, KW_HANDLE(NOR1) };
    const struct kw_spi_config cfg = { .hz = 1000000u, .bits = 8u };
    const struct kw_spi_buf tx = { .tx = buf, .len = 1u };
    const struct kw_spi_mem_op op = { 0 };
    kw_block_t disk = KW_HANDLE(RAM0);
    int (*raw)(const struct kw_device *, uint32_t, void *, uint32_t) = kw_flash_read;
    uint32_t i;

    _Static_assert(sizeof(kw_flash_t[16]) == 16u, "compact flash handles");
    CHECK(kw_dev_get(flash) == KW_OK);
    CHECK(kw_flash_read(flash, 0, buf, 1) == KW_OK && buf[0] == array0[0]);
    CHECK(kw_flash_read(dynamic, 0, buf, 1) == KW_OK && buf[0] == array0[0]);
    i = 0;
    CHECK(kw_flash_read(selected[i++], 0, buf, 1) == KW_OK && i == 1u);
    kw_dev_put(flash);
    CHECK(kw_dev_resolve_slot(flash.slot, KW_CLASS_FLASH) == &kw_dev_nor0);
    CHECK(kw_dev_resolve_slot(flash.slot, KW_CLASS_SPI) == NULL);
    CHECK(kw_dev_resolve_slot(0u, KW_CLASS_FLASH) == NULL);
    CHECK(kw_dev_resolve_slot(256u + flash.slot, KW_CLASS_FLASH) == NULL);
    CHECK(kw_dev_resolve_slot(UINT32_MAX, KW_CLASS_FLASH) == NULL);
    CHECK(kw_block_read(disk, 0, buf, 1) == KW_OK);
    /* Three disks use the shared resolver. The object must still be the exact one selected.
     * 공통 검색 경로에서도 장치 세 개 중 선택한 장치에만 접근한다. */
    kw_block_t first = kw_block_find("ram1"), second = kw_block_find("ram2");
    CHECK(kw_block_unwrap(first) == &kw_dev_ramdisk1 && kw_block_unwrap(second) == &kw_dev_ramdisk2);
    CHECK(kw_block_bind(first, &kw_dev_ramdisk2).slot == 0u);
    CHECK(kw_block_bind(second, &kw_dev_ramdisk2).slot == KW_HANDLE(RAM2).slot);
    memset(buf, 0xa5, 512u);
    CHECK(kw_block_write(first, 0, buf, 1) == KW_OK);
    memset(buf, 0x5a, 512u);
    CHECK(kw_block_write(second, 0, buf, 1) == KW_OK);
    CHECK(kw_block_read(KW_HANDLE(RAM1), 0, buf, 1) == KW_OK && count_of(buf, 512u, 0xa5) == 512u);
    CHECK(kw_block_read(KW_HANDLE(RAM2), 0, buf, 1) == KW_OK && count_of(buf, 512u, 0x5a) == 512u);
    CHECK(kw_flash_find("ram0").slot == 0u && kw_flash_find(NULL).slot == 0u);
    CHECK(kw_flash_find("missing").slot == 0u && kw_flash_find("nor1").slot == KW_HANDLE(NOR1).slot);
    CHECK(kw_flash_bind(flash, kw_dev_find("nor0")).slot == flash.slot);
    CHECK(kw_flash_bind(flash, kw_dev_find("nor1")).slot == 0u);
    CHECK(kw_dev_get(NULL) == KW_EINVAL && kw_dev_get(&copy_dev) == KW_EINVAL);
    kw_dev_put(NULL);
    kw_dev_put(&copy_dev);

    buf[0] = 0x5a;
    CHECK(kw_flash_read(kw_flash_bind(flash, &kw_dev_nor1), 0, buf, 1) == KW_EINVAL);
    CHECK(kw_block_read(&kw_dev_nor0, 0, buf, 1) == KW_EINVAL);
    CHECK(kw_spi_lock(&kw_dev_nor0) == KW_EINVAL);
    kw_spi_unlock(&kw_dev_nor0);
    CHECK(kw_spi_transfer(&copy_dev, &cfg, &tx, 1u) == KW_EINVAL);
    CHECK(kw_spi_transfer_held(&kw_dev_nor0, &cfg, &tx, 1u) == KW_EINVAL);
    CHECK(kw_spi_mem(&copy_dev, &cfg, &op) == KW_EINVAL);
    CHECK(kw_spi_mem_held(NULL, &cfg, &op) == KW_EINVAL);
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        CHECK(raw(bad[i], 0, buf, 1) == KW_EINVAL);
        CHECK(kw_flash_write(bad[i], 0, buf, 1) == KW_EINVAL);
        CHECK(kw_flash_erase(bad[i], 0, 0x1000) == KW_EINVAL);
        CHECK(kw_flash_geometry(bad[i], &g) == KW_EINVAL);
    }
    for (i = 0; i <= UINT8_MAX; i++) {
        kw_flash_t forged = { (uint8_t)i };
        kw_block_t block = { (uint8_t)i };

        if (i != disk.slot && i != first.slot && i != second.slot) {
            CHECK(kw_block_unwrap(block) == NULL);
            CHECK(kw_block_read(block, 0, buf, 1) == KW_EINVAL);
        }
        if (i == KW_HANDLE(NOR0).slot || i == KW_HANDLE(NOR1).slot)
            continue;
        CHECK(kw_dev_get(forged) == KW_EINVAL);
        CHECK(kw_dev_resolve_slot(i, KW_CLASS_FLASH) == NULL);
        CHECK(!kw_dev_is_ready(forged));
        CHECK(kw_dev_state(forged) == KW_DEV_UNBOUND && kw_dev_error(forged) == KW_EINVAL);
        CHECK(kw_flash_read(forged, 0, buf, 1) == KW_EINVAL);
        CHECK(kw_flash_write(forged, 0, buf, 1) == KW_EINVAL);
    }
    copy_part.storage = 255;
    CHECK(kw_part_read(&copy_part, 0, buf, 1) == KW_EINVAL);
    CHECK(kw_part_read(NULL, 0, buf, 1) == KW_EINVAL);
    CHECK(kw_blockdev_from_partition(&copy_part, &pb, 0) == KW_EINVAL);
    CHECK(kw_blockdev_from_partition(NULL, &pb, 0) == KW_EINVAL);
    CHECK(kw_part_write(NULL, 0, buf, 1) == KW_EINVAL);
    CHECK(kw_part_erase(NULL, 0, 1) == KW_EINVAL);
    CHECK(kw_part_sync(&copy_part) == KW_EINVAL && kw_part_geometry(&copy_part, &g) == KW_EINVAL);
    CHECK(buf[0] == 0x5a);
}

static void test_find(void)
{
    CHECK(kw_part_find(3) == b && kw_part_find(1) == a && kw_part_find(7) == ram);
    CHECK(kw_part_find(9) == NULL && kw_part_find(0) == NULL && kw_part_find(0xFFFFFFFFu) == NULL && kw_part_find(259) == NULL);
}

/* The partitions that do not fit are bad, and nothing else is the worse for it.
 * 범위에 맞지 않는 파티션만 잘못된 것으로 처리하고 나머지는 영향을 받지 않는다. */
static void test_attach(void)
{
    static const uint32_t bad[] = { KW_PART_ODD, KW_PART_BIG, KW_PART_OFF, KW_PART_PART };
    uint32_t i, cycles;

    CHECK(kw_storage_attach() == KW_EINVAL);
    cycles = hw1.cycles;
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        const struct kw_partition *p = &kw_partitions[bad[i]];

        CHECK(kw_part_read(p, 0, buf, 1) == KW_EINVAL && kw_part_write(p, 0, buf, 1) == KW_EINVAL && kw_part_erase(p, 0, 0x1000) == KW_EINVAL);
        CHECK(kw_part_sync(p) == KW_EINVAL && kw_part_geometry(p, &g) == KW_EINVAL);
    }
    CHECK(hw1.cycles == cycles);
    CHECK(kw_part_geometry(&kw_partitions[KW_PART_CUT], &g) == KW_OK && kw_part_read(&kw_partitions[KW_PART_CUT], 0x7FFF, buf, 1) == KW_OK);
    /* the device itself, where a bad partition begins, and its last byte
     * 장치 자체와 잘못된 파티션의 시작점, 마지막 바이트 */
    CHECK(kw_flash_write(&kw_dev_nor1, 0x30000, "x", 1) == KW_OK && kw_flash_erase(&kw_dev_nor1, 0x3F000, 0x1000) == KW_OK);
    CHECK(kw_flash_write(&kw_dev_nor1, 0x3FFFF, "y", 1) == KW_OK && array1[0x30000] == 'x' && array1[0x3FFFF] == 'y');
    CHECK(kw_flash_erase(&kw_dev_nor1, 0x30000, 0x10000) == KW_OK);
    /* "b" is a boot slot by its number. The tests behind this one use it as any other partition.
     * "b"는 번호상 부트 slot이다. 이후 테스트에서는 일반 파티션처럼 쓴다. */
    CHECK(kw_part_write(b, 0, buf, 1) == KW_EPERM && kw_part_erase(b, 0, 0x1000) == KW_EPERM);
    CHECK(kw_guard_open(KW_GUARD_ID_B, KW_GUARD_KEY(KW_GUARD_ID_B)) == KW_OK);
}

static void test_window(void)
{
    static const uint32_t bad[][2] = { { 0x20000, 1 }, { 0x1FFFF, 2 }, { 0x20001, 0 }, { 0xFFFFFFF0u, 0x20 }, { 1, 0xFFFFFFFFu } };
    uint32_t i, cycles;

    for (i = 0; i < 16; i++)
        array0[65536 + i] = (uint8_t)(0xC0 + i);
    CHECK(kw_part_read(b, 0, buf, 16) == KW_OK && memcmp(buf, array0 + 65536, 16) == 0);
    array0[0x2FFFF] = 0x77;
    CHECK(kw_part_read(b, 0x1FFFF, buf, 1) == KW_OK && buf[0] == 0x77);
    cycles = hw0.cycles;
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(kw_part_read(b, bad[i][0], buf, bad[i][1]) == KW_EINVAL && kw_part_write(b, bad[i][0], buf, bad[i][1]) == KW_EINVAL);
        CHECK(kw_part_erase(b, bad[i][0], bad[i][1]) == KW_EINVAL);
    }
    CHECK(kw_part_write(a, 0, buf, 1) == KW_EPERM && kw_part_erase(a, 0, 4096) == KW_EPERM);
    CHECK(kw_part_write(ram_head, 0, buf, 1) == KW_EPERM && kw_part_erase(ram_head, 0, 1) == KW_EPERM);
    CHECK(hw0.cycles == cycles);                            /* none of them has reached the chip / 칩까지 전달된 것은 없다 */
    CHECK(kw_part_read(a, 0, buf, 1) == KW_OK && kw_part_sync(a) == KW_OK && kw_part_sync(b) == KW_OK);
}

static void test_flash(void)
{
    memset(array0, 0, 0x60000);
    CHECK(kw_part_erase(b, 0x1F000, 0x1000) == KW_OK);
    CHECK(count_of(array0, 0x60000, 0xFF) == 4096 && count_of(array0 + 192512, 4096, 0xFF) == 4096);
    memset(buf, 0x3C, 300);
    CHECK(kw_part_write(b, 0x1F0FF, buf, 300) == KW_OK);    /* bytes, over page borders / 페이지 경계를 넘는 바이트 */
    CHECK(array0[192512 + 0xFE] == 0xFF && count_of(array0 + 192512 + 0xFF, 300, 0x3C) == 300 && array0[192512 + 0xFF + 300] == 0xFF);
    memset(buf, 0xC5, 1);
    CHECK(kw_part_write(b, 0x1F0FF, buf, 1) == KW_OK && array0[192512 + 0xFF] == (0x3C & 0xC5));       /* old AND new
         * 기존 값과 새 값의 AND */
    CHECK(kw_part_erase(b, 0x1F800, 0x800) == KW_EINVAL && kw_part_erase(b, 0x1F000, 0x800) == KW_EINVAL);
    CHECK(kw_part_write(b, 0, buf, 0) == KW_EINVAL);        /* the answer of the class / 클래스의 응답 */
}

static void test_geometry(void)
{
    CHECK(kw_part_geometry(a, &g) == KW_OK && g.unit == 1 && g.count == 65536 && g.erase_units == 4096 &&
          g.flags == (KW_STORAGE_F_AND_WRITE | KW_STORAGE_F_READ_ONLY));
    CHECK(kw_part_geometry(b, &g) == KW_OK && g.count == 0x20000 && g.flags == KW_STORAGE_F_AND_WRITE);
    CHECK(kw_part_geometry(ram, &g) == KW_OK && g.unit == 512 && g.count == 32 && g.erase_units == 0 && g.flags == 0);
    CHECK(kw_part_geometry(ram_head, &g) == KW_OK && g.count == 8 && g.flags == KW_STORAGE_F_READ_ONLY);
}

static void test_blockdev(void)
{
    CHECK(kw_blockdev_from_partition(b, &pb, 0) == KW_OK && pb.bd.read_size == 1 && pb.bd.prog_size == 1);
    CHECK(pb.bd.block_size == 4096 && pb.bd.block_count == 32);
    memset(array0, 0, 0x60000);
    CHECK(pb.bd.erase(pb.bd.ctx, 31) == 0);
    CHECK(count_of(array0, 0x60000, 0xFF) == 4096 && count_of(array0 + 192512, 4096, 0xFF) == 4096);
    memset(buf, 0x18, 700);
    CHECK(pb.bd.prog(pb.bd.ctx, 31, 100, buf, 700) == 0 && count_of(array0 + 192512 + 100, 700, 0x18) == 700);
    CHECK(pb.bd.read(pb.bd.ctx, 31, 99, back, 702) == 0 && back[0] == 0xFF && back[1] == 0x18 && back[700] == 0x18 && back[701] == 0xFF);
    CHECK(pb.bd.sync(pb.bd.ctx) == 0 && pb.bd.erase(pb.bd.ctx, 32) == KW_EINVAL);

    CHECK(kw_blockdev_from_partition(b, &pb, 8192) == KW_OK && pb.bd.block_size == 8192 && pb.bd.block_count == 16);
    CHECK(kw_blockdev_from_partition(b, &pb, 0x20000) == KW_OK && pb.bd.block_count == 1);
    CHECK(kw_blockdev_from_partition(b, &pb, 0x21000) == KW_EINVAL);                   /* not one block fits
         * 한 블록도 들어가지 않는다 */
    CHECK(kw_blockdev_from_partition(b, &pb, 6000) == KW_EINVAL && kw_blockdev_from_partition(b, &pb, 512) == KW_EINVAL);
    CHECK(kw_blockdev_from_partition(&kw_partitions[KW_PART_ODD], &pb, 0) == KW_EINVAL);        /* starts inside an erase block
         * 지우기 블록 안에서 시작한다 */
    CHECK(kw_blockdev_from_partition(&kw_partitions[KW_PART_BIG], &pb, 0) == KW_EINVAL);        /* ends behind the chip
         * 칩 끝을 넘어 끝난다 */
    CHECK(kw_blockdev_from_partition(&kw_partitions[KW_PART_OFF], &pb, 0) == KW_EINVAL);        /* starts behind it
         * 칩 끝을 넘어 시작한다 */

    CHECK(kw_blockdev_from_partition(ram, &pb, 0) == KW_OK && pb.bd.read_size == 512 && pb.bd.prog_size == 512);
    CHECK(pb.bd.block_size == 4096 && pb.bd.block_count == 4);
    CHECK(kw_blockdev_from_partition(ram, &pb, 512) == KW_OK && pb.bd.block_count == 32);
    CHECK(kw_blockdev_from_partition(ram, &pb, 1000) == KW_EINVAL && kw_blockdev_from_partition(ram, &pb, 256) == KW_EINVAL);
}

/* A block number whose unit number goes round in 32 bits, and a piece that leaves its block or does not lie on units: refused,
 * and neither chip nor disk is touched.
 * 단위 번호가 32비트에서 오버플로하는 블록 번호와 블록을 벗어나거나 단위 경계에 맞지 않는 조각은 거부한다. 칩과 디스크는
 * 건드리지 않는다. */
static void test_blockdev_range(void)
{
    static const uint32_t parts[][2] = { { 0, 4097 }, { 4095, 2 }, { 4096, 1 }, { 4097, 0 }, { 0xFFFFFFFFu, 2 }, { 1, 0xFFFFFFFFu } };
    static const uint32_t odd[][2] = { { 100, 512 }, { 0, 100 }, { 512, 700 }, { 3584, 1024 }, { 0xFFFFFE00u, 1024 } };
    uint32_t i, cycles;

    CHECK(kw_blockdev_from_partition(b, &pb, 0) == KW_OK && pb.bd.block_size == 4096);
    memset(array0, 0x42, 0x60000);
    cycles = hw0.cycles;
    CHECK(pb.bd.erase(pb.bd.ctx, 1u << 20) == KW_EINVAL && pb.bd.erase(pb.bd.ctx, (1u << 20) + 5u) == KW_EINVAL);    /* 4 GiB
         * 크기 4 GiB */
    CHECK(pb.bd.prog(pb.bd.ctx, 1u << 20, 0, buf, 16) == KW_EINVAL && pb.bd.read(pb.bd.ctx, 1u << 20, 0, back, 16) == KW_EINVAL);
    CHECK(pb.bd.prog(pb.bd.ctx, 32, 0, buf, 16) == KW_EINVAL && pb.bd.erase(pb.bd.ctx, 0xFFFFFFFFu) == KW_EINVAL);
    for (i = 0; i < sizeof parts / sizeof parts[0]; i++) {
        CHECK(pb.bd.prog(pb.bd.ctx, 1, parts[i][0], buf, parts[i][1]) == KW_EINVAL);
        CHECK(pb.bd.read(pb.bd.ctx, 1, parts[i][0], back, parts[i][1]) == KW_EINVAL);
    }
    CHECK(hw0.cycles == cycles && count_of(array0, 0x60000, 0x42) == 0x60000);

    CHECK(kw_blockdev_from_partition(ram, &pb, 0) == KW_OK && pb.bd.block_size == 4096);
    memset(buf, 0x24, 4096);
    CHECK(kw_part_write(ram, 0, buf, 8) == KW_OK && kw_part_write(ram, 8, buf, 8) == KW_OK);
    memset(buf, 0x99, 4096);
    CHECK(pb.bd.prog(pb.bd.ctx, 1u << 29, 0, buf, 512) == KW_EINVAL && pb.bd.read(pb.bd.ctx, 1u << 29, 0, back, 512) == KW_EINVAL);
    CHECK(pb.bd.erase(pb.bd.ctx, 1u << 29) == KW_EINVAL);
    for (i = 0; i < sizeof odd / sizeof odd[0]; i++) {
        CHECK(pb.bd.prog(pb.bd.ctx, 0, odd[i][0], buf, odd[i][1]) == KW_EINVAL);
        CHECK(pb.bd.read(pb.bd.ctx, 0, odd[i][0], back, odd[i][1]) == KW_EINVAL);
    }
    CHECK(kw_part_read(ram, 0, back, 16) == KW_OK && count_of(back, 8192, 0x24) == 8192);
    CHECK(pb.bd.prog(pb.bd.ctx, 1, 3584, buf, 512) == 0 && pb.bd.read(pb.bd.ctx, 1, 3584, back, 512) == 0 && count_of(back, 512, 0x99) == 512);
    memset(back, 0, 8192);
    CHECK(kw_part_write(ram, 0, back, 16) == KW_OK);        /* as the tests behind this one expect it
                                                             * 이후 테스트가 기대하는 상태 */
}

static void test_ram_disk(void)
{
    uint32_t i;

    for (i = 0; i < 1024; i++)
        buf[i] = (uint8_t)(i * 5 + (i >> 8));
    CHECK(kw_part_write(ram, 30, buf, 2) == KW_OK && kw_part_sync(ram) == KW_OK);
    CHECK(kw_part_erase(ram, 0, 32) == KW_OK);              /* nothing to do, and nothing done
                                                             * 할 일이 없어 아무것도 하지 않았다 */
    CHECK(kw_part_read(ram, 30, back, 2) == KW_OK && memcmp(back, buf, 1024) == 0);
    CHECK(kw_part_write(ram, 0, buf, 1) == KW_OK && kw_part_read(ram_head, 0, back, 8) == KW_OK && count_of(back, 4096, 0) == 4096);
    CHECK(kw_part_read(ram, 31, buf, 2) == KW_EINVAL && kw_part_write(ram, 32, buf, 1) == KW_EINVAL);
}

/* ---- file systems ----------------------------------------------------------------------------------------------
 * 파일 시스템 */
static void pattern(uint8_t *p, uint32_t len, uint32_t seed)
{
    uint32_t i;

    for (i = 0; i < len; i++)
        p[i] = (uint8_t)(i * 13u + (i >> 7) + seed * 31u);
}
/* Mounts (formats first what holds no file system), writes, mounts again and reads. n: bytes of the larger file.
 * 마운트하고(파일 시스템이 없으면 먼저 포맷한다) 쓴 뒤 다시 마운트해 읽는다. n은 더 큰 파일의 바이트 수다. */
static int round_trip(kw_fs_t *f, struct kw_part_blockdev *d, uint8_t *tx, uint8_t *rx, uint32_t n, uint32_t seed)
{
    int ok = kw_fs_mount(f, &d->bd) == KW_OK || (kw_fs_format(f, &d->bd) == KW_OK && kw_fs_mount(f, &d->bd) == KW_OK);

    pattern(tx, n, seed);
    ok = ok && (kw_fs_mkdir(f, "/d") | KW_EEXIST) == KW_EEXIST;         /* there from an earlier trip / 앞선 실행에서 남아 있다 */
    ok = ok && kw_fs_write_file(f, "/d/big", tx, n) == KW_OK && kw_fs_write_file(f, "/s", "small", 5) == KW_OK;
    ok = ok && kw_fs_unmount(f) == KW_OK && kw_fs_mount(f, &d->bd) == KW_OK;
    memset(rx, 0, n);
    ok = ok && kw_fs_read_file(f, "/d/big", rx, n) == (int)n && memcmp(rx, tx, n) == 0;
    ok = ok && kw_fs_read_file(f, "/s", rx, 8) == 5 && memcmp(rx, "small", 5) == 0;
    return ok && kw_fs_unmount(f) == KW_OK;
}

static void test_fs_on_flash(void)
{
    uint32_t i, beside = 0;

    memset(array0, 0xA7, 0x60000);
    CHECK(kw_blockdev_from_partition(b, &pb, 0) == KW_OK && round_trip(&fs, &pb, buf, back, 8000, 1));
    for (i = 0; i < 0x60000; i++)
        beside += (i < 0x10000 || i >= 0x30000) && array0[i] != 0xA7;
    CHECK(beside == 0);                                     /* the file system stayed in its window
                                                             * 파일 시스템이 지정 범위를 벗어나지 않았다 */
    CHECK(kw_blockdev_from_partition(b, &pb, 8192) == KW_OK && round_trip(&fs, &pb, buf, back, 8000, 2));
    CHECK(kw_blockdev_from_partition(a, &pb, 0) == KW_OK && kw_fs_mount(&fs, &pb.bd) != KW_OK && kw_fs_format(&fs, &pb.bd) != KW_OK &&
          count_of(array0, 0x10000, 0xA7) == 0x10000);
}

static void test_fs_on_ram_disk(void)
{
#if KW_CFG_FS_CACHE >= 512
    CHECK(kw_blockdev_from_partition(ram, &pb, 0) == KW_OK && kw_fs_format(&fs, &pb.bd) == KW_OK && kw_fs_mount(&fs, &pb.bd) == KW_OK);    /* the smallest one: 4 blocks
         * 가장 작은 것은 4블록이다 */
    CHECK(kw_fs_write_file(&fs, "/s", "small", 5) == KW_OK && kw_fs_unmount(&fs) == KW_OK);
    CHECK(kw_fs_mount(&fs, &pb.bd) == KW_OK && kw_fs_read_file(&fs, "/s", back, 8) == 5 && memcmp(back, "small", 5) == 0);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
    CHECK(kw_blockdev_from_partition(ram, &pb, 512) == KW_OK && round_trip(&fs, &pb, buf, back, 5000, 4));
    CHECK(kw_part_read(ram_head, 0, back, 8) == KW_OK && count_of(back, 4096, 0) == 4096);
#else
    CHECK(kw_blockdev_from_partition(ram, &pb, 0) == KW_OK && kw_fs_mount(&fs, &pb.bd) == KW_EINVAL && kw_fs_format(&fs, &pb.bd) == KW_EINVAL);     /* the cache is too small
         * 캐시가 너무 작다 */
#endif
}

static int trips[2];
static void trip(void *arg)
{
    static uint8_t tx[2][6000], rx[2][6000];
    uint32_t me = (uint32_t)(uintptr_t)arg, k;

    for (k = 0; k < 4; k++)
        trips[me] += round_trip(me ? &fs2 : &fs, me ? &pb2 : &pb, tx[me], rx[me], 6000, 10 + k * 2 + me);
    kw_sem_give(&done);
}
static void test_two_file_systems(void)
{
    memset(array0, 0xFF, 0x60000);
    CHECK(kw_blockdev_from_partition(b, &pb, 0) == KW_OK && kw_blockdev_from_partition(c, &pb2, 0) == KW_OK);
    CHECK(kw_fs_format(&fs, &pb.bd) == KW_OK && kw_fs_format(&fs2, &pb2.bd) == KW_OK);
    spawn("fs-b", trip, (void *)0, 10, KW_AFFINITY_ANY);
    spawn("fs-c", trip, (void *)1, 10, KW_AFFINITY_ANY);
    wait_done(2);
    CHECK(trips[0] == 4 && trips[1] == 4);
}

/* ---- power cut -------------------------------------------------------------------------------------------------
 * 전원 차단 */
#define CUT_LEN 900u
static uint8_t old_text[CUT_LEN], new_text[CUT_LEN];

/* Power is back: the chip starts anew (what it was writing when the power went is garbage), and so does its driver.
 * 전원이 돌아오면 칩과 드라이버가 다시 시작한다. 전원이 끊길 때 칩이 쓰던 내용은 무효다. */
static int start_again(void)
{
    nor_chip_power_cycle(&hw1);
    return kw_pm_suspend() == KW_OK && kw_pm_resume() == 0;
}
static int holds(const uint8_t *text)
{
    memset(back, 0, sizeof back);
    return kw_fs_read_file(&fs, "/cfg", back, sizeof back) == (int)CUT_LEN && memcmp(back, text, CUT_LEN) == 0;
}

/* The file is replaced, and the power fails: at the n-th clock on the bus (work = 0), or while the chip works on the n-th program
 * or erase, which then leaves garbage of kind `seed`. The file has the old or the new contents afterwards, and the new ones if
 * the write had returned KW_OK. Returns 0 if not.
 * 파일을 교체하면서 버스의 n번째 클록(work = 0) 또는 칩이 n번째 프로그램이나 지우기 작업을 수행할 때 전원을 끊는다. 후자에서는
 * `seed`가 정한 형태의 손상된 데이터가 남는다. 이후 파일에는 이전 내용이나 새 내용이 있어야 하며 쓰기가 KW_OK를 반환했다면 새
 * 내용이어야 한다. 그렇지 않으면 0을 반환한다. */
static uint32_t runs, kept, replaced;
static int cut_at(uint32_t n, int work, uint32_t seed)
{
    int r;

    memcpy(array1, copy, sizeof copy);
    if (kw_fs_mount(&fs, &pb.bd) != KW_OK || !holds(old_text))
        return 0;
    if (work)
        hw1.cut_work = n;
    else
        hw1.cut = n;
    hw1.seed = seed;
    r = kw_fs_write_file(&fs, "/cfg", new_text, CUT_LEN);
    runs += hw1.dead;
    if (!start_again() || kw_fs_mount(&fs, &pb.bd) != KW_OK)        /* takes the place of the mount that broke off
         * 도중에 중단된 마운트를 대신한다 */
        return 0;
    if (holds(new_text))
        replaced++;
    else if (r != KW_OK && holds(old_text))
        kept++;
    else
        return 0;
    return kw_fs_write_file(&fs, "/cfg", old_text, CUT_LEN) == KW_OK && holds(old_text);        /* and it can be written again
         * 다시 쓸 수도 있다 */
}

static void test_power_cut(void)
{
    const uint32_t far = 0x40000000u;
    uint32_t total, works, n, k, step, bad = 0, torn;

    pattern(old_text, CUT_LEN, 70);
    pattern(new_text, CUT_LEN, 71);
    CHECK(kw_blockdev_from_partition(&kw_partitions[KW_PART_CUT], &pb, 0) == KW_OK && pb.bd.block_count == 8);
    CHECK(kw_fs_format(&fs, &pb.bd) == KW_OK && kw_fs_mount(&fs, &pb.bd) == KW_OK && kw_fs_write_file(&fs, "/cfg", old_text, CUT_LEN) == KW_OK);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
    memcpy(copy, array1, sizeof copy);

    CHECK(kw_fs_mount(&fs, &pb.bd) == KW_OK);
    hw1.cut = hw1.cut_work = far;
    CHECK(kw_fs_write_file(&fs, "/cfg", new_text, CUT_LEN) == KW_OK);
    total = far - hw1.cut;
    works = far - hw1.cut_work;
    hw1.cut = hw1.cut_work = 0;
    CHECK(holds(new_text) && total > 8u * CUT_LEN);
    CHECK(works >= 5u);

    step = total / 250u + 1u;
    for (n = 1; n <= total; n += step)
        bad += !cut_at(n, 0, n);
    CHECK(bad == 0 && runs > 200 && kept > 0 && replaced > 0);

    torn = hw1.torn_array;
    runs = kept = replaced = 0;
    for (n = 1; n <= works; n++)
        for (k = 0; k < 40u; k++)
            bad += !cut_at(n, 1, 1000u * n + k);
    CHECK(bad == 0 && runs == 40u * works && hw1.torn_array - torn == runs && kept > 0);
    CHECK(count_of(array1 + 0x8000, 0x38000, 0xFF) == 0x38000);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
}

static void test_clean(void)
{
    CHECK(kw_storage_sync_all() == KW_OK);
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u && hw0.violations == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_not_ready)
    KW_TEST(test_read_example)
    KW_TEST(test_device_types)
    KW_TEST(test_find)
    KW_TEST(test_attach)
    KW_TEST(test_window)
    KW_TEST(test_flash)
    KW_TEST(test_geometry)
    KW_TEST(test_blockdev)
    KW_TEST(test_blockdev_range)
    KW_TEST(test_ram_disk)
    KW_TEST(test_fs_on_flash)
    KW_TEST(test_fs_on_ram_disk)
    KW_TEST(test_two_file_systems)
    KW_TEST(test_power_cut)
    KW_TEST(test_clean)
KW_TESTS_END

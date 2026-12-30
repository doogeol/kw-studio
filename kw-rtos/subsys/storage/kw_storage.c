/* kw-rtos partition layer.
 *
 * Every call finds the class of the device in kw_storage_class[] and calls the function of that class: one branch, no table of
 * its own. A branch exists only for a class that the image has, so an image without an eMMC refers to none of its functions.
 * There is no lock here: the classes have theirs. The only state is what is known of each partition: whether it lies inside its
 * device. The devicetree need not know the size of a chip, so a request goes on only behind that question.
 * kw-rtos 파티션 계층이다. 호출할 때마다 kw_storage_class[]에서 장치 클래스를 찾아 해당 클래스의 함수를 호출한다. 분기 하나만
 * 사용하며 별도의 테이블은 없다. 이미지에 포함된 클래스의 분기만 있으므로 eMMC가 없는 이미지는 관련 함수를 참조하지 않는다.
 * 잠금은 각 클래스에 있어 여기에는 없다. 보관하는 상태는 각 파티션이 장치 범위 안에 있는지뿐이다. devicetree가 칩 크기를 모를
 * 수 있으므로 이를 확인한 뒤에만 요청을 진행한다. */
#include <kw/guard.h>
#include <kw/kw_atomic.h>
#include <kw/storage.h>

#if KW_CFG_DRIVER_MODEL
#include <devicetree_generated.h>
#include <kw/kw_export.h>
#if KW_DT_CLASS_FLASH > 0
#include <kw/drivers/flash.h>
#endif
#if KW_DT_CLASS_BLOCK > 0
#include <kw/drivers/block.h>
#endif
#if KW_DT_CLASS_MMC > 0
#include <kw/emmc.h>
#endif

#if KW_DT_NUM_PARTITIONS > 0
const struct kw_partition *kw_part_find(uint32_t index)
{
    uint32_t i;

    for (i = 0; i < KW_DT_NUM_PARTITIONS; i++) {
        if (kw_partitions[i].index == index)
            return &kw_partitions[i];
    }
    return NULL;
}

/* Of the whole device, or of the area of the eMMC that holds the partition: count 0 if it does not have that area.
 * 장치 전체 또는 파티션이 속한 eMMC 영역 기준이다. 해당 영역이 없으면 count는 0이다. */
static int device_geometry(const struct kw_partition *p, struct kw_storage_geometry *g)
{
    const struct kw_device *dev = kw_storage[p->storage];

    switch (kw_storage_class[p->storage]) {
#if KW_DT_CLASS_FLASH > 0
    case KW_CLASS_FLASH: return kw_flash_geometry(dev, g);
#endif
#if KW_DT_CLASS_BLOCK > 0
    case KW_CLASS_BLOCK: return kw_block_geometry(dev, g);
#endif
#if KW_DT_CLASS_MMC > 0
    case KW_CLASS_MMC: {
        struct kw_emmc_info info;
        int r = kw_emmc_get_info(dev, &info);

        if (r != KW_OK)
            return r;
        g->unit = 512u;
        g->count = p->hw_part == KW_EMMC_AREA_USER ? info.sec_count : p->hw_part <= KW_EMMC_AREA_BOOT2 ? info.boot_blocks : 0u;
        g->erase_units = 0u;
        g->flags = 0u;
        return KW_OK;
    }
#endif
    default:             return KW_ENOTSUP;
    }
}

/* ---- which partitions lie inside their device ----
 * 장치 범위 안에 있는 파티션 확인 */
#define PART_WORDS ((KW_DT_NUM_PARTITIONS + 31) / 32)
static kw_atomic_t part_good[PART_WORDS];           /* a bit each. 0: bad, or nobody has asked yet: the next call asks the device
                                                     * 각각 한 비트다. 0이면 잘못됐거나 아직 확인하지 않은 상태로 다음 호출에서
                                                     * 장치에 묻는다. */

/* Asks the device. KW_EINVAL: the partition is bad.
 * 장치에 확인한다. KW_EINVAL이면 유효하지 않은 파티션이다. */
static __attribute__((noinline)) int attach(uint32_t i)
{
    const struct kw_partition *p = &kw_partitions[i];
    struct kw_storage_geometry g;
    int r = device_geometry(p, &g);

    if (r == KW_OK && !KW_GUARD_CHECK(PART_L1, g.count != 0u && kw_span_ok(p->start, p->count, g.count) &&
                                               (g.erase_units == 0u || (p->start % g.erase_units == 0u && p->count % g.erase_units == 0u))))
        r = KW_EINVAL;
    if (r == KW_OK)
        kw_atomic_set_bit(part_good, i);
    else
        kw_atomic_clear_bit(part_good, i);
    return r;
}

int kw_storage_attach(void)
{
    uint32_t i;
    int first = KW_OK, r;

    for (i = 0; i < KW_DT_NUM_PARTITIONS; i++) {
        r = attach(i);
        if (first == KW_OK)
            first = r;
    }
    return first;
}

/* Check the address before any p-> access. Subtracting pointers into unrelated objects is undefined.
 * p의 필드를 읽기 전에 주소부터 검사한다. 서로 다른 객체의 포인터를 빼는 연산은 정의되지 않는다. */
static uint32_t partition_index(const struct kw_partition *p)
{
    uintptr_t offset = (uintptr_t)p - (uintptr_t)kw_partitions;

    if (offset >= sizeof(kw_partitions) || offset % sizeof(*p) != 0u)
        return KW_DT_NUM_PARTITIONS;
    return (uint32_t)(offset / sizeof(*p));
}

/* KW_OK: p is a partition of this image, and it lies inside its device.
 * KW_OK이면 p는 이 이미지의 파티션이며 장치 범위 안에 있다. */
static int attached(const struct kw_partition *p, int writing)
{
    uint32_t i = partition_index(p);

    if (i >= KW_DT_NUM_PARTITIONS)
        return KW_EINVAL;
    if (writing && (p->flags & KW_PART_RO))
        return KW_EPERM;
    return kw_atomic_test_bit(part_good, i) ? KW_OK : attach(i);
}

/* *unit, a unit of the partition, becomes one of the device. Behind the sum it is judged once more, by another rule: how far it is
 * to the end of the partition, which attached() has compared with the size of the device.
 * 파티션 단위 번호 *unit을 장치 단위 번호로 바꾼다. 더한 뒤에는 파티션 끝까지 남은 거리라는 별도 기준으로 다시 확인한다.
 * attached()에서 파티션 끝을 장치 크기와 이미 대조했다. */
static int part_issue(const struct kw_partition *p, uint32_t *unit, uint32_t count)
{
    uint32_t end = p->start + p->count, at = p->start + *unit;

    *unit = at;
    if (!KW_GUARD_CHECK(PART_L4, at >= p->start && at <= end && end - at >= count))
        return kw_guard_trip(KW_GUARD_SITE_PART, at, count);
    return KW_OK;
}

/* The window. KW_OK: *unit is a unit of the device now.
 * 접근 구간이다. KW_OK이면 *unit은 이제 장치 기준 단위 번호다. */
static int inside(const struct kw_partition *p, uint32_t *unit, uint32_t count, int writing)
{
    int r = attached(p, writing);

    if (r != KW_OK)
        return r;
    return KW_GUARD_CHECK(PART_L3, kw_span_ok(*unit, count, p->count)) ? part_issue(p, unit, count) : KW_EINVAL;
}

int kw_part_read(const struct kw_partition *p, uint32_t unit, void *buf, uint32_t count)
{
    int r = inside(p, &unit, count, 0);

    if (r != KW_OK)
        return r;
    const struct kw_device *dev = kw_storage[p->storage];
    switch (kw_storage_class[p->storage]) {
#if KW_DT_CLASS_FLASH > 0
    case KW_CLASS_FLASH: return kw_flash_read(dev, unit, buf, count);
#endif
#if KW_DT_CLASS_BLOCK > 0
    case KW_CLASS_BLOCK: return kw_block_read(dev, unit, buf, count);
#endif
#if KW_DT_CLASS_MMC > 0
    case KW_CLASS_MMC:   return kw_emmc_read(dev, p->hw_part, unit, buf, count);
#endif
    default:             return KW_ENOTSUP;
    }
}

int kw_part_write(const struct kw_partition *p, uint32_t unit, const void *buf, uint32_t count)
{
    int r = inside(p, &unit, count, 1);

    if (r != KW_OK)
        return r;
    const struct kw_device *dev = kw_storage[p->storage];
    switch (kw_storage_class[p->storage]) {
#if KW_DT_CLASS_FLASH > 0
    case KW_CLASS_FLASH: return kw_flash_write(dev, unit, buf, count);
#endif
#if KW_DT_CLASS_BLOCK > 0
    case KW_CLASS_BLOCK: return kw_block_write(dev, unit, buf, count);
#endif
#if KW_DT_CLASS_MMC > 0
    case KW_CLASS_MMC:   return kw_emmc_write(dev, p->hw_part, unit, buf, count);   /* one block: a reliable write, see there
         * 한 블록은 신뢰성 쓰기를 사용한다. 해당 함수를 참고한다. */
#endif
    default:             return KW_ENOTSUP;
    }
}

int kw_part_erase(const struct kw_partition *p, uint32_t unit, uint32_t count)
{
    int r = inside(p, &unit, count, 1);

    if (r != KW_OK)
        return r;
    switch (kw_storage_class[p->storage]) {
#if KW_DT_CLASS_FLASH > 0
    case KW_CLASS_FLASH: return kw_flash_erase(kw_storage[p->storage], unit, count);
#endif
#if KW_DT_CLASS_BLOCK > 0
    case KW_CLASS_BLOCK: return KW_OK;
#endif
#if KW_DT_CLASS_MMC > 0
    case KW_CLASS_MMC:   return KW_OK;
#endif
    default:             return KW_ENOTSUP;
    }
}

int kw_part_sync(const struct kw_partition *p)
{
    int r = attached(p, 0);

    if (r != KW_OK)
        return r;
    switch (kw_storage_class[p->storage]) {
#if KW_DT_CLASS_FLASH > 0
    case KW_CLASS_FLASH: return KW_OK;              /* a write returns when the chip is ready / 칩이 준비되면 쓰기가 반환한다 */
#endif
#if KW_DT_CLASS_BLOCK > 0
    case KW_CLASS_BLOCK: return kw_block_sync(kw_storage[p->storage]);
#endif
#if KW_DT_CLASS_MMC > 0
    case KW_CLASS_MMC:   return kw_emmc_sync(kw_storage[p->storage]);
#endif
    default:             return KW_ENOTSUP;
    }
}

int kw_part_geometry(const struct kw_partition *p, struct kw_storage_geometry *g)
{
    int r = attached(p, 0);

    if (r == KW_OK)
        r = device_geometry(p, g);
    if (r == KW_OK) {
        g->count = p->count;
        if (p->flags & KW_PART_RO)
            g->flags |= KW_STORAGE_F_READ_ONLY;
    }
    return r;
}

/* ---- a partition as a block device: offsets and sizes are multiples of read_size, which is one unit ----
 * 파티션을 블록 장치로 사용한다. 오프셋과 크기는 한 단위인 read_size의 배수다. */
/* Where a piece begins in the partition, and how long it is, in units: the units of the piece lie inside the units of its block, no
 * byte was lost in the divisions, and the two sizes of a block, in units and in bytes, are still the same one: with another number of
 * units it would be another block of the partition.
 * 파티션 안에서 조각의 시작 위치와 길이를 단위 수로 구한다. 조각의 단위가 해당 블록 안에 있고 나눗셈에서 바이트가 유실되지
 * 않았으며 단위 수와 바이트 수로 나타낸 블록 크기가 여전히 일치해야 한다. 단위 수가 달라지면 파티션의 다른 블록이 되기
 * 때문이다. */
static int pb_issue(const struct kw_part_blockdev *pb, uint32_t block, uint32_t off, uint32_t size, uint32_t *unit, uint32_t *count)
{
    uint32_t bytes = pb->bd.read_size, first = off / bytes, n = size / bytes, whole;

    if (!KW_GUARD_CHECK(PB_L4, kw_span_mul(pb->block_units, bytes, &whole) && whole == pb->bd.block_size && kw_span_mul(block, pb->block_units, unit) &&
                               kw_span_ok(first, n, pb->block_units) && first * bytes == off && n * bytes == size))
        return kw_guard_trip(KW_GUARD_SITE_PART, block, n);
    *unit += first;
    *count = n;
    return KW_OK;
}

/* The bytes of the piece lie inside their block. The number of the first unit could go round in 32 bits and pass the test of the
 * partition as another block.
 * 조각의 바이트는 해당 블록 안에 있다. 첫 단위 번호가 32비트에서 넘치면 다른 블록으로 파티션 검사를 통과할 수 있다. */
static int pb_piece(const struct kw_part_blockdev *pb, uint32_t block, uint32_t off, uint32_t size, uint32_t *unit, uint32_t *count)
{
    uint32_t bytes = pb->bd.read_size;

    return KW_GUARD_CHECK(PB_L3, block < pb->bd.block_count && kw_span_ok(off, size, pb->bd.block_size) && off % bytes == 0u &&
                                 size % bytes == 0u) ? pb_issue(pb, block, off, size, unit, count) : KW_EINVAL;
}

static int pb_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    const struct kw_part_blockdev *pb = ctx;
    uint32_t unit, count;
    int r = pb_piece(pb, block, off, size, &unit, &count);

    return r == KW_OK ? kw_part_read(pb->part, unit, buf, count) : r;
}

static int pb_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    const struct kw_part_blockdev *pb = ctx;
    uint32_t unit, count;
    int r = pb_piece(pb, block, off, size, &unit, &count);

    return r == KW_OK ? kw_part_write(pb->part, unit, buf, count) : r;
}

static int pb_erase(void *ctx, uint32_t block)
{
    const struct kw_part_blockdev *pb = ctx;
    uint32_t unit, count;
    int r = pb_piece(pb, block, 0u, pb->bd.block_size, &unit, &count);

    return r == KW_OK ? kw_part_erase(pb->part, unit, count) : r;
}

static int pb_sync(void *ctx)
{
    const struct kw_part_blockdev *pb = ctx;

    return kw_part_sync(pb->part);
}

int kw_blockdev_from_partition(const struct kw_partition *p, struct kw_part_blockdev *pb, uint32_t block_bytes)
{
    struct kw_storage_geometry g;
    uint32_t units, erase;

    if (partition_index(p) == KW_DT_NUM_PARTITIONS || pb == NULL)
        return KW_EINVAL;
    int r = device_geometry(p, &g);

    if (r != KW_OK)
        return r;
    if (!kw_span_ok(p->start, p->count, g.count))
        return KW_EINVAL;
    erase = g.erase_units != 0u ? g.erase_units : 1u;
    if (block_bytes == 0u)
        block_bytes = g.erase_units != 0u ? g.erase_units * g.unit : 4096u;
    units = block_bytes / g.unit;
    if (block_bytes % g.unit != 0u || units % erase != 0u || p->start % erase != 0u || p->count < units)
        return KW_EINVAL;
    pb->part = p;
    pb->block_units = units;
    pb->bd = (kw_blockdev_t){
        .read = pb_read, .prog = pb_prog, .erase = pb_erase, .sync = pb_sync, .ctx = pb,
        .read_size = g.unit, .prog_size = g.unit, .block_size = block_bytes, .block_count = p->count / units,
    };
    return KW_OK;
}

#else   /* No partitions, so nobody can have one to pass. The functions exist because their export lines name them.
         * 파티션이 없어 호출자가 넘길 수도 없다. 내보내기 행에서 이름을 참조하므로 함수는 존재한다. */
const struct kw_partition *kw_part_find(uint32_t index) { (void)index; return NULL; }
int kw_storage_attach(void) { return KW_OK; }
int kw_part_read(const struct kw_partition *p, uint32_t unit, void *buf, uint32_t count)
{
    (void)p; (void)unit; (void)buf; (void)count;
    return KW_EINVAL;
}
int kw_part_write(const struct kw_partition *p, uint32_t unit, const void *buf, uint32_t count)
{
    (void)p; (void)unit; (void)buf; (void)count;
    return KW_EINVAL;
}
int kw_part_erase(const struct kw_partition *p, uint32_t unit, uint32_t count)
{
    (void)p; (void)unit; (void)count;
    return KW_EINVAL;
}
int kw_part_sync(const struct kw_partition *p) { (void)p; return KW_EINVAL; }
int kw_part_geometry(const struct kw_partition *p, struct kw_storage_geometry *g) { (void)p; (void)g; return KW_EINVAL; }
int kw_blockdev_from_partition(const struct kw_partition *p, struct kw_part_blockdev *pb, uint32_t block_bytes)
{
    (void)p; (void)pb; (void)block_bytes;
    return KW_EINVAL;
}
#endif

/* Walks the devices, not kw_storage[], which has those with partitions only.
 * kw_storage[]에는 파티션이 있는 장치만 있으므로 장치 목록을 순회한다. */
int kw_storage_sync_all(void)
{
    int first = KW_OK;
#if KW_DT_CLASS_BLOCK > 0 || KW_DT_CLASS_MMC > 0
    uint32_t i;

    for (i = 0; i < KW_DT_NUM_DEVICES; i++) {
        const struct kw_device *dev = kw_devices[i];
        int r;

        switch (kw_dev_class[i]) {
#if KW_DT_CLASS_BLOCK > 0
        case KW_CLASS_BLOCK:
            r = kw_dev_get(dev);                    /* only a ready device; a loadable driver stays during the call
                                                     * 준비된 장치만 처리하며 동적 드라이버는 호출 중에 유지한다 */
            if (r == KW_OK) {
                r = kw_block_sync(dev);
                kw_dev_put(dev);
            }
            break;
#endif
#if KW_DT_CLASS_MMC > 0
        case KW_CLASS_MMC:
            r = kw_emmc_quiesce(dev);               /* asks for the state itself / 상태를 직접 조회한다 */
            break;
#endif
        default:
            continue;
        }
        if (r != KW_OK && r != KW_ENODEV && first == KW_OK)
            first = r;
    }
#endif
    return first;
}

KW_EXPORT_HEADER(storage, "kw/storage.h");
KW_EXPORT_RULE(storage, "const " KW_EXPORT_CODES);
KW_EXPORT(storage, kw_part_find);
KW_EXPORT(storage, kw_part_read);
KW_EXPORT(storage, kw_part_write);
KW_EXPORT(storage, kw_part_erase);
KW_EXPORT(storage, kw_part_sync);
KW_EXPORT(storage, kw_part_geometry);
KW_EXPORT(storage, kw_blockdev_from_partition);
#endif /* KW_CFG_DRIVER_MODEL / KW_CFG_DRIVER_MODEL 설정 */

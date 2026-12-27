/* Driver ramdev: a RAM disk behind class "block". Its size is KW_CFG_RAMDISK_BYTES; every "kw,ramdisk" node has memory of its
 * own.
 *
 * No lock: a call copies and is done, and it changes nothing but the blocks it names. Calls on the same blocks at the same
 * time, one of them a write, leave or read a mixture; a file system above serialises its own.
 * ramdev 드라이버는 "block" 클래스의 RAM 디스크다. 크기는 KW_CFG_RAMDISK_BYTES이며 "kw,ramdisk" 노드마다 별도 메모리를 둔다.
 * 호출은 복사로 끝나고 지정한 블록만 바꾸므로 락이 없다. 같은 블록을 동시에 접근할 때 한쪽이 쓰기라면 내용이 섞이거나 섞인
 * 값을 읽을 수 있다. 상위 파일 시스템은 자체적으로 접근을 직렬화한다. */
#include <string.h>
#include <kw/drivers/block.h>
#include "block/ramdev.h"
#include <kw/guard.h>
#include <kw/dtcfg/ramdev.h>

#define BLOCKS ((uint32_t)KW_CFG_RAMDISK_BYTES / RAMDEV_BLOCK)

static int ramdev_check(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count)
{
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    return buf == NULL || !KW_GUARD_CHECK(RAMDEV_L2, kw_span_ok(block, count, BLOCKS)) ? KW_EINVAL : KW_OK;
}

/* Directly in front of the copy: the bytes, in the array itself.
 * 복사 직전에 배열 자체에서 실제 바이트를 확인한다. */
static int ramdev_issue(uint32_t block, uint32_t count, uint32_t *at, uint32_t *bytes)
{
    if (KW_GUARD_CHECK(RAMDEV_L4, kw_span_mul(block, RAMDEV_BLOCK, at) && kw_span_mul(count, RAMDEV_BLOCK, bytes) &&
                                  kw_span_ok(*at, *bytes, sizeof ((struct ramdev_data *)0)->mem)))
        return KW_OK;
    return kw_guard_trip(KW_GUARD_SITE_RAMDEV, block * RAMDEV_BLOCK, count * RAMDEV_BLOCK);
}

static int ramdev_read(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count)
{
    const struct ramdev_data *d = dev->data;
    uint32_t at, bytes;
    int r = ramdev_check(dev, block, buf, count);

    if (r == KW_OK)
        r = ramdev_issue(block, count, &at, &bytes);
    if (r == KW_OK && !KW_GUARD_CHECK(MEM_M1, kw_guard_dest(buf, bytes)))
        return KW_EINVAL;
    if (r == KW_OK)
        memcpy(buf, d->mem + at, bytes);
    return r;
}

static int ramdev_write(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count)
{
    struct ramdev_data *d = dev->data;
    uint32_t at, bytes;
    int r = KW_GUARD_CHECK(LATCH, !kw_guard_latched()) ? ramdev_check(dev, block, buf, count) : KW_EGUARD;

    if (r == KW_OK)
        r = kw_guard_write(dev, 0u, block, count);
    if (r == KW_OK)
        r = ramdev_issue(block, count, &at, &bytes);
    if (r == KW_OK)
        memcpy(d->mem + at, buf, bytes);
    return r;
}

static int ramdev_geometry(const struct kw_device *dev, struct kw_storage_geometry *g)
{
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    *g = (struct kw_storage_geometry){ .unit = RAMDEV_BLOCK, .count = BLOCKS };
    return KW_OK;
}

const struct kw_block_ops ramdev_api = {
    .read = ramdev_read, .write = ramdev_write, .geometry = ramdev_geometry,
};

static int ramdev_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_OK;
}

const struct kw_driver kw_drv_ramdev = { .probe = ramdev_probe, .api = &ramdev_api };

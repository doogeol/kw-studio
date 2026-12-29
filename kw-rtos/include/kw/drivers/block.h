/**
 * @file
 * \~english @brief Class "block" (KW_CLASS_BLOCK): a memory of equal blocks that a write replaces, without an erase before it.
 *           The RAM disk of drivers/block/ramdev.c is one. An eMMC is not: it has a class of its own (kw/emmc.h).
 *
 *           Every call below is one jump to the driver of the device, which checks the arguments and the state of the device.
 *           Block numbers and counts are in blocks of the size that kw_block_geometry() tells.
 *
 *           Context of all calls: thread, or boot (before the scheduler starts). KW_ENODEV: the device is not ready. A device
 *           that a loadable driver may serve is held with kw_dev_get() while it is used.
 * \~korean  @brief "block" 클래스(KW_CLASS_BLOCK)는 크기가 같은 블록으로 이루어져 미리 지우지 않아도 쓰기로 교체할 수 있는
 *           메모리다.
 *           drivers/block/ramdev.c의 RAM 디스크가 여기에 속한다. eMMC는 별도 클래스(kw/emmc.h)를 쓴다. 아래 함수는 호출할 때마다
 *           장치 드라이버로 한 번 분기하며 드라이버가 인자와 장치 상태를 확인한다. 블록 번호와 개수의 기준은
 *           kw_block_geometry()가 알려 주는 블록 크기다. 모두 스레드나 부팅 중(스케줄러 시작 전)에 호출한다. KW_ENODEV는 장치가
 *           준비되지 않았다는 뜻이다. 적재형 드라이버가 맡을 수 있는 장치는 사용하는 동안 kw_dev_get()으로 참조를 유지한다.
 */
#ifndef KW_DRIVERS_BLOCK_H
#define KW_DRIVERS_BLOCK_H

#include <kw/device.h>
#include <kw/linker.h>
#include <kw/drivers/storage.h>

/**
 * \~english @brief Operations of a block driver.
 *           The mandatory ones come first: "mandatory-ops": 3 in classes.json. New operations are appended; none is ever removed,
 *           moved or made to depend on an option. Contracts: the functions of the same names below. All: thread or boot.
 * \~korean  @brief 블록 드라이버의 연산.
 *           필수 연산을 앞에 둔다(classes.json의 "mandatory-ops"는 3). 새 연산은 뒤에 붙이며 기존 연산을 없애거나 옮기거나 옵션에
 *           종속시키지 않는다. 규약은 아래 같은 이름의 함수에 있다. 모두 스레드나 부팅 중에 호출한다.
 */
struct kw_block_ops {
    int (*read)(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count);
    int (*write)(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count);
    int (*geometry)(const struct kw_device *dev, struct kw_storage_geometry *g);
    int (*sync)(const struct kw_device *dev);       /**<
         * \~english @brief optional.
         *           NULL: what write() has taken is safe when it returns
         * \~korean  @brief 선택 사항.
         *           NULL이면 write()가 받은 데이터는 반환 시점에 안전하게 저장된 상태다.
         */
};

/**
 * \~english @brief Reads `count` blocks from block number `block` on into buf (any alignment).
 *           KW_OK, also for count 0; KW_EINVAL: beyond the end of the device, buf NULL, or buf inside the running firmware
 *           (kw_guard_dest()); else an error of the driver.
 * \~korean  @brief 블록 번호 `block`부터 `count`개 블록을 읽어 buf에 넣는다.
 *           정렬 제한은 없다. count가 0이어도 KW_OK다. 장치 끝을 넘거나 buf가 NULL이거나 실행 중인 펌웨어 안에
 *           있으면(kw_guard_dest()) KW_EINVAL이다. 그 밖에는 드라이버의 오류를 반환한다.
 */
KW_THIN int kw_block_read(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count);
/**
 * \~english @brief Replaces `count` blocks from block number `block` on by the bytes at buf (any alignment).
 *           Results as kw_block_read(); KW_EPERM: a read-only device, or a partition that is closed for writing (kw/guard.h);
 *           KW_EGUARD: a guard has tripped. The data are safe after kw_block_sync().
 * \~korean  @brief 블록 번호 `block`부터 `count`개 블록을 buf의 바이트로 교체한다.
 *           정렬 제한은 없다. 결과는 kw_block_read()와 같다. 읽기 전용 장치나 쓰기가 금지된 파티션(kw/guard.h)이면 KW_EPERM, 보호
 *           장치가 발동했으면 KW_EGUARD다. kw_block_sync() 뒤에 데이터 저장이 보장된다.
 */
KW_THIN int kw_block_write(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count);
/**
 * \~english @brief Tells the size: unit = bytes of a block, count = number of blocks, erase_units 0; flags KW_STORAGE_F_READ_ONLY
 *           on a device that refuses writes.
 *           KW_OK.
 * \~korean  @brief 크기를 알려 준다.
 *           unit은 블록당 바이트 수, count는 블록 수, erase_units는 0이다. 쓰기를 거부하는 장치는 flags에
 *           KW_STORAGE_F_READ_ONLY를 설정한다. KW_OK를 반환한다.
 */
KW_THIN int kw_block_geometry(const struct kw_device *dev, struct kw_storage_geometry *g);
/**
 * \~english @brief Brings on the medium what earlier writes have left in a buffer of the device.
 *           KW_OK, also for a driver that has no such buffer, whatever the state of its device; else an error of the driver.
 * \~korean  @brief 이전 쓰기가 장치 버퍼에 남긴 데이터를 매체에 반영한다.
 *           성공하면 KW_OK다. 이런 버퍼가 없는 드라이버도 장치 상태와 관계없이 KW_OK다. 그 밖에는 드라이버의 오류를 반환한다.
 */
KW_THIN int kw_block_sync(const struct kw_device *dev);

#ifndef KW_MODULE_BUILD
/**
 * \~english @brief Built-in code: one jump through the table of the device.
 * \~korean  @brief 내장 코드에서는 장치의 표를 거쳐 한 번 분기한다.
 */
KW_THIN int kw_block_read(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count)
{
    KW_DEVICE_REQUIRE(BLOCK, dev);
    return KW_API(dev, struct kw_block_ops)->read(dev, block, buf, count);
}
KW_THIN int kw_block_write(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count)
{
    KW_DEVICE_REQUIRE(BLOCK, dev);
    return KW_API(dev, struct kw_block_ops)->write(dev, block, buf, count);
}
KW_THIN int kw_block_geometry(const struct kw_device *dev, struct kw_storage_geometry *g)
{
    KW_DEVICE_REQUIRE(BLOCK, dev);
    return KW_API(dev, struct kw_block_ops)->geometry(dev, g);
}
KW_THIN int kw_block_sync(const struct kw_device *dev)
{
    KW_DEVICE_REQUIRE(BLOCK, dev);
    const struct kw_block_ops *ops = KW_API(dev, struct kw_block_ops);

    return ops->sync != NULL ? ops->sync(dev) : KW_OK;
}
#endif

#if KW_CFG_DRIVER_MODULES
/**
 * \~english @brief What a loadable block driver calls instead of kw_driver_register(): same arguments, results and context.
 * \~korean  @brief 적재형 블록 드라이버가 kw_driver_register() 대신 호출한다.
 *           인자, 결과, 호출 문맥은 같다.
 */
int kw_block_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#endif /* KW_DRIVERS_BLOCK_H / KW_DRIVERS_BLOCK_H 헤더 가드 */

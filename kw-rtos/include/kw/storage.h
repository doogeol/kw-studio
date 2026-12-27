/**
 * @file
 * \~english @brief kw-rtos partition layer: the fixed partitions of the devicetree behind one set of calls, whatever holds them:
 *           a NOR flash, an eMMC or a RAM disk.
 *           Component storage, KW_CFG_STORAGE; it needs the driver model.
 *
 *           A partition is a window onto its storage device. Unit 0 is the first unit of the window, and units are those of the
 *           device: bytes on a NOR flash, blocks of 512 bytes on an eMMC and a RAM disk; kw_part_geometry() tells. A call checks
 *           the window and the read-only mark of the partition, then it is the call of the class: kw_flash_*(), kw_block_*() or
 *           kw_emmc_*(). A partition that does not lie inside its device, as the device itself tells its size, serves nothing:
 *           the others and the device do.
 *
 *               const struct kw_partition *p = &kw_partitions[KW_PART_CONFIG];      firmware: by the label,
 *               devicetree_generated.h
 *               const struct kw_partition *p = kw_part_find(7);                     anybody: by the number, kw,index; may be NULL
 *
 *           Context of all kw_part_*() calls that take a partition: thread; on a NOR flash and a RAM disk also boot (before the
 *           scheduler starts). The driver of a device with partitions is always built in, so nobody has to hold the device.
 * \~korean  @brief kw-rtos 파티션 계층은 NOR 플래시, eMMC, RAM 디스크에 있는 devicetree의 고정 파티션을 같은 함수로 다룬다.
 *           storage 컴포넌트의 KW_CFG_STORAGE 옵션이며 드라이버 모델이 필요하다. 파티션은 저장 장치의 일부 범위다. 단위 번호 0은
 *           그 범위의 첫 단위다. 단위는 장치에 따라 NOR 플래시는 바이트, eMMC와 RAM 디스크는 512바이트 블록이다.
 *           kw_part_geometry()로 확인한다. 호출 시 파티션 범위와 읽기 전용 표시를 검사한 뒤 클래스의 kw_flash_*(), kw_block_*()
 *           또는 kw_emmc_*()를 호출한다. 장치가 보고한 크기를 벗어난 파티션은 어떤 요청도 처리하지 못하지만 다른 파티션과 장치는
 *           계속 동작한다. 펌웨어는 devicetree_generated.h의 레이블로 const struct kw_partition *p =
 *           &kw_partitions[KW_PART_CONFIG]처럼 찾는다. 누구나 kw,index 번호로 const struct kw_partition *p = kw_part_find(7)처럼
 *           찾을 수 있으며 결과가 NULL일 수 있다. 파티션을 받는 모든 kw_part_*() 함수는 스레드에서 호출한다. NOR 플래시와 RAM
 *           디스크는 스케줄러 시작 전 부팅 중에도 가능하다. 파티션이 있는 장치의 드라이버는 항상 내장되므로 장치 참조를 잡아 둘
 *           필요가 없다.
 */
#ifndef KW_STORAGE_H
#define KW_STORAGE_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/blockdev.h>
#include <kw/partition.h>
#include <kw/drivers/storage.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Returns the partition with this number, the property kw,index of the devicetree, or NULL.
 *           The number is the one that other images know the partition by: 1 to 4 are the boot slots. Any context.
 * \~korean  @brief 이 번호(devicetree의 kw,index 속성)에 해당하는 파티션을 반환하며 없으면 NULL이다.
 *           다른 이미지도 같은 번호로 파티션을 식별한다. 1~4는 부팅 slot이다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
const struct kw_partition *kw_part_find(uint32_t index);

/**
 * \~english @brief The calls below take a partition that is not NULL.
 *           Results of all of them:
 *             KW_OK
 *             KW_EINVAL    [unit, unit + count) leaves the partition; the device was not touched. Or the partition is bad: it
 *                          exceeds the size that the device reports, or on a NOR flash it does not begin and end at an erase
 *                          block; or p is none of kw_partitions[]
 *             KW_ENODEV    the device is not ready. A call that has nothing to do asks it once only: kw_part_erase() on an eMMC
 *                          and a RAM disk, kw_part_sync() on a NOR flash
 *             KW_EGUARD    a guard of the storage code has tripped, kw/guard.h: writes and erases are refused until the next
 *                          reset
 *           other        an error of the class, unchanged count 0 inside the partition is passed on: an eMMC and a RAM disk
 *                        answer KW_OK, a NOR flash KW_EINVAL.
 * \~korean  @brief 아래 함수는 NULL이 아닌 파티션을 받는다.
 *           공통 반환값은 다음과 같다. 성공하면 KW_OK다. [unit, unit + count)가 파티션을 벗어나면 장치에 접근하지 않고
 *           KW_EINVAL이다. 파티션이 장치가 보고한 크기를 넘거나 NOR 플래시에서 시작과 끝이 지우기 블록 경계에 맞지 않거나 p가
 *           kw_partitions[]의 원소가 아니어도 KW_EINVAL이다. 장치가 준비되지 않았으면 KW_ENODEV다. eMMC와 RAM 디스크의
 *           kw_part_erase(), NOR 플래시의 kw_part_sync()처럼 할 일이 없는 호출은 준비 여부만 한 번 묻는다. 저장 코드의 보호
 *           기능이 작동하면 KW_EGUARD이며 다음 리셋까지 쓰기와 지우기를 거부한다(kw/guard.h). 다른 클래스 오류는 그대로 반환한다.
 *           파티션 안에서 count가 0인 요청도 장치로 넘긴다. eMMC와 RAM 디스크는 KW_OK, NOR 플래시는 KW_EINVAL을 반환한다.
 */

/**
 * \~english @brief Reads `count` units from unit number `unit` on into buf (any alignment).
 * \~korean  @brief `unit` 번호부터 `count`단위를 buf로 읽는다.
 *           정렬 제약은 없다.
 */
int kw_part_read(const struct kw_partition *p, uint32_t unit, void *buf, uint32_t count);
/**
 * \~english @brief Writes `count` units from buf (any alignment).
 *           On a NOR flash nothing is erased: every bit ends as old AND new. Also KW_EPERM: the partition or its device is
 *           read-only, or the partition is closed for writing, KW_PART_GUARDED: kw_guard_open() of kw/guard.h; KW_EPROT: the
 *           flash is write-protected there.
 * \~korean  @brief buf에서 `count`단위를 쓴다.
 *           정렬 제약은 없다. NOR 플래시에서는 지우지 않으므로 각 비트는 기존 값과 새 값을 AND한 결과가 된다. 파티션이나 장치가
 *           읽기 전용이거나 파티션의 쓰기가 잠겨 있으면 KW_EPERM이다(KW_PART_GUARDED, kw/guard.h의 kw_guard_open()). 플래시의
 *           해당 부분이 쓰기 보호돼 있으면 KW_EPROT다.
 */
int kw_part_write(const struct kw_partition *p, uint32_t unit, const void *buf, uint32_t count);
/**
 * \~english @brief Erases `count` units; on a NOR flash both numbers are multiples of its erase block, counted from the start of
 *           the DEVICE, and the bytes read as 0xFF then.
 *           On an eMMC and a RAM disk there is nothing to erase: KW_OK, and the old data stay. Also KW_EPERM and KW_EPROT as for
 *           kw_part_write().
 * \~korean  @brief `count`단위를 지운다.
 *           NOR 플래시에서는 장치 시작부터 센 시작 위치와 길이가 모두 지우기 블록 크기의 배수여야 하며 지운 바이트는 0xFF로
 *           읽힌다. eMMC와 RAM 디스크에서는 지울 필요가 없어 KW_OK이고 기존 데이터가 그대로 남는다. kw_part_write()와 같은
 *           조건에서 KW_EPERM과 KW_EPROT도 반환한다.
 */
int kw_part_erase(const struct kw_partition *p, uint32_t unit, uint32_t count);
/**
 * \~english @brief Everything that was written to the DEVICE of the partition is on the medium when this returns KW_OK.
 * \~korean  @brief KW_OK를 반환하면 이 파티션이 속한 장치에 쓴 데이터가 모두 매체에 반영된 것이다.
 */
int kw_part_sync(const struct kw_partition *p);
/**
 * \~english @brief Fills in *g: unit, erase_units and flags of the device, the number of units of the partition, and
 *           KW_STORAGE_F_READ_ONLY for a read-only partition, too.
 * \~korean  @brief *g에 장치의 unit, erase_units, flags와 파티션의 단위 수를 채운다.
 *           읽기 전용 파티션이면 KW_STORAGE_F_READ_ONLY도 설정한다.
 */
int kw_part_geometry(const struct kw_partition *p, struct kw_storage_geometry *g);

/**
 * \~english @brief Compares every partition with its device again.
 *           Nobody has to call it: the first call on a partition does that, and a good answer is kept. It is for a start that
 *           wants to know at once, and for a device that may have become another one, behind kw_emmc_restart(). KW_OK: all of
 *           them lie inside their devices; else the first error: KW_EINVAL for a bad partition, KW_ENODEV for a device that is
 *           not ready, whose partitions are asked again later. As the calls above; not for modules.
 * \~korean  @brief 모든 파티션을 해당 장치와 다시 대조한다.
 *           파티션의 첫 호출이 이 검사를 하고 정상 결과를 저장하므로 따로 호출할 필요는 없다. 시작 시 바로 확인하거나
 *           kw_emmc_restart() 후 장치가 바뀌었을 수 있을 때 사용한다. 모두 장치 범위 안에 있으면 KW_OK, 아니면 첫 오류를
 *           반환한다. 잘못된 파티션은 KW_EINVAL, 준비되지 않은 장치는 KW_ENODEV다. 준비되지 않은 장치의 파티션은 나중에 다시
 *           검사한다. 호출 문맥은 위 함수들과 같으며 모듈용은 아니다.
 */
int kw_storage_attach(void);

/**
 * \~english @brief A partition as a block device for kw_fs_mount() and kw_fs_format(): 44 bytes, supplied by the caller, valid as
 *           long as the file system is mounted.
 * \~korean  @brief kw_fs_mount()와 kw_fs_format()에 파티션을 블록 장치로 제공한다.
 *           호출자가 제공하는 44바이트 구조체로 파일 시스템이 마운트된 동안 유효해야 한다.
 */
struct kw_part_blockdev {
    kw_blockdev_t bd;                   /**<
         * \~english @brief hand &pb->bd to the file system
         * \~korean  @brief 파일 시스템에 &pb->bd를 넘긴다.
         */
    const struct kw_partition *part;    /**<
         * \~english @brief private
         * \~korean  @brief 내부용
         */
    uint32_t block_units;               /**<
         * \~english @brief private: units of a file-system block
         * \~korean  @brief 내부용이다.
         *           파일 시스템 블록 하나에 들어가는 장치 단위 수다.
         */
};
/**
 * \~english @brief Fills in *pb for partition p.
 *           block_bytes: size of a file-system block; 0: the erase block of the device, or 4096 on a device that needs no erase.
 *           Then read_size = prog_size = unit of the device in bytes, block_size = block_bytes, and block_count = the whole
 *           blocks of the partition. A file system needs a cache that is a multiple of read_size (KW_CFG_FS_CACHE=512 on an eMMC
 *           or a RAM disk) and 4 blocks at least: kw_fs_mount() refuses anything else.
 *             KW_OK
 *             KW_EINVAL    the partition is bad, see above; block_bytes is no multiple of the unit and of the erase block; or not
 *                          one block fits
 *             KW_ENODEV    the device is not ready
 *           other        an error of the class The functions of pb->bd return 0 or a negative code. Nothing is read or written
 *                        here.
 * \~korean  @brief 파티션 p에 맞게 *pb를 채운다.
 *           block_bytes는 파일 시스템 블록 크기다. 0이면 장치의 지우기 블록 크기를 쓰고 지울 필요가 없는 장치는 4096을 쓴다. 이후
 *           read_size = prog_size = 장치 한 단위의 바이트 수, block_size = block_bytes, block_count = 파티션에 온전히 들어가는
 *           블록 수다. 파일 시스템에는 read_size의 배수인 캐시(eMMC나 RAM 디스크는 KW_CFG_FS_CACHE=512)와 최소 4블록이 필요하다.
 *           그 외에는 kw_fs_mount()가 거부한다. 성공하면 KW_OK다. 위에서 설명한 잘못된 파티션이거나 block_bytes가 장치 단위와
 *           지우기 블록 크기의 공배수가 아니거나 한 블록도 들어가지 않으면 KW_EINVAL이다. 장치가 준비되지 않았으면 KW_ENODEV, 그
 *           외에는 클래스 오류다. pb->bd의 함수들은 0 또는 음수 코드를 반환한다. 여기서는 읽거나 쓰지 않는다.
 */
int kw_blockdev_from_partition(const struct kw_partition *p, struct kw_part_blockdev *pb, uint32_t block_bytes);

/**
 * \~english @brief Before a reset or a power-off that the firmware asks for: everything that was written to a storage device is
 *           on the medium when it returns, and an eMMC is quiesced: from then on its calls answer KW_ENODEV until the
 *           reset or kw_emmc_restart().
 *           For all storage devices, with or without partitions; a NOR flash needs nothing, because a write has returned only
 *           when the chip was ready. A device that is not ready is skipped, one that fails does not keep the others from their
 *           turn. KW_OK, or the first error; KW_OK and no code at all without KW_CFG_STORAGE or without the driver model, so that
 *           a caller needs no #if. Thread. Not for modules.
 * \~korean  @brief 펌웨어가 리셋이나 전원 끄기를 요청하기 전에 호출한다.
 *           반환 시 저장 장치에 쓴 모든 데이터가 매체에 반영되고 eMMC는 정지한다. 이후 리셋이나 kw_emmc_restart() 전까지 eMMC
 *           호출은 KW_ENODEV를 반환한다. 파티션 유무와 관계없이 모든 저장 장치를 대상으로 한다. NOR 플래시는 칩이 준비돼야 쓰기가
 *           반환하므로 따로 할 일이 없다. 준비되지 않은 장치는 건너뛰고 장치 하나가 실패해도 나머지는 처리한다. KW_OK 또는 첫
 *           오류를 반환한다. KW_CFG_STORAGE나 드라이버 모델이 없으면 코드 없이 KW_OK이므로 호출부에서 #if가 필요 없다. 스레드에서
 *           호출하며 모듈용은 아니다.
 */
#if KW_CFG_STORAGE && KW_CFG_DRIVER_MODEL
int kw_storage_sync_all(void);
#else
static inline int kw_storage_sync_all(void) { return KW_OK; }
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_STORAGE_H / KW_STORAGE_H 헤더 가드 끝. */

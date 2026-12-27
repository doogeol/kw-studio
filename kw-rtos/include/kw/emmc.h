/**
 * @file
 * \~english @brief kw-rtos: eMMC devices, the calls of the eMMC subsystem (subsys/emmc, option KW_CFG_EMMC).
 *
 *           `dev` is always the HOST device: KW_DT_ALIAS_MMC0, &kw_dev_<label>, KW_DT_PART_<X>_DEVICE; in a module
 *           kw_dev_find("mmc0"). Block numbers and counts are in units of 512 bytes.
 *
 *           Firmware code normally goes through the partition layer, kw_part_*() of kw/storage.h, whose branch for class mmc
 *           calls the functions below directly: area = hw_part of the partition, unit 512, nothing needs erasing. Writes into a
 *           read-only partition are refused there; kw_emmc_write() reaches the whole device.
 *
 *           A range that leaves its area never reaches the device. Three checks see to that which share nothing (kw/guard.h): at
 *           the entry of every call; directly before the command, in the area that is selected then and with a limit that was
 *           read a second time; and once more as the command leaves, about what stands on the wire (drivers/mmc/mmc_owner.h).
 *
 *           These functions are the only way to the device: a program, a module or another part of the firmware cannot send it a
 *           command of its own, for whatever purpose (kw/drivers/mmc.h). What is asked most often without a transfer:
 *           kw_emmc_get_status(), kw_emmc_get_ext_csd(), kw_emmc_get_info().
 * \~korean  @brief kw-rtos eMMC 장치에 사용하는 eMMC 서브시스템 함수다(subsys/emmc, KW_CFG_EMMC 옵션).
 *           `dev`는 항상 호스트 장치다. KW_DT_ALIAS_MMC0, &kw_dev_<label>, KW_DT_PART_<X>_DEVICE를 쓰며 모듈에서는
 *           kw_dev_find("mmc0")를 쓴다. 블록 번호와 개수는 512바이트 단위다. 펌웨어 코드는 보통 kw/storage.h의 파티션 계층
 *           kw_part_*()를 거친다. 이 계층의 mmc 클래스 분기는 아래 함수를 직접 호출한다. area는 파티션의 hw_part이고 단위는
 *           512이며 지우기는 필요 없다. 읽기 전용 파티션의 쓰기는 그 계층에서 거부하며 kw_emmc_write()는 장치 전체에 접근한다. 각
 *           영역을 벗어나는 요청은 장치에 전달되지 않는다. 서로 독립적인 세 검사(kw/guard.h)가 이를 보장한다. 각 호출 진입 시 한
 *           번, 명령 직전에 그때 선택된 영역과 다시 읽은 한곗값으로 한 번, 명령을 내보낼 때 실제 버스에 실리는 내용을 한 번 더
 *           검사한다(drivers/mmc/mmc_owner.h). 장치에는 이 함수로만 접근할 수 있다. 프로그램이나 모듈, 펌웨어의 다른 부분에서
 *           어떤 목적으로도 임의 명령을 보낼 수 없다(kw/drivers/mmc.h). 데이터 전송 없이 자주 쓰는 함수는 kw_emmc_get_status(),
 *           kw_emmc_get_ext_csd(), kw_emmc_get_info()다.
 */
#ifndef KW_EMMC_H
#define KW_EMMC_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_err.h>
#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/drivers/mmc.h>
#include <kw/drivers/storage.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Areas of a device, each with block numbers of its own from 0.
 *           The values of kw_partition.hw_part.
 * \~korean  @brief 장치의 각 영역은 블록 번호가 각각 0부터 시작한다.
 *           kw_partition.hw_part에 들어갈 값이다.
 */
#define KW_EMMC_AREA_USER  0u           /**<
     * \~english @brief the user area
     * \~korean  @brief 사용자 영역
     */
#define KW_EMMC_AREA_BOOT1 1u           /**<
     * \~english @brief boot area 1
     * \~korean  @brief 부팅 영역 1
     */
#define KW_EMMC_AREA_BOOT2 2u           /**<
     * \~english @brief boot area 2
     * \~korean  @brief 부팅 영역 2
     */

/* ---- transfers --------------------------------------------------------------------------------------
 * 전송 */
/**
 * \~english @brief Common results of all calls below: KW_EINVAL: area above 2, a boot area the device lacks, [block, block +
 *           count) outside the area, NULL buffer, a buffer that would leave the address space, a read into the running
 *           firmware (kw_guard_dest()), or the device refuses the address; KW_ENODEV: the host device is not ready, or the
 *           card was quiesced; KW_EISR: the caller may not block (nothing was sent); KW_EIO / KW_ETIMEOUT: the device or
 *           the bus failed after all retries and one re-initialisation (KW_EIO also for a block that the device cannot
 *           read, which it shows by sending nothing), in which a disturbed command is forgiven once (the card is then
 *           "stale" or "failed"), also when the device has died: never KW_ENODEV for that; KW_EPERM: the device reports
 *           write protection, or a write or erase meets a boot slot, a boot area or another area that is closed for
 *           writing (kw_guard_open(), kw/guard.h; nothing was written); KW_EGUARD: a check before a command had to stop
 *           this request, or one before it: then no storage is written until the next reset, and reads go on (kw/guard.h).
 *           A device that refuses an address inside the size it has stated is recorded there, too (KW_GUARD_SITE_EMMC_CARD), with
 *           the same consequence. count 0 returns KW_OK after the checks. All: thread; never a handler, never before the
 *           scheduler runs. Stack: 510 bytes, 640 when the call ends in a re-initialisation. A call may take seconds (busy times)
 *           and sleeps in between. Calls of several threads are serialised.
 * \~korean  @brief 아래 호출의 공통 반환값이다.
 *           area가 2보다 크거나 장치에 없는 부팅 영역을 지정하거나 [block, block + count)가 영역을 벗어나면 KW_EINVAL이다. 버퍼가
 *           NULL이거나 주소 공간을 벗어나는 경우, 실행 중인 펌웨어 영역으로 읽는 경우(kw_guard_dest()), 장치가 주소를 거부하는
 *           경우도 같다. 호스트 장치가 준비되지 않았거나 카드를 정지시켰으면 KW_ENODEV다. 호출자가 대기할 수 없는 문맥이면
 *           아무것도 보내지 않고 KW_EISR을 반환한다. 모든 재시도와 한 번의 재초기화 후에도 장치나 버스에 오류가 나면 KW_EIO 또는
 *           KW_ETIMEOUT이다. 재초기화 중에는 명령 전송 장애를 한 번 허용한다. 실패하면 카드는 "stale" 또는 "failed" 상태가 된다.
 *           장치가 완전히 고장 난 경우에도 KW_ENODEV는 반환하지 않는다. 장치가 블록을 읽지 못해 아무 데이터도 보내지 않는 경우도
 *           KW_EIO다. 장치가 쓰기 보호를 알리거나 쓰기 또는 지우기 대상에 쓰기가 금지된 부팅 slot, 부팅 영역이나 다른 영역이
 *           포함되면 KW_EPERM이다(kw_guard_open(), kw/guard.h). 이때는 아무것도 쓰지 않는다. 명령 전 검사에서 이번 요청이나 이전
 *           요청을 중단했으면 KW_EGUARD다. 다음 리셋까지 모든 저장 장치의 쓰기를 막고 읽기는 계속 허용한다(kw/guard.h). 장치가
 *           스스로 알린 용량 안의 주소를 거부한 경우도 여기에 기록하며(KW_GUARD_SITE_EMMC_CARD) 같은 제한을 적용한다. count가
 *           0이면 검사 후 KW_OK를 반환한다. 모두 스케줄러가 실행된 뒤 스레드에서만 호출한다. 핸들러에서는 호출할 수 없다. 스택은
 *           510바이트, 재초기화로 끝나는 호출은 640바이트를 쓴다. busy 시간 때문에 호출에 몇 초가 걸릴 수 있으며 중간중간
 *           슬립한다. 여러 스레드의 호출은 직렬화한다.
 */

/**
 * \~english @brief Reads count blocks of 512 bytes, starting at block of the area, into buf (any alignment).
 * \~korean  @brief 영역의 block부터 512바이트 블록 count개를 buf로 읽는다.
 *           버퍼 정렬 제약은 없다.
 */
int kw_emmc_read(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count);
/**
 * \~english @brief Writes count blocks from buf (any alignment).
 *           Returns when the device has finished programming and reports no error: with the cache off (default) the data is then
 *           on the medium. An interrupted write (power cut) may leave the addressed blocks undefined. With KW_CFG_EMMC_RELIABLE a
 *           write of ONE block is sent as a reliable write where the device has EN_REL_WR, whoever calls (kw_part_write()
 *           included), and as a plain write where it has not.
 * \~korean  @brief buf에서 블록 count개를 쓴다.
 *           정렬 제약은 없다. 장치가 기록을 끝내고 오류가 없다고 보고하면 반환한다. 캐시가 꺼진 기본 설정에서는 이때 데이터가
 *           매체에 있다. 정전으로 쓰기가 중단되면 해당 블록 내용은 보장되지 않는다. KW_CFG_EMMC_RELIABLE을 켜면 호출자에
 *           관계없이(kw_part_write() 포함) 한 블록 쓰기는 장치에 EN_REL_WR이 있으면 신뢰 쓰기로, 없으면 일반 쓰기로 보낸다.
 */
int kw_emmc_write(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count);
#if KW_CFG_EMMC_RELIABLE
/**
 * \~english @brief As kw_emmc_write(), with the reliable-write request: after a power cut every block holds either its old or its
 *           new content, and the cache is bypassed.
 *           KW_ENOTSUP: the device lacks EN_REL_WR. For writes of several blocks, and for a caller that must know: a single block
 *           written with kw_emmc_write() is reliable already where the device can.
 * \~korean  @brief kw_emmc_write()와 같지만 신뢰 쓰기를 요청한다.
 *           캐시를 우회하며 정전 뒤에도 각 블록에는 이전 내용이나 새 내용이 남는다. 장치에 EN_REL_WR이 없으면 KW_ENOTSUP이다.
 *           여러 블록을 쓰거나 신뢰 쓰기 여부를 꼭 알아야 할 때 사용한다. 지원 장치에서 한 블록을 쓸 때는 kw_emmc_write()도 이미
 *           신뢰 쓰기를 한다.
 */
int kw_emmc_write_reliable(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf,
                           uint32_t count);
#endif
/**
 * \~english @brief Everything written is on the medium: flushes the cache when KW_CFG_EMMC_CACHE turned it on and something was
 *           written since the last flush (limit 30 s), else nothing to do.
 *           KW_OK; with the cache option also the error of the flush, and KW_EIO once when a re-initialisation of the device has
 *           dropped data that an earlier kw_emmc_write() had acknowledged; what was written after that loss has been flushed
 *           nevertheless. The device names no block with an error of the flush and tells of it once: everything written since the
 *           last KW_OK may be lost then, and a later KW_OK speaks only for what is written behind the error.
 * \~korean  @brief 쓴 데이터를 모두 매체에 반영한다.
 *           KW_CFG_EMMC_CACHE가 캐시를 켰고 마지막 플러시 이후 쓴 내용이 있으면 캐시를 플러시한다(제한 시간 30 s). 그 외에는 할
 *           일이 없다. 성공하면 KW_OK다. 캐시 옵션을 쓰면 플러시 오류도 반환하며 장치 재초기화로 이전 kw_emmc_write()가 완료를
 *           알린 데이터가 유실됐다면 KW_EIO를 한 번 반환한다. 그래도 유실 뒤에 쓴 데이터는 플러시한다. 장치는 플러시 오류가 난
 *           블록을 알려 주지 않으며 오류를 한 번만 보고한다. 마지막 KW_OK 이후 쓴 데이터가 모두 유실됐을 수 있고 이후 KW_OK는
 *           오류 뒤에 쓴 데이터만 보장한다.
 */
int kw_emmc_sync(const struct kw_device *dev);
/**
 * \~english @brief Values of the argument mode of kw_emmc_erase().
 * \~korean  @brief kw_emmc_erase()의 mode 인자에 쓸 값이다.
 */
#define KW_EMMC_ERASE_TRIM    1u        /**<
     * \~english @brief the range then reads as ERASED_MEM_CONT (0x00 or 0xFF)
     * \~korean  @brief 이후 이 범위를 읽으면 ERASED_MEM_CONT(0x00 또는 0xFF)가 나온다.
     */
#define KW_EMMC_ERASE_DISCARD 3u        /**<
     * \~english @brief the range may read old data or erased data
     * \~korean  @brief 이 범위를 읽으면 이전 데이터나 지워진 데이터가 나올 수 있다.
     */
#if KW_CFG_EMMC_ERASE
/**
 * \~english @brief Tells the device that count blocks from block on hold no data; mode: KW_EMMC_ERASE_*.
 *           The range goes out in pieces of 512 KiB. An error ends the call at once, nothing is repeated, and the front of the
 *           range may be erased then. KW_OK; the common results, KW_EPERM also when only some of the blocks are write-protected,
 *           KW_EINVAL also for another mode; KW_ENOTSUP: the device lacks the mode. Thread.
 * \~korean  @brief block부터 count개 블록에 유효한 데이터가 없다고 장치에 알린다.
 *           mode는 KW_EMMC_ERASE_*다. 범위를 512 KiB씩 나눠 보낸다. 오류가 나면 재시도 없이 즉시 종료하며 범위 앞부분은 이미
 *           지워졌을 수 있다. KW_OK와 공통 반환값을 쓴다. 일부 블록만 쓰기 보호된 경우도 KW_EPERM이고 허용되지 않은 mode도
 *           KW_EINVAL이다. 장치가 해당 모드를 지원하지 않으면 KW_ENOTSUP이다. 스레드에서 호출한다.
 */
int kw_emmc_erase(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t mode);
#endif

/* ---- facts and state --------------------------------------------------------------------------------
 * 장치 정보와 상태 */
/**
 * \~english @brief What kw_emmc_get_info() tells about the attached device: 36 bytes, no padding.
 * \~korean  @brief kw_emmc_get_info()가 알려 주는 연결 장치 정보다.
 *           패딩 없이 36바이트다.
 */
struct kw_emmc_info {
    uint32_t cid[4];                    /**<
         * \~english @brief CID register, cid[3] = bits 127:96; cid[0] bits 7:0 = 0
         * \~korean  @brief CID 레지스터다.
         *           cid[3]은 비트 127:96이고 cid[0]의 비트 7:0은 0이다.
         */
    uint32_t sec_count;                 /**<
         * \~english @brief blocks of the user area
         * \~korean  @brief 사용자 영역 블록 수
         */
    uint32_t boot_blocks;               /**<
         * \~english @brief blocks of each boot area, 0 = none
         * \~korean  @brief 각 부팅 영역의 블록 수다.
         *           0이면 없다.
         */
    uint32_t clock_hz;                  /**<
         * \~english @brief card clock in force
         * \~korean  @brief 현재 적용 중인 카드 클록
         */
    uint8_t  ext_csd_rev;               /**<
         * \~english @brief EXT_CSD_REV: 5 = 4.41, 6 = 4.5, 7 = 5.0, 8 = 5.1
         * \~korean  @brief EXT_CSD_REV 값에 따른 버전은 5 = 4.41, 6 = 4.5, 7 = 5.0, 8 = 5.1이다.
         */
    uint8_t  bus_width;                 /**<
         * \~english @brief 1, 4, 8
         * \~korean  @brief 값은 1, 4, 8이다.
         */
    uint8_t  timing;                    /**<
         * \~english @brief KW_MMC_TIMING_*
         * \~korean  @brief KW_MMC_TIMING_* 타이밍
         */
    uint8_t  flags;                     /**<
         * \~english @brief KW_EMMC_F_*
         * \~korean  @brief KW_EMMC_F_* 플래그
         */
    uint8_t  size_doubt;                /**<
         * \~english @brief 1: the two registers that state the capacity, SEC_COUNT of EXT_CSD and C_SIZE of the CSD, do not fit
         *           together.
         *           The device is in use all the same, a byte-addressed one with the smaller of the two sizes. Worth a line in
         *           the log of the board
         * \~korean  @brief 1이면 용량을 나타내는 EXT_CSD의 SEC_COUNT와 CSD의 C_SIZE가 일치하지 않는다.
         *           그래도 장치를 사용하며 바이트 주소 방식이면 두 크기 중 작은 쪽을 쓴다. 보드 로그에 남겨 두는 것이 좋다.
         */
    uint8_t  reserved[3];               /**<
         * \~english @brief 0
         * \~korean  @brief 값은 0
         */
};
/**
 * \~english @brief Copies the facts of the attached device to info; no command is sent unless it has to be initialised again
 *           first.
 *           KW_OK; the common results. Thread.
 * \~korean  @brief 연결된 장치의 정보를 info에 복사한다.
 *           먼저 재초기화해야 하는 경우 외에는 명령을 보내지 않는다. KW_OK 또는 공통 반환값을 반환한다. 스레드에서 호출한다.
 */
int kw_emmc_get_info(const struct kw_device *dev, struct kw_emmc_info *info);
/**
 * \~english @brief Reads the EXT_CSD register of the device (CMD8) into buf: 512 bytes at any alignment, byte n = index n.
 *           KW_OK; KW_EINVAL: buf is NULL or lies in the running firmware; the common results. Thread.
 * \~korean  @brief 장치의 EXT_CSD 레지스터를 CMD8로 읽어 buf에 넣는다.
 *           512바이트이며 정렬 제약은 없고 바이트 n은 인덱스 n이다. 성공하면 KW_OK, buf가 NULL이거나 실행 중인 펌웨어 영역에
 *           있으면 KW_EINVAL이다. 공통 반환값도 적용된다. 스레드에서 호출한다.
 */
int kw_emmc_get_ext_csd(const struct kw_device *dev, void *buf);
/**
 * \~english @brief Asks the device for its status (CMD13): *status = the 32 bits of the response R1.
 *           KW_OK; the common results. Thread.
 * \~korean  @brief 장치에 CMD13으로 상태를 요청한다.
 *           *status에 R1 응답 32비트를 넣는다. KW_OK 또는 공통 반환값을 반환한다. 스레드에서 호출한다.
 */
int kw_emmc_get_status(const struct kw_device *dev, uint32_t *status);

/* ---- reset and power-off of the board ----------------------------------------------------------------
 * 보드 리셋과 전원 끄기 */
/**
 * \~english @brief Before a requested reset or power-off: flushes the cache, sends the power-off notification (option) as the
 *           last command, leaves the device idle in transfer state with the user area selected, and refuses every later
 *           call with KW_ENODEV.
 *           The controller keeps running. KW_OK; KW_ENODEV: the host is not ready (nothing to do); KW_EISR; the error of the
 *           flush (the card is quiet nevertheless). A card that is "stale" or "failed" is not parked (no command is sent): KW_OK,
 *           or with the cache option KW_EIO when acknowledged data may be lost. Thread.
 * \~korean  @brief 요청에 따라 리셋하거나 전원을 끄기 전에 캐시를 플러시하고 마지막 명령으로 전원 끄기 알림을 보낸다(옵션).
 *           사용자 영역을 선택하고 카드를 전송 상태에서 유휴 상태로 둔다. 이후 모든 호출은 KW_ENODEV로 거부한다. 컨트롤러는 계속
 *           동작한다. 성공하면 KW_OK, 호스트가 준비되지 않아 할 일이 없으면 KW_ENODEV다. KW_EISR 또는 플러시 오류도 반환할 수
 *           있다. 플러시 오류가 있어도 카드는 정지 상태다. "stale" 또는 "failed" 카드는 정지 절차를 수행하지 않고 명령도 보내지
 *           않는다. 이때 KW_OK를 반환하며 캐시 옵션을 쓰고 완료를 알린 데이터가 유실됐을 수 있으면 KW_EIO다. 스레드에서 호출한다.
 */
int kw_emmc_quiesce(const struct kw_device *dev);
/**
 * \~english @brief Undoes kw_emmc_quiesce(), or forces a re-initialisation from CMD0 (also of a "failed" card).
 *           KW_OK; KW_ENODEV: the host is not ready or no card was ever attached; KW_EISR; KW_EIO / KW_ETIMEOUT: the device did
 *           not come back. Thread.
 * \~korean  @brief kw_emmc_quiesce()를 취소하거나 CMD0부터 강제로 재초기화한다.
 *           "failed" 카드에도 적용된다. 성공하면 KW_OK, 호스트가 준비되지 않았거나 카드를 한 번도 연결하지 않았으면 KW_ENODEV다.
 *           KW_EISR도 반환할 수 있다. 장치가 복구되지 않으면 KW_EIO 또는 KW_ETIMEOUT이다. 스레드에서 호출한다.
 */
int kw_emmc_restart(const struct kw_device *dev);

#ifdef __cplusplus
}
#endif
#endif /* KW_EMMC_H / KW_EMMC_H 헤더 가드 끝. */

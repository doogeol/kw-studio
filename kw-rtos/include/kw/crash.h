/**
 * @file
 * \~english @brief kw-rtos crash record: cause, registers and a piece of the stack of a crash, at a place in data RAM that every
 *           image of a chip finds after a warm reset, and a count of the abnormal starts in a row (KW_CFG_CRASH_RECORD,
 *           needs KW_CFG_IMAGE_INFO).
 *
 *           The area ends 4096 bytes below the end of data RAM, at KW_CRASH_TOP. The record is a struct kw_crash_head, registers,
 *           stack words and a struct kw_crash_tail, whose last byte is the one below KW_CRASH_TOP.
 * \~korean  @brief kw-rtos는 크래시 원인, 레지스터, 스택 일부를 같은 칩의 모든 이미지가 웜 리셋 뒤 찾을 수 있는 데이터 RAM 위치에
 *           기록하고 연속 비정상 부팅 횟수를 센다(KW_CFG_CRASH_RECORD, KW_CFG_IMAGE_INFO 필요).
 *           영역 끝은 데이터 RAM 끝보다 4096바이트 앞인 KW_CRASH_TOP이다. 기록은 struct kw_crash_head, 레지스터, 스택 워드,
 *           struct kw_crash_tail 순서다. 마지막 바이트는 KW_CRASH_TOP 바로 앞에 있다.
 */
#ifndef KW_CRASH_H
#define KW_CRASH_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#if KW_CFG_CRASH_RECORD
#include <kw/kw_fault.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Causes; `code` of the record says more.
 * \~korean  @brief 크래시 원인이다.
 *           자세한 내용은 기록의 `code`에 있다.
 */
#define KW_CRASH_FAULT        1u    /* CPU fault in a thread of the firmware; code = vector */
#define KW_CRASH_FAULT_MODULE 2u    /* CPU fault in code of a loaded module; code = vector */
#define KW_CRASH_FAULT_FATAL  3u    /* CPU fault that cannot be survived (handler, kernel, no frame); code = vector */
#define KW_CRASH_FATAL        4u    /* kw_fatal_hook(); code = its code (kw/kw.h and the lists of the areas) */
#define KW_CRASH_SUPERVISION  5u    /* a supervised client did not check in; code = client id, name = its name */
#define KW_CRASH_PANIC        6u    /* kw_recovery_panic(); name = reason, aux[0] = value */
/**
 * \~english @brief Bits of `flags`.
 * \~korean  @brief `flags`의 비트다.
 */
#define KW_CRASH_F_FRAME      0x01u /**<
     * \~english @brief registers are valid
     * \~korean  @brief 레지스터 값이 유효하다.
     */
#define KW_CRASH_F_THREAD     0x02u /**<
     * \~english @brief thread code, not a handler
     * \~korean  @brief 핸들러가 아닌 스레드 코드에서 발생했다.
     */
#define KW_CRASH_F_OVERFLOW   0x04u /**<
     * \~english @brief the thread ran out of stack (no stack excerpt is taken)
     * \~korean  @brief 스레드 스택이 부족했다.
     *           스택 일부를 따로 저장하지 않는다.
     */
#define KW_CRASH_F_RECOVER    0x08u /**<
     * \~english @brief ending the thread was possible
     * \~korean  @brief 스레드를 종료할 수 있었다.
     */
#define KW_CRASH_F_TRIAL      0x10u /**<
     * \~english @brief a stage of the start ran on trial (fw_how or bl1_how is 2)
     * \~korean  @brief 부팅 단계 중 하나가 시험 실행이었다(fw_how 또는 bl1_how가 2).
     */
#define KW_CRASH_F_LATER      0x20u /**<
     * \~english @brief not the first crash of its run: it replaced the record of a survived one
     * \~korean  @brief 이번 실행의 첫 크래시가 아니다.
     *           복구한 크래시의 기록을 덮어썼다.
     */
/**
 * \~english @brief `magic` of the tail; anything else: no record.
 * \~korean  @brief 꼬리 부분의 `magic` 값이다.
 *           다른 값이면 기록이 없다.
 */
#define KW_CRASH_NEW          0x5243574Bu   /**<
     * \~english @brief "KWCR": a record that nobody has stored yet
     * \~korean  @brief "KWCR"은 아직 저장하지 않은 기록이다.
     */
#define KW_CRASH_SAVED        0xADBCA8B4u   /**<
     * \~english @brief ~KW_CRASH_NEW, every bit differs: copied to the partition "crash"
     * \~korean  @brief ~KW_CRASH_NEW는 모든 비트가 반대이며 "crash" 파티션에 복사한 상태다.
     */
/**
 * \~english @brief Limits of `size`.
 * \~korean  @brief `size`의 한곗값이다.
 */
#define KW_CRASH_MIN          64u
#define KW_CRASH_MAX          1024u

/**
 * \~english @brief The first 52 bytes of a record.
 * \~korean  @brief 기록의 첫 52바이트다.
 */
struct kw_crash_head {
    uint8_t  build_id[8];           /**<
         * \~english @brief 0  first 8 bytes of kw_build_id()
         * \~korean  @brief 오프셋 0은 kw_build_id()의 첫 8바이트다.
         */
    uint32_t kw_version;            /**<
         * \~english @brief 8  KW_VERSION_NUMBER
         * \~korean  @brief 오프셋 8 KW_VERSION_NUMBER
         */
    uint32_t image_version;         /**<
         * \~english @brief 12  KW_CFG_BOOT_VERSION
         * \~korean  @brief 오프셋 12는 KW_CFG_BOOT_VERSION이다.
         */
    uint32_t time;                  /**<
         * \~english @brief 16  kw_arch_time_us() >> 10: units of 1.024 ms since the start
         * \~korean  @brief 오프셋 16은 kw_arch_time_us() >> 10이다.
         *           시작 후 시간을 1.024 ms 단위로 나타낸다.
         */
    uint32_t thread;                /**<
         * \~english @brief 20  address of the thread object, 0 none
         * \~korean  @brief 오프셋 20은 스레드 객체 주소다.
         *           없으면 0이다.
         */
    char     name[12];              /**<
         * \~english @brief 24  thread name, client name or panic reason; cut, filled up with NUL
         * \~korean  @brief 오프셋 24는 스레드 이름, 클라이언트 이름 또는 패닉 원인이다.
         *           길면 자르고 남는 곳은 NUL로 채운다.
         */
    uint8_t  cause;                 /**<
         * \~english @brief 36  KW_CRASH_*
         * \~korean  @brief 오프셋 36은 KW_CRASH_* 값이다.
         */
    uint8_t  code;                  /**<
         * \~english @brief 37  see the causes
         * \~korean  @brief 오프셋 37은 원인 목록을 참고한다.
         */
    uint8_t  core;                  /**<
         * \~english @brief 38
         * \~korean  @brief 오프셋 38이다.
         */
    uint8_t  flags;                 /**<
         * \~english @brief 39  KW_CRASH_F_*
         * \~korean  @brief 오프셋 39는 KW_CRASH_F_* 값이다.
         */
    uint8_t  action;                /**<
         * \~english @brief 40  KW_RECOVER_* that was taken (kw/recovery.h), 0xFF not recorded
         * \~korean  @brief 오프셋 40은 수행한 KW_RECOVER_* 조치다(kw/recovery.h).
         *           기록하지 않았으면 0xFF다.
         */
    uint8_t  nregs;                 /**<
         * \~english @brief 41  32-bit words of registers behind this head
         * \~korean  @brief 오프셋 41은 이 헤더 뒤의 레지스터 데이터 길이다.
         *           32비트 워드 단위다.
         */
    uint8_t  nstack;                /**<
         * \~english @brief 42  32-bit words of stack behind the registers
         * \~korean  @brief 오프셋 42는 레지스터 뒤의 스택 데이터 길이다.
         *           32비트 워드 단위다.
         */
    uint8_t  resets;                /**<
         * \~english @brief 43  abnormal starts in a row before this one
         * \~korean  @brief 오프셋 43은 이번 실행 전까지의 연속 비정상 부팅 횟수다.
         */
    uint32_t aux[2];                /**<
         * \~english @brief 44  belongs to the cause
         * \~korean  @brief 오프셋 44는 원인에 따른 값이다.
         */
};
/**
 * \~english @brief The 16 bytes below KW_CRASH_TOP: at the same place in every image of a chip.
 * \~korean  @brief KW_CRASH_TOP 바로 앞 16바이트다.
 *           같은 칩의 모든 이미지에서 위치가 같다.
 */
struct kw_crash_tail {
    uint16_t size;                  /**<
         * \~english @brief -16 bytes of the record, from its head to the magic: 64..1024, a multiple of 4
         * \~korean  @brief 오프셋 -16은 헤더부터 magic까지의 기록 크기다.
         *           64~1024바이트이며 4의 배수다.
         */
    uint8_t  format;                /**<
         * \~english @brief -14 1
         * \~korean  @brief 오프셋 -14의 값은 1이다.
         */
    uint8_t  arch;                  /**<
         * \~english @brief -13 1 Arm (registers as in kw_fault_info_t), 2 RISC-V, 127 host
         * \~korean  @brief 오프셋 -13에서 1은 Arm(레지스터는 kw_fault_info_t와 같음), 2는 RISC-V, 127은 호스트다.
         */
    uint32_t crc;                   /**<
         * \~english @brief -12 kw_crc32() of the size - 8 bytes before this word
         * \~korean  @brief 오프셋 -12는 이 워드 앞 size - 8바이트의 kw_crc32() 값이다.
         */
    uint32_t magic;                 /**<
         * \~english @brief -8 KW_CRASH_NEW or KW_CRASH_SAVED
         * \~korean  @brief 오프셋 -8은 KW_CRASH_NEW 또는 KW_CRASH_SAVED다.
         */
    uint32_t ledger;                /**<
         * \~english @brief -4 0x4B << 24 | counted << 23 | age << 16 | n << 8 | check.
         *           n: abnormal starts in a row.
         *               age: starts since the record was sealed: 0 this run, 1 the run before, 127 older or
         *               unknown. check: makes the low three bytes add up to 0xFF modulo 256. No part of the
         *               record
         * \~korean  @brief 오프셋 -4의 값은 0x4B << 24 | counted << 23 | age << 16 | n << 8 | check다.
         *           n은 연속 비정상 부팅 횟수다. age는 기록을 확정한 뒤의 부팅 횟수로 0은 이번 실행, 1은 직전 실행, 127은 더
         *           오래됐거나 알 수 없는 경우다. check는 하위 3바이트의 합을 256으로 나눈 나머지가 0xFF가 되게 한다. 이 워드는
         *           기록에 포함되지 않는다.
         */
};

#if KW_CFG_CRASH_RECORD
/**
 * \~english @brief The first address behind the area.
 * \~korean  @brief 영역 끝 바로 다음 주소다.
 */
#if KW_CFG_SIM_BUS                  /* host: an array that every test program has, for the largest record
                                     * 호스트에서 각 테스트 프로그램이 최대 크기 기록용으로 두는 배열이다. */
extern uint32_t kw_crash_host_area[KW_CRASH_MAX / 4u + 1u];
#define KW_CRASH_TOP ((uintptr_t)kw_crash_host_area + sizeof(kw_crash_host_area))
#else
#define KW_CRASH_TOP ((uintptr_t)(KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE - 4096u))
#endif
/**
 * \~english @brief The record in RAM, or NULL if there is none (magic, size or CRC wrong).
 *           *size, which may be NULL, gets its bytes. The record of ANY image of this chip is found, whatever its
 *           KW_CFG_CRASH_SIZE. Any context.
 * \~korean  @brief RAM에 있는 기록을 반환한다.
 *           magic, 크기 또는 CRC가 틀려 기록이 없으면 NULL이다. *size에 바이트 수를 넣으며 size는 NULL이어도 된다.
 *           KW_CFG_CRASH_SIZE 값에 관계없이 이 칩의 어떤 이미지가 남긴 기록도 찾는다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
const struct kw_crash_head *kw_crash_get(uint32_t *size);
/**
 * \~english @brief Forgets the record in RAM and, with KW_CFG_CRASH_SAVE, the one in the partition.
 *           KW_OK, or the result of the partition call: the record in RAM is gone in every case, the copy may still be there.
 *           Thread; with KW_CFG_CRASH_SAVE it blocks for an erase.
 * \~korean  @brief RAM의 기록을 지운다.
 *           KW_CFG_CRASH_SAVE를 켰으면 파티션의 기록도 지운다. KW_OK 또는 파티션 함수 결과를 반환한다. RAM의 기록은 항상 사라지며
 *           사본은 남아 있을 수 있다. 스레드에서 호출한다. KW_CFG_CRASH_SAVE를 켰으면 지우는 동안 블록한다.
 */
int kw_crash_clear(void);
/**
 * \~english @brief Writes the record of a CPU fault: the 14 words of *info before its member `thread`, then stack words from
 *           info->sp upwards as far as they fit and lie in data RAM.
 *           Returns at once while a record of this run that ends the run stands, or while another core is writing. Takes no lock,
 *           uses no atomic operation, reads no device. Fault handler only: kw_fault_handle() calls it before kw_fault_hook().
 * \~korean  @brief CPU 폴트 기록을 쓴다.
 *           먼저 *info의 `thread` 멤버 앞 14워드를 쓰고 info->sp부터 주소가 증가하는 방향으로 데이터 RAM 안에서 공간이 허용하는
 *           만큼 스택 워드를 쓴다. 이번 실행을 끝내는 기록이 이미 있거나 다른 코어가 쓰는 중이면 바로 반환한다. 잠금, 원자 연산,
 *           장치 읽기를 쓰지 않는다. 폴트 핸들러 전용으로 kw_fault_handle()이 kw_fault_hook() 전에 호출한다.
 */
void kw_crash_capture_fault(const kw_fault_info_t *info);
/**
 * \~english @brief Writes a record without registers; the same rule for a record that stands.
 *             cause, code  KW_CRASH_* and what belongs to it
 *             thread       may be NULL
 *             name         NULL: the name of the thread
 *             aux0, aux1   the words aux[] of the record
 *           Any context, fault handlers included, also with the kernel lock held and before kw_diag_init(). Called by the
 *           kernel's weak kw_fatal_hook(), by supervision and by kw_recovery_panic(); an application with a kw_fatal_hook() of
 *           its own calls it itself.
 * \~korean  @brief 레지스터 없이 기록을 쓴다.
 *           기존 기록이 있을 때는 위와 같은 규칙을 따른다. cause와 code는 KW_CRASH_*와 그에 해당하는 값이다. thread는 NULL이어도
 *           된다. name이 NULL이면 스레드 이름을 쓴다. aux0와 aux1은 기록의 aux[] 워드다. 폴트 핸들러를 포함해 어떤 실행
 *           문맥에서도 호출할 수 있으며 커널 잠금을 잡았거나 kw_diag_init() 전이어도 된다. 커널의 weak kw_fatal_hook(), 감시
 *           기능, kw_recovery_panic()에서 호출한다. kw_fatal_hook()을 직접 구현한 앱은 이 함수도 직접 호출한다.
 */
void kw_crash_capture(uint32_t cause, uint32_t code, const kw_thread_t *thread, const char *name,
                      uint32_t aux0, uint32_t aux1);
/**
 * \~english @brief Notes the action (KW_RECOVER_*) in the record of this run and renews its CRC.
 *           KW_RECOVER_KILL and KW_RECOVER_UNLOAD mark the crash as survived: a later one may then replace the record. Without a
 *           record of this run, or on a core that did not write it while another core owns the area, nothing is noted; an action
 *           that ends the run (KW_RECOVER_RESET, KW_RECOVER_HALT) then counts the run as an abnormal start, once. With
 *           KW_RECOVER_RESET and KW_RECOVER_HALT it also waits, for a limited time, until no other core is in the middle of a
 *           record: a reset would leave none. Contexts as kw_crash_capture().
 * \~korean  @brief 이번 실행의 기록에 조치(KW_RECOVER_*)를 남기고 CRC를 갱신한다.
 *           KW_RECOVER_KILL과 KW_RECOVER_UNLOAD는 크래시 후 실행을 계속한 것으로 표시하므로 이후 크래시가 기록을 덮어쓸 수 있다.
 *           이번 실행의 기록이 없거나 다른 코어가 영역을 소유한 동안 기록을 쓰지 않은 코어에서 호출하면 조치를 남기지 않는다. 이
 *           경우 실행을 끝내는 조치(KW_RECOVER_RESET, KW_RECOVER_HALT)는 이번 실행을 비정상 부팅으로 한 번 센다.
 *           KW_RECOVER_RESET과 KW_RECOVER_HALT는 다른 코어가 기록을 쓰는 중이면 제한 시간 내에서 완료를 기다린다. 중간에 리셋하면
 *           기록이 남지 않기 때문이다. 호출 문맥은 kw_crash_capture()와 같다.
 */
void kw_crash_set_action(uint32_t action);
/**
 * \~english @brief The start of a run: brings the ledger up to date.
 *           abnormal_reset: the reset reason is watchdog or lock-up. A crash that was counted when it was captured is not counted
 *           twice; an abnormal reset without a record counts one; any other start sets the count to 0. A record that is found
 *           becomes one run older. Returns the count, 0..255. Boot, core 0, before another core runs; once, by kw_diag_init().
 * \~korean  @brief 실행을 시작할 때 집계 정보를 갱신한다.
 *           abnormal_reset은 리셋 원인이 watchdog 또는 lock-up인 경우다. 크래시를 기록할 때 이미 센 경우는 중복 집계하지 않는다.
 *           기록 없는 비정상 리셋은 한 번 세고 그 외 부팅은 횟수를 0으로 초기화한다. 기존 기록의 나이는 한 번 늘어난다. 0~255의
 *           횟수를 반환한다. 부팅 중 다른 코어가 실행되기 전 코어 0에서 kw_diag_init()이 한 번 호출한다.
 */
uint32_t kw_crash_boot(uint32_t abnormal_reset);
/**
 * \~english @brief Abnormal starts in a row as of now, 0..255.
 *           Any context.
 * \~korean  @brief 현재까지 연속 비정상 부팅 횟수로 범위는 0~255다.
 *           어떤 실행 문맥에서도 호출할 수 있다.
 */
uint32_t kw_crash_resets(void);
/**
 * \~english @brief The system works: the count becomes 0.
 *           The application calls it where it calls kw_update_confirm(). Any context.
 * \~korean  @brief 시스템이 정상 동작하므로 횟수를 0으로 초기화한다.
 *           앱에서 kw_update_confirm()을 호출하는 지점에 함께 넣는다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
void kw_crash_healthy(void);
#if KW_CFG_CRASH_SAVE               /* needs a partition labelled "crash" and KW_CFG_STORAGE
                                     * "crash"라는 레이블의 파티션과 KW_CFG_STORAGE가 필요하다. */
/**
 * \~english @brief Once the storage devices are ready: a record in RAM that is KW_CRASH_NEW is written to the partition and
 *           becomes KW_CRASH_SAVED when the copy is complete, so a reset during the write loses nothing.
 *           If RAM holds none, because power was lost, the saved one is read back, by way of KW_CFG_CRASH_SIZE bytes of the
 *           caller's stack; a crash meanwhile keeps its own record. The magic inside the copy says nothing. There is one copy. A
 *           loss of power between the start of the erase and the end of the write leaves no record at all: the new one was in
 *           RAM, the old one was to be replaced. An eMMC with KW_CFG_CRASH_SIZE=512 and KW_CFG_EMMC_RELIABLE=1 keeps the old or
 *           gets the new. KW_OK, also when there was nothing to do; KW_EINVAL: KW_CFG_CRASH_SIZE is no multiple of the
 *           partition's unit; KW_ENOSPC: the record in RAM comes from an image with a larger KW_CFG_CRASH_SIZE, it stays there
 *           and the partition as it is; else the result of the partition call. Thread; blocks for an erase and a write.
 * \~korean  @brief 저장 장치가 준비되면 RAM의 KW_CRASH_NEW 기록을 파티션에 쓴다.
 *           복사가 끝나야 KW_CRASH_SAVED로 바꾸므로 쓰는 중 리셋돼도 기록을 잃지 않는다. 정전으로 RAM에 기록이 없으면 호출자의
 *           스택 KW_CFG_CRASH_SIZE바이트를 거쳐 저장된 기록을 다시 읽는다. 이때 크래시가 나면 새 크래시 기록을 유지한다. 사본
 *           안의 magic은 의미가 없다. 사본은 하나뿐이다. 지우기 시작부터 쓰기 완료 사이에 전원이 끊기면 새 기록은 RAM에 있었고
 *           기존 기록은 교체 중이므로 아무 기록도 남지 않는다. KW_CFG_CRASH_SIZE=512, KW_CFG_EMMC_RELIABLE=1인 eMMC에서는 이전
 *           기록이나 새 기록 중 하나가 남는다. 할 일이 없어도 KW_OK다. KW_CFG_CRASH_SIZE가 파티션 단위의 배수가 아니면
 *           KW_EINVAL이다. RAM의 기록을 만든 이미지의 KW_CFG_CRASH_SIZE가 더 크면 KW_ENOSPC이고 RAM 기록과 파티션을 그대로 둔다.
 *           그 외에는 파티션 함수의 결과를 반환한다. 스레드에서 호출하며 지우기와 쓰기 동안 블록한다.
 */
int kw_crash_sync(void);
#endif

#else   /* only what an application calls in its normal course; whoever writes records has decided to have the option
         * 앱의 평상시 호출만 제공한다. 기록을 쓰는 쪽은 이 옵션을 사용하기로 한 경우다. */
static inline const struct kw_crash_head *kw_crash_get(uint32_t *size) { (void)size; return NULL; }
static inline int kw_crash_clear(void) { return KW_OK; }
static inline uint32_t kw_crash_resets(void) { return 0u; }
static inline void kw_crash_healthy(void) { }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_CRASH_H / KW_CRASH_H 헤더 가드 끝. */

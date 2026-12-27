/**
 * @file
 * \~english @brief kw-rtos: firmware update in the field.
 *           Component boot, KW_CFG_UPDATE=1.
 *
 *           A board has two slots for the firmware (3 and 4) and two for its loader, the BL1 (1 and 2): partitions of the
 *           devicetree with the number kw,index, all on one storage device, at the places that the boot contract fixes; the
 *           compiler checks that. The updater writes an image file (IMAGE.img, scripts/kwimg.py) into the slot that the system
 *           does not run from. The way of an update, every step a call of the application:
 *
 *               kw_update_init()                          at every start, once the storage device is ready
 *               kw_update_begin(), _write()..., _finish()     the image lies in the other slot, marked for one trial
 *               kw_update_trial(slot, seconds)            right behind it: resets; the new image is started on trial, under a
 *               watchdog
 *               kw_update_init(), kw_update_result()      in the new image: KW_UPD_R_TRIAL; now it tests itself
 *               kw_update_confirm()                       it is accepted. Without this every later reset starts the old image,
 *                                                         whose kw_update_result() is KW_UPD_R_RETURNED
 *
 *           Behind a BL1 an installed firmware is armed: the next reset of any cause starts it on trial, also without
 *           kw_update_trial(), and then without its seconds. So call kw_update_trial() at once, or take the installation back
 *           with kw_update_revoke(). A BL1, and a firmware that the ROM loads, starts through kw_update_trial() only, as long as
 *           the pair has a confirmed image.
 *
 *           "Once" below is the number of trial starts of a common BL1. One that was built for N > 1 of them starts the image N
 *           times before the old one comes back, the later times without the seconds of kw_update_trial().
 *
 *           A device whose firmware carries no confirm word from the factory starts it as KW_UPD_R_LAST_RESORT. That firmware
 *           confirms itself in the same way: until it has, updates are refused, and there is nothing to come back to.
 *
 *           Confirm first, then start what feeds a watchdog: one that runs in a trial start is the deadline of the trial. The
 *           power may fail at any point: the running slot is never written, but for its confirm word.
 *
 *           The slots are closed for writing (KW_PART_GUARDED, kw/guard.h). Every call below that writes opens the one slot that
 *           it has chosen and closes it before it returns, also with an error. Nobody else has to open one; who does finds all
 *           four closed behind a call of the updater.
 *
 *           Write protection of a flash chip is never changed here. An application that protects the slots opens the range
 *           (kw_flash_protect() with KW_FLASH_PROT_VOLATILE) before kw_update_begin(), kw_update_trial(), kw_update_revoke() and,
 *           after the restart, before kw_update_init() and kw_update_confirm(), and closes it afterwards.
 *
 *           Context of all functions, where nothing else is said: thread. They block for as long as the storage device needs:
 *           erasing a slot of a NOR flash takes seconds. Calls of several threads wait for each other. Results that every call
 *           may give besides its own: KW_ENODEV if kw_update_init() has not returned KW_OK yet, if the board does not have the
 *           slot, or if the storage device is not ready; and any other error of the storage device, unchanged.
 * \~korean  @brief kw-rtos에서 현장 펌웨어 업데이트를 처리한다.
 *           boot 컴포넌트에서 KW_CFG_UPDATE=1로 켠다. 보드에는 펌웨어 slot 2개(3, 4)와 로더인 BL1의 slot 2개(1, 2)가 있다. 모두
 *           한 저장 장치에서 부트 규약이 정한 위치에 놓이며 devicetree 파티션의 kw,index가 slot 번호다. 컴파일러가 이 조건을
 *           검사한다. 업데이터는 현재 시스템이 실행되지 않는 쪽 slot에 이미지 파일(IMAGE.img, scripts/kwimg.py)을 쓴다. 앱은 다음
 *           순서로 호출한다. 부팅할 때마다 저장 장치가 준비되면 kw_update_init()을 호출한다. kw_update_begin(), _write() 반복,
 *           _finish()를 거치면 반대편 slot에 이미지가 들어가고 한 번 시험 부팅하도록 표시된다. 바로 kw_update_trial(slot,
 *           seconds)을 호출하면 리셋되고 watchdog을 켠 채 새 이미지로 시험 부팅한다. 새 이미지에서 kw_update_init(),
 *           kw_update_result()를 호출하면 KW_UPD_R_TRIAL이 나온다. 이때 자체 검사를 하고 kw_update_confirm()으로 확정한다.
 *           확정하지 않으면 이후 리셋 때마다 이전 이미지로 부팅하고, 그 이미지의 kw_update_result()는 KW_UPD_R_RETURNED를
 *           반환한다. BL1이 펌웨어를 부팅하는 경우 설치가 끝나면 이미 시험 부팅이 예약된 상태다. 리셋 원인에 관계없이 다음 리셋
 *           때 시험 부팅한다. kw_update_trial()을 호출하지 않아도 되지만 이때는 지정한 제한 시간도 적용되지 않는다. 그러니 즉시
 *           kw_update_trial()을 호출하거나 kw_update_revoke()로 설치를 취소한다. BL1 자체나 ROM이 로드하는 펌웨어는 해당 쌍에
 *           확정된 이미지가 있는 한 kw_update_trial()을 통해서만 시험 부팅한다. 아래에서 ‘한 번’은 일반적인 BL1의 시험 부팅
 *           횟수다. N > 1회로 빌드한 BL1은 N번 시험한 다음 이전 이미지로 돌아간다. 두 번째부터는 kw_update_trial()의 제한 시간이
 *           적용되지 않는다. 출고 시 펌웨어에 확정 워드가 없으면 KW_UPD_R_LAST_RESORT로 부팅한다. 이 펌웨어도 같은 방법으로
 *           자신을 확정한다. 그전에는 업데이트할 수 없고 돌아갈 이미지도 없다. 먼저 확정한 뒤 watchdog을 갱신하는 코드를
 *           시작한다. 시험 부팅 중 실행 중인 watchdog은 시험 기한을 정한다. 어느 시점에 전원이 끊겨도 된다. 실행 중인 slot에는
 *           확정 워드만 쓴다. 모든 slot은 쓰기가 잠겨 있다(KW_PART_GUARDED, kw/guard.h). 아래 함수 중 쓰기를 하는 함수는 선택한
 *           slot 하나만 열며 오류가 나도 반환 전에 닫는다. 다른 코드에서 slot을 열 필요가 없다. 따로 열어도 업데이터를 호출하고
 *           나면 4개가 모두 닫힌다. 플래시 칩의 쓰기 보호는 여기서 바꾸지 않는다. slot을 보호하는 앱은 kw_update_begin(),
 *           kw_update_trial(), kw_update_revoke() 호출 전과 재부팅 후 kw_update_init(), kw_update_confirm() 호출 전에
 *           kw_flash_protect()에 KW_FLASH_PROT_VOLATILE을 지정해 해당 구간을 열고, 호출 후 다시 닫는다. 따로 설명이 없으면 모든
 *           함수는 스레드에서 호출한다. 저장 장치 작업이 끝날 때까지 대기하며 NOR 플래시의 slot을 지우는 데는 몇 초가 걸린다.
 *           여러 스레드가 호출하면 서로 기다린다. 모든 함수는 각 함수의 반환값 외에도 다음 오류를 반환할 수 있다.
 *           kw_update_init()이 아직 KW_OK를 반환하지 않았거나 보드에 해당 slot이 없거나 저장 장치가 준비되지 않았으면
 *           KW_ENODEV다. 다른 저장 장치 오류는 그대로 반환한다.
 */
#ifndef KW_UPDATE_H
#define KW_UPDATE_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/partition.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Types of an image, as in its header.
 * \~korean  @brief 이미지 헤더에 기록된 이미지 종류다.
 */
#define KW_UPDATE_BL1      1u
#define KW_UPDATE_FIRMWARE 2u

/**
 * \~english @brief kw_update_slot.state: what a slot holds.
 * \~korean  @brief kw_update_slot.state는 slot에 무엇이 들어 있는지 나타낸다.
 */
enum kw_update_state {
    KW_UPD_EMPTY,       /**<
         * \~english @brief the first block is all 0x00 or all 0xFF
         * \~korean  @brief 첫 블록 전체가 0x00 또는 0xFF다.
         */
    KW_UPD_INVALID,     /**<
         * \~english @brief no loader of this device would start it: see reject
         * \~korean  @brief 이 장치의 어떤 로더도 부팅할 수 없다.
         *           reject를 확인한다.
         */
    KW_UPD_NEW,         /**<
         * \~english @brief usable, without a mark: a tool has placed it, or nothing can try it (kw_update_finish()).
         *           Nothing starts it by itself while the pair has a confirmed image. Without one the next reset starts the
         *           highest version, this one too, as last resort
         * \~korean  @brief 사용할 수 있지만 표시가 없다.
         *           도구로 설치했거나 시험 부팅할 수 없는 경우다(kw_update_finish()). 해당 쌍에 확정된 이미지가 있으면 자동으로
         *           부팅하지 않는다. 없으면 이 이미지도 후보에 넣어 다음 리셋 때 가장 높은 버전으로 최후 수단 부팅을 한다.
         */
    KW_UPD_PENDING,     /**<
         * \~english @brief marked for a trial, and none is recorded yet: what kw_update_finish() leaves.
         *           A BL1 tries a firmware in this state at the next reset
         * \~korean  @brief 시험 부팅 표시가 있고 아직 시험 기록이 없다.
         *           kw_update_finish()가 남기는 상태다. BL1은 다음 리셋 때 이 상태의 펌웨어를 시험 부팅한다.
         */
    KW_UPD_TRIED,       /**<
         * \~english @brief a trial has started and has not ended with a confirmation.
         *           It gets no other one: install it again
         * \~korean  @brief 시험 부팅을 시작했으나 확정하지 않았다.
         *           다시 시험하려면 재설치해야 한다.
         */
    KW_UPD_CONFIRMED    /**<
         * \~english @brief ran and was accepted
         * \~korean  @brief 실행 후 확정했다.
         */
};

/**
 * \~english @brief One slot as it is on the medium: 24 bytes.
 * \~korean  @brief 매체에 저장된 slot 하나의 상태다.
 *           크기는 24바이트다.
 */
struct kw_update_slot {
    uint8_t  slot;          /**<
         * \~english @brief 1 to 4
         * \~korean  @brief 1부터 4까지다.
         */
    uint8_t  type;          /**<
         * \~english @brief KW_UPDATE_*, from the header; 0: no intact header
         * \~korean  @brief 헤더의 KW_UPDATE_* 값이다.
         *           정상 헤더가 없으면 0이다.
         */
    uint8_t  state;         /**<
         * \~english @brief enum kw_update_state
         * \~korean  @brief enum kw_update_state 값이다.
         */
    uint8_t  reject;        /**<
         * \~english @brief KW_UPD_INVALID: which check failed, a code of the boot contract, 2.3 (0x10: the header cannot be read;
         *           0x11 to 0x1B: what it says).
         *           KW_UPD_NEW with 0x10: the state record cannot be read, so nobody knows whether the image was confirmed or has
         *           had its trial. Else 0
         * \~korean  @brief KW_UPD_INVALID이면 부트 규약 2.3의 코드로 실패한 검사를 나타낸다.
         *           0x10은 헤더 읽기 실패, 0x11부터 0x1B까지는 헤더 내용에 따른 코드다. 상태가 KW_UPD_NEW이고 코드가 0x10이면
         *           상태 레코드를 읽을 수 없어 이미지가 확정됐는지, 이미 시험 부팅했는지 알 수 없다. 그 외에는 0이다.
         */
    uint8_t  running;       /**<
         * \~english @brief 1: this start came from the slot
         * \~korean  @brief 이번에 이 slot에서 부팅했으면 1이다.
         */
    uint8_t  tried;         /**<
         * \~english @brief trial starts that were recorded, 0 to 4
         * \~korean  @brief 기록된 시험 부팅 횟수로 0부터 4까지다.
         */
    uint8_t  pad[2];
    uint32_t version;       /**<
         * \~english @brief the four below: from the header, 0 without an intact one
         * \~korean  @brief 아래 네 값은 헤더에서 읽는다.
         *           정상 헤더가 없으면 0이다.
         */
    uint32_t payload_size;  /**<
         * \~english @brief bytes
         * \~korean  @brief 바이트 수
         */
    uint32_t hdr_crc;       /**<
         * \~english @brief tells two images of the same version apart
         * \~korean  @brief 버전이 같은 두 이미지를 구별한다.
         */
    uint32_t rollback;      /**<
         * \~english @brief anti-rollback level
         * \~korean  @brief 롤백 방지 수준이다.
         */
};

/**
 * \~english @brief What this start was.
 * \~korean  @brief 이번 부팅의 결과다.
 */
enum kw_update_result {
    KW_UPD_R_NONE,          /**<
         * \~english @brief a start like any other
         * \~korean  @brief 일반 부팅이다.
         */
    KW_UPD_R_TRIAL,         /**<
         * \~english @brief the first start of a new firmware or a new BL1: test, then kw_update_confirm().
         *           Behind a BL1 also without a call of kw_update_trial(): a reset came behind kw_update_finish()
         * \~korean  @brief 새 펌웨어나 새 BL1의 첫 부팅이다.
         *           검사 후 kw_update_confirm()을 호출한다. BL1이 펌웨어를 로드하면 kw_update_trial()을 호출하지 않아도
         *           kw_update_finish() 후 리셋으로 이 상태가 될 수 있다.
         */
    KW_UPD_R_LAST_RESORT,   /**<
         * \~english @brief a running image is not confirmed and was started because there is no confirmed one: as above
         * \~korean  @brief 확정된 이미지가 없어 미확정 이미지로 부팅했다.
         *           위와 같이 처리한다.
         */
    KW_UPD_R_RETURNED       /**<
         * \~english @brief kw_update_trial() was called before the last reset, and the new image did not start or did not confirm
         *           itself.
         *           Its slot is KW_UPD_TRIED now (KW_UPD_INVALID with tried > 0, if this firmware would refuse an image that a
         *           loader has tried). Not reported without such a slot: then the reset came just behind the confirm word. A
         *           trial that a BL1 began by itself, or one that ended with a loss of power, shows in the state of its slot only
         * \~korean  @brief 직전 리셋 전에 kw_update_trial()을 호출했으나 새 이미지가 부팅되지 않았거나 자신을 확정하지 않았다.
         *           해당 slot은 이제 KW_UPD_TRIED다. 로더가 시험한 이미지를 현재 펌웨어가 거부하는 경우에는 KW_UPD_INVALID이고
         *           tried > 0이다. 이런 slot이 없으면 확정 워드를 쓴 직후 리셋된 것이므로 이 결과를 보고하지 않는다. BL1이
         *           자체적으로 시작한 시험이나 정전으로 끝난 시험은 slot 상태에서만 확인할 수 있다.
         */
};

/**
 * \~english @brief Flags of kw_update_begin().
 * \~korean  @brief kw_update_begin()의 플래그다.
 */
#define KW_UPDATE_F_DOWNGRADE 0x01u     /**<
     * \~english @brief accept a version that is not above the running one.
     *           The confirmation of that image destroys the header of the other one if that would win at the next reset
     * \~korean  @brief 실행 중인 버전 이하도 허용한다.
     *           이 이미지를 확정할 때 다음 리셋에서 다른 이미지가 먼저 선택될 조건이면 그쪽 헤더를 무효화한다.
     */
#define KW_UPDATE_F_FORCE     0x02u     /**<
     * \~english @brief write although the running slot is not confirmed; never into the last confirmed slot of a pair.
     *           DANGER: without a confirmed image in the pair there is no way back. The next reset, whatever its cause, starts
     *           the new image without a watchdog (the ROM: if its version is the higher one), and every reset after a trial that
     *           failed starts the higher version again. Where the running image works, call kw_update_confirm() instead
     * \~korean  @brief 실행 중인 slot이 미확정이어도 쓴다.
     *           단, 해당 쌍의 마지막 확정 slot에는 절대 쓰지 않는다. 주의할 점은 쌍에 확정된 이미지가 없으면 돌아갈 수 없다는
     *           것이다. 원인에 관계없이 다음 리셋 때 watchdog 없이 새 이미지로 부팅한다. ROM은 새 버전이 더 높을 때만 이렇게
     *           한다. 시험 실패 후에는 리셋할 때마다 더 높은 버전으로 다시 부팅한다. 현재 이미지가 정상이라면
     *           kw_update_confirm()을 호출한다.
     */
#define KW_UPDATE_F_CONFIRMED 0x04u     /**<
     * \~english @brief the image is confirmed in advance, without a trial and without a way back: for a chip with
     *           KW_CFG_BOOT_NO_RETAINED_RAM=1 and an image that the ROM loads (a BL1; a firmware when no BL1 runs).
     *           Not together with KW_UPDATE_F_DOWNGRADE
     * \~korean  @brief 시험 없이 미리 이미지를 확정하므로 되돌릴 수 없다.
     *           KW_CFG_BOOT_NO_RETAINED_RAM=1인 칩에서 ROM이 로드하는 이미지에 쓴다. BL1 또는 BL1을 실행하지 않을 때의 펌웨어가
     *           해당한다. KW_UPDATE_F_DOWNGRADE와 함께 쓸 수 없다.
     */

/**
 * \~english @brief One update at work: 660 bytes, supplied by the caller (static, not on a small stack), valid from
 *           kw_update_begin() to the end of the update.
 * \~korean  @brief 진행 중인 업데이트 하나에 쓰는 660바이트 구조체다.
 *           호출자가 정적 메모리에 마련하며 작은 스택에는 두지 않는다. kw_update_begin()부터 업데이트 종료까지 유효해야 한다.
 */
struct kw_update {
    const struct kw_partition *part;    /**<
         * \~english @brief private, like all that carries no remark
         * \~korean  @brief 설명이 없는 다른 멤버와 마찬가지로 내부용이다.
         */
    uint32_t pos;                       /**<
         * \~english @brief read only: bytes of the image file that were taken
         * \~korean  @brief 읽기 전용이다.
         *           지금까지 받은 이미지 파일의 바이트 수다.
         */
    uint32_t total;                     /**<
         * \~english @brief read only: bytes of the image file, 0 until the first 512 are there
         * \~korean  @brief 읽기 전용이다.
         *           이미지 파일의 전체 바이트 수이며 첫 512바이트를 받기 전에는 0이다.
         */
    uint32_t flags;
    uint8_t  slot;                      /**<
         * \~english @brief read only: the slot that is written
         * \~korean  @brief 읽기 전용이다.
         *           쓰는 중인 slot이다.
         */
    uint8_t  type;
    uint8_t  reject;                    /**<
         * \~english @brief read only: after KW_ENOEXEC of kw_update_write() the check that failed, as in struct kw_update_slot
         * \~korean  @brief 읽기 전용이다.
         *           kw_update_write()가 KW_ENOEXEC를 반환하면 struct kw_update_slot과 같은 방식으로 실패한 검사를 표시한다.
         */
    uint8_t  pad;
    uint8_t  head[128];                 /**<
         * \~english @brief the header, held back until kw_update_finish()
         * \~korean  @brief kw_update_finish()까지 쓰지 않고 보관하는 헤더다.
         */
    uint8_t  buf[512];                  /**<
         * \~english @brief the block of the file that is being collected
         * \~korean  @brief 현재 데이터를 모으고 있는 파일 블록이다.
         */
};

/**
 * \~english @brief Looks at how the system was started.
 *           If a trial came back, its slot is marked (KW_UPD_TRIED), so nobody repeats it by mistake. Call it at every start,
 *           before all other functions and after the storage device has become ready. As long as it has not returned KW_OK,
 *           nothing is remembered and it may be called again.
 *             KW_OK
 *             KW_ENODEV  no valid information block (kw_boot_info()); or it names a medium that this updater does not know
 *                        (another value than KW_BOOT_MEDIUM_*) or a slot that its pair does not have, so no slot could be
 *                        protected; or the storage device is not ready
 *             KW_EPROT   the slot of the trial that came back is write-protected and cannot be marked
 *             KW_EIO
 * \~korean  @brief 시스템이 어떻게 부팅됐는지 확인한다.
 *           시험 부팅에서 돌아왔으면 실수로 재시도하지 않도록 해당 slot에 KW_UPD_TRIED 표시를 남긴다. 부팅할 때마다 저장 장치가
 *           준비된 후 다른 함수를 호출하기 전에 호출한다. KW_OK를 반환하기 전까지는 상태를 기억하지 않으므로 다시 호출해도 된다.
 *           KW_OK는 성공이다. kw_boot_info()에 유효한 정보 블록이 없거나, 블록에 업데이터가 모르는 매체(KW_BOOT_MEDIUM_* 이외의
 *           값)나 해당 쌍에 없는 slot이 적혀 있어 slot을 보호할 수 없거나, 저장 장치가 준비되지 않았으면 KW_ENODEV다. 돌아온 시험
 *           부팅의 slot이 쓰기 보호돼 표시할 수 없으면 KW_EPROT다. KW_EIO도 반환할 수 있다.
 */
int kw_update_init(void);

/**
 * \~english @brief Reads the state of slot 1 to 4 from the medium into *out.
 *           A slot that cannot be read (KW_EIO of the device) is no error: it has reject 0x10, and is KW_UPD_INVALID if that is
 *           the header, KW_UPD_NEW if it is the state record behind a good header.
 *             KW_OK
 *             KW_EINVAL  no such number, or out NULL
 * \~korean  @brief 지정한 slot(1~4)의 상태를 매체에서 읽어 *out에 넣는다.
 *           slot을 읽지 못해도(장치의 KW_EIO) 호출 오류는 아니다. reject는 0x10이고, 헤더를 읽지 못하면 KW_UPD_INVALID, 정상 헤더
 *           뒤의 상태 레코드를 읽지 못하면 KW_UPD_NEW다. 성공하면 KW_OK, 없는 번호이거나 out이 NULL이면 KW_EINVAL이다.
 */
int kw_update_slot(uint32_t slot, struct kw_update_slot *out);

/**
 * \~english @brief What this start was: KW_UPD_R_*.
 *           KW_UPD_R_NONE before kw_update_init() has returned KW_OK. Any context.
 * \~korean  @brief 이번 부팅 결과인 KW_UPD_R_* 값을 반환한다.
 *           kw_update_init()이 KW_OK를 반환하기 전에는 KW_UPD_R_NONE이다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
enum kw_update_result kw_update_result(void);

/**
 * \~english @brief Prepares writing an image of `type` (KW_UPDATE_*) into the slot of its pair that the system does not run from.
 *           If it runs from none, because it was started by stream or from another medium: into the slot that is not confirmed,
 *           else into the one with the lower version. A slot that cannot be read counts as confirmed. Nothing on the medium
 *           changes yet. flags: KW_UPDATE_F_*.
 *             KW_OK      *u is the open update; there is one at a time
 *             KW_EINVAL  unknown type or flag; or the erase block of the flash does not divide 4096
 *             KW_EPERM   the running slot is not confirmed (without KW_UPDATE_F_FORCE); the target is the last confirmed slot of
 *                        its pair; the partition or its device is read-only; or KW_UPDATE_F_CONFIRMED is not allowed here
 *             KW_EBUSY   an update is open already (see kw_update_abort(NULL) if its holder is gone), or a slot of the other pair
 *                        waits for its trial (KW_UPD_PENDING), which begins with its kw_update_finish(), or runs on trial: try,
 *                        confirm or revoke that one first
 *             KW_EPROT   a byte of the slot is write-protected in the flash chip
 *             KW_EIO     the target cannot be read and may hold the last confirmed image of its pair
 * \~korean  @brief `type`(KW_UPDATE_*)에 해당하는 두 slot 중 시스템이 실행되지 않는 쪽에 이미지를 쓸 준비를 한다.
 *           스트림이나 다른 매체에서 부팅해 두 slot 모두 사용하지 않는다면 미확정 slot을 고르고, 그렇지 않으면 버전이 낮은 쪽을
 *           고른다. 읽을 수 없는 slot은 확정된 것으로 본다. 아직 매체는 변경하지 않는다. flags에는 KW_UPDATE_F_*를 쓴다.
 *           KW_OK이면 *u가 열린 업데이트이며 한 번에 하나만 열 수 있다. 알 수 없는 종류나 플래그를 지정했거나 플래시 지우기 블록
 *           크기로 4096을 나눠떨어지게 할 수 없으면 KW_EINVAL이다. KW_UPDATE_F_FORCE 없이 미확정 slot에서 실행 중이거나 대상이
 *           해당 쌍의 마지막 확정 slot이거나 파티션이나 장치가 읽기 전용이거나 여기서 KW_UPDATE_F_CONFIRMED를 허용하지 않으면
 *           KW_EPERM이다. 이미 업데이트가 열려 있거나(소유자가 사라졌으면 kw_update_abort(NULL) 참조), 다른 쌍의 slot이
 *           kw_update_finish() 이후 시험 대기 중(KW_UPD_PENDING)이거나 시험 실행 중이면 KW_EBUSY다. 먼저 그쪽을 시험, 확정 또는
 *           취소한다. 플래시 칩에서 slot의 한 바이트라도 쓰기 보호돼 있으면 KW_EPROT다. 대상을 읽을 수 없어 해당 쌍의 마지막 확정
 *           이미지를 담고 있을 가능성이 있으면 KW_EIO다.
 */
int kw_update_begin(struct kw_update *u, uint32_t type, uint32_t flags);

/**
 * \~english @brief Takes the next `len` bytes of the image file, in pieces of any size.
 *           With byte 512 the header is checked: everything that a loader of this device would refuse is refused here. An error
 *           up to this point leaves the slot as it was. Then the old header is destroyed and, on a NOR flash, the slot is erased
 *           as far as the image reaches: that one call takes seconds. Every later error leaves a slot without a header. Any error
 *           ends the update.
 *             KW_OK
 *             KW_ENOEXEC   the header is not good for this device, or is of another type than kw_update_begin() was told:
 *                          u->reject. Code 0x13 also for a header CRC with which an erased state record would read as
 *                          "confirmed", "trial" or "tried" (contract 2.5; scripts/kwimg.py makes none)
 *             KW_ENOSPC    the image is larger than the slot
 *             KW_EVERSION  the version is not above the running one of its pair (without KW_UPDATE_F_DOWNGRADE); the
 *                          anti-rollback level is too low; a firmware needs a higher BL1 than one of the BL1 slots holds
 *                          (kw_update_mirror_bl1()); or a BL1 is lower than a firmware in the slots needs it
 *             KW_EINVAL    more bytes than the header has announced; or *u is not the open update
 *             KW_EPROT, KW_EIO
 * \~korean  @brief 이미지 파일의 다음 `len`바이트를 받는다.
 *           조각 크기는 자유다. 512번째 바이트가 들어오면 헤더를 검사해 이 장치의 로더가 거부할 이미지를 모두 거부한다. 여기까지
 *           발생하는 오류는 slot을 변경하지 않는다. 그다음 기존 헤더를 무효화하고 NOR 플래시라면 이미지가 차지하는 범위까지
 *           slot을 지운다. 이 호출 한 번에 몇 초가 걸린다. 이후에 오류가 나면 slot에 헤더가 남지 않는다. 어떤 오류든 업데이트는
 *           종료된다. 성공하면 KW_OK다. 헤더가 이 장치에 맞지 않거나 kw_update_begin()에 알린 종류와 다르면 KW_ENOEXEC이며
 *           u->reject를 확인한다. 지운 상태 레코드가 헤더 CRC 때문에 "confirmed", "trial", "tried"로 읽히는 경우도 0x13이다(규약
 *           2.5, scripts/kwimg.py는 이런 CRC를 만들지 않는다). 이미지가 slot보다 크면 KW_ENOSPC다. KW_UPDATE_F_DOWNGRADE 없이
 *           해당 쌍에서 실행 중인 버전 이하이거나, 롤백 방지 수준이 너무 낮거나, 펌웨어가 BL1 slot 중 하나에 있는 것보다 높은
 *           BL1을 요구하거나(kw_update_mirror_bl1()), BL1이 slot의 펌웨어가 요구하는 버전보다 낮으면 KW_EVERSION이다. 헤더가 알린
 *           것보다 바이트를 더 받았거나 *u가 열린 업데이트가 아니면 KW_EINVAL이다. KW_EPROT와 KW_EIO도 반환할 수 있다.
 */
int kw_update_write(struct kw_update *u, const void *data, uint32_t len);

/**
 * \~english @brief The file is complete: reads the payload back, compares its CRC, writes the mark for a trial and, last of all,
 *           the header.
 *           So the power may fail at any point, and no image without its mark is left. The slot is KW_UPD_PENDING then, with
 *           KW_UPDATE_F_CONFIRMED it is KW_UPD_CONFIRMED. KW_UPD_NEW, without a mark, only if nothing can try the image: with
 *           KW_CFG_BOOT_NO_RETAINED_RAM=1 one that the ROM loads. Behind a BL1 the next reset starts a firmware on trial, see
 *           above. If no image of the pair is confirmed (KW_UPDATE_F_FORCE), the ROM may start it without kw_update_trial(), too.
 *           In any case the update is over; after an error the slot has no header, or the one it had if fewer than 512 bytes were
 *           taken.
 *             KW_OK
 *             KW_EINVAL  bytes are missing; or *u is not the open update
 *             KW_EIO     what the medium holds is not what the header says
 * \~korean  @brief 파일을 모두 받으면 페이로드를 다시 읽어 CRC를 비교하고 시험 표시를 쓴 다음 맨 마지막에 헤더를 쓴다.
 *           따라서 언제 전원이 끊겨도 표시 없는 이미지가 남지 않는다. slot은 KW_UPD_PENDING이 되며 KW_UPDATE_F_CONFIRMED를
 *           지정하면 KW_UPD_CONFIRMED가 된다. KW_CFG_BOOT_NO_RETAINED_RAM=1에서 ROM이 로드하는 이미지처럼 시험할 방법이 없을 때만
 *           표시 없이 KW_UPD_NEW가 된다. 위에서 설명한 대로 BL1이 펌웨어를 로드하면 다음 리셋 때 시험 부팅한다. 해당 쌍에 확정된
 *           이미지가 없으면(KW_UPDATE_F_FORCE) ROM도 kw_update_trial() 호출 없이 부팅할 수 있다. 어느 경우든 업데이트는 끝난다.
 *           오류가 나면 slot에 헤더가 없고, 받은 데이터가 512바이트 미만이면 기존 헤더가 남는다. 성공하면 KW_OK, 바이트가
 *           모자라거나 *u가 열린 업데이트가 아니면 KW_EINVAL, 매체 내용이 헤더와 다르면 KW_EIO다.
 */
int kw_update_finish(struct kw_update *u);

/**
 * \~english @brief Gives up the open update.
 *           The slot has no header then, or the one it had if fewer than 512 bytes were taken. Without effect if *u is not the
 *           open update. u NULL: gives up the open update whoever holds it. For an application whose policy ends threads
 *           (KW_RECOVER_KILL): the thread that held the update is gone, and nobody else has its pointer. A holder that is still
 *           alive gets KW_EINVAL from its next call.
 * \~korean  @brief 열린 업데이트를 포기한다.
 *           slot에는 헤더가 남지 않으며, 받은 데이터가 512바이트 미만이면 기존 헤더가 남는다. *u가 열린 업데이트가 아니면 아무
 *           일도 하지 않는다. u가 NULL이면 소유자와 관계없이 열린 업데이트를 포기한다. KW_RECOVER_KILL 정책으로 업데이트를 소유한
 *           스레드가 종료돼 다른 코드에 그 포인터가 없을 때 앱에서 쓴다. 소유자가 아직 살아 있다면 다음 호출에서 KW_EINVAL을
 *           받는다.
 */
void kw_update_abort(struct kw_update *u);

/**
 * \~english @brief Asks for one start of the image in `slot` and resets.
 *           An installed image has its mark already, and nothing is written to the medium; one in the state KW_UPD_NEW gets it
 *           here. wdt_s: seconds of the watchdog that the loader starts with it, where the chip has one, 0 to 255; 0: none. They
 *           must cover the way to kw_update_confirm(). They are lost with the power: if it fails between the state on the medium
 *           and the reset, a BL1 tries the image at the next start without that watchdog, and an image that hangs then stands
 *           until the power is switched off and on. Returns only with an error:
 *             KW_EINVAL  slot outside 1 to 4, wdt_s above 255
 *             KW_ENOENT  no usable image in the slot
 *             KW_EPERM   the system runs from the slot; its image is confirmed or has had its trial (install it again); or the
 *                        ROM loads it and the chip cannot keep the request over a reset (KW_CFG_BOOT_NO_RETAINED_RAM); or the
 *                        partition is read-only
 *             KW_EBUSY   another slot waits for its trial or runs on trial (confirm, revoke or try that one first), or an update
 *                        is open
 *             KW_EPROT   the first 4 KiB of the slot are write-protected
 *             KW_EIO     the mark could not be written; or the state record of the slot cannot be read: the image may have had
 *                        its trial, install it again
 * \~korean  @brief `slot`의 이미지로 한 번 부팅하도록 요청하고 리셋한다.
 *           설치한 이미지에는 이미 시험 부팅 표시가 있어 매체에 아무것도 쓰지 않는다. KW_UPD_NEW 상태면 여기서 표시한다. wdt_s는
 *           칩에 watchdog이 있을 때 로더가 이미지와 함께 시작할 watchdog의 제한 시간이다. 0부터 255까지 초 단위로 지정하며 0이면
 *           사용하지 않는다. kw_update_confirm()을 호출할 때까지 충분한 시간을 줘야 한다. 전원이 끊기면 이 설정은 사라진다.
 *           매체에 상태를 쓴 뒤 리셋 전에 전원이 끊기면 다음 부팅 때 BL1이 이 watchdog 없이 이미지를 시험 부팅한다. 이때 이미지가
 *           멈추면 전원을 껐다 켤 때까지 그대로 멈춰 있다. 오류가 있을 때만 반환한다. slot이 1~4 범위를 벗어나거나 wdt_s가
 *           255보다 크면 KW_EINVAL이다. slot에 사용 가능한 이미지가 없으면 KW_ENOENT다. 시스템이 해당 slot에서 실행 중이거나
 *           파티션이 읽기 전용이면 KW_EPERM이다. ROM이 로드하는 이미지인데 칩이 리셋 후 요청을 유지하지
 *           못해도(KW_CFG_BOOT_NO_RETAINED_RAM) 같은 오류다. 확정했거나 이미 시험 부팅한 이미지도 같은 오류를 반환하므로 다시
 *           설치한다. 다른 slot이 시험 부팅 대기 중이거나 시험 실행 중이면 KW_EBUSY다. 먼저 그쪽을 확정, 취소 또는 시험한다.
 *           업데이트가 열려 있어도 같은 오류다. slot의 첫 4 KiB가 쓰기 보호돼 있으면 KW_EPROT다. 표시를 쓰지 못하거나 slot의 상태
 *           레코드를 읽지 못하면 KW_EIO다. 후자는 이미 시험 부팅했을 수 있으므로 이미지를 다시 설치한다.
 */
int kw_update_trial(uint32_t slot, uint32_t wdt_s);

/**
 * \~english @brief Accepts what runs, the BL1 first, then the firmware, as far as they were started from the slots of this board.
 *           Ends the state kw_boot_trial_pending(), raises the anti-rollback floors (KW_CFG_BOOT_ROLLBACK), and destroys the
 *           header of the other slot of a pair if its image is confirmed and would win over the one just accepted; not in a start
 *           that found the running image confirmed. A state record that a power cut has left unreadable is written anew. It may
 *           be repeated; what is done is not written again.
 *             KW_OK      also if nothing was left to do
 *             KW_EPERM   the BL1 is not confirmed and its partition is read-only. The firmware is confirmed all the same
 *             KW_EPROT   the first 4 KiB of a running slot that is to be confirmed are write-protected: nothing was changed. Or
 *                        those of the other slot whose header has to go: the running image is confirmed; open the range and
 *                        repeat the call
 *             KW_EIO     a word could not be written, or the medium no longer holds what runs. Of a running slot only header and
 *                        state are looked at, not whether this image would take it for its own: a loader has started it
 * \~korean  @brief 이 보드의 slot에서 부팅해 실행 중인 이미지를 BL1, 펌웨어 순으로 확정한다.
 *           kw_boot_trial_pending() 상태를 끝내고 롤백 방지 하한을 높인다(KW_CFG_BOOT_ROLLBACK). 같은 쌍의 다른 slot에 확정된
 *           이미지가 있고 방금 확정한 이미지보다 먼저 선택될 경우 그쪽 헤더를 무효화한다. 이번 부팅 때 실행 이미지가 이미 확정된
 *           상태였다면 헤더를 무효화하지 않는다. 정전으로 읽을 수 없게 된 상태 레코드는 새로 쓴다. 반복 호출해도 이미 처리한
 *           내용은 다시 쓰지 않는다. 할 일이 없어도 KW_OK다. BL1이 미확정이고 해당 파티션이 읽기 전용이면 KW_EPERM이다. 그래도
 *           펌웨어는 확정한다. 확정할 이미지가 실행 중인 slot의 첫 4 KiB가 쓰기 보호돼 있으면 아무것도 변경하지 않고 KW_EPROT를
 *           반환한다. 헤더를 무효화할 다른 slot의 같은 구간이 쓰기 보호된 경우도 같은 오류다. 이때 실행 중인 이미지는
 *           확정됐으므로 해당 구간의 보호를 풀고 다시 호출한다. 워드를 쓰지 못했거나 매체에 실행 중인 이미지가 더는 없으면
 *           KW_EIO다. 실행 중인 slot은 로더가 이미 부팅했으므로 헤더와 상태만 확인한다. 실행 이미지가 그 slot을 자기 것으로
 *           판단할지는 검사하지 않는다.
 */
int kw_update_confirm(void);

/**
 * \~english @brief Destroys the header of a slot, so nothing starts it any more.
 *             KW_OK
 *             KW_EINVAL  no such number
 *             KW_EPERM   the system runs from the slot, it is the last confirmed one of its pair, or its partition is read-only
 *             KW_EBUSY   an update is open
 *             KW_EPROT   the first 4 KiB of the slot are write-protected
 *             KW_EIO     the slot cannot be read and may be the last confirmed one of its pair. Or its header is still there:
 *                        repeat the call
 * \~korean  @brief slot의 헤더를 무효화해 더는 부팅하지 못하게 한다.
 *           성공하면 KW_OK, 없는 번호면 KW_EINVAL이다. 실행 중인 slot이거나 해당 쌍에서 마지막으로 남은 확정 slot이거나 파티션이
 *           읽기 전용이면 KW_EPERM이다. 업데이트가 열려 있으면 KW_EBUSY, slot의 첫 4 KiB가 쓰기 보호돼 있으면 KW_EPROT다. slot을
 *           읽지 못해 해당 쌍의 마지막 확정 slot일 수 있거나 헤더가 여전히 남아 있으면 KW_EIO다. 헤더가 남았다면 다시 호출한다.
 */
int kw_update_revoke(uint32_t slot);

/**
 * \~english @brief Copies the BL1 that runs into the other BL1 slot, confirmed: the step between the confirmation of a new BL1
 *           and a firmware that needs it.
 *           Needs about 250 bytes of stack beside those of the storage calls.
 *             KW_OK      also if that slot holds the same image already
 *             KW_EPERM   the system does not run a confirmed BL1 from a slot of this board, or the partition is read-only
 *             KW_EBUSY   an update is open
 *             KW_EPROT   a byte of the other slot is write-protected
 *             KW_EIO     the running slot has decayed or cannot be read: the other one is as it was. Or the copy is not good: it
 *                        has no header then
 * \~korean  @brief 실행 중인 BL1을 확정된 상태로 반대편 BL1 slot에 복사한다.
 *           새 BL1을 확정하고 그 버전을 요구하는 펌웨어를 설치하기 전에 하는 작업이다. 저장 장치 호출에 필요한 스택 외에 약
 *           250바이트를 더 쓴다. 이미 같은 이미지가 있어도 KW_OK다. 이 보드의 slot에서 확정된 BL1을 실행하고 있지 않거나 파티션이
 *           읽기 전용이면 KW_EPERM이다. 업데이트가 열려 있으면 KW_EBUSY, 반대편 slot에서 한 바이트라도 쓰기 보호돼 있으면
 *           KW_EPROT다. 실행 slot이 손상됐거나 읽지 못하면 KW_EIO이며 반대편은 그대로다. 복사본에 문제가 있어도 KW_EIO이며 이때
 *           복사본에는 헤더가 없다.
 */
int kw_update_mirror_bl1(void);

/**
 * \~english @brief Hook of the board: the board id of the board that this image runs on, against which the headers of new images
 *           are checked.
 *           0: unknown, an image for any board of the chip passes. The weak default is the id that the image was built with,
 *           KW_BOOT_BOARD_ID; an image for several boards replaces it, for example by reading a strap. Any context.
 * \~korean  @brief 이미지가 실행되는 보드의 ID를 알려 주는 보드 훅이다.
 *           새 이미지 헤더를 이 값과 대조한다. 0은 알 수 없다는 뜻으로 이 칩을 쓰는 모든 보드용 이미지가 통과한다. weak 기본
 *           구현은 이미지 빌드 시 지정한 KW_BOOT_BOARD_ID를 반환한다. 여러 보드를 지원하는 이미지는 스트랩을 읽는 등의 구현으로
 *           교체한다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
uint32_t kw_board_boot_id(void);

#if KW_CFG_BOOT_ROLLBACK
/**
 * \~english @brief Hooks of the chip for KW_CFG_BOOT_ROLLBACK=1: the anti-rollback floors, one per image type (KW_UPDATE_*), in
 *           cells that software cannot lower.
 *           No chip of this tree defines them, because none names such cells yet. Thread.
 * \~korean  @brief KW_CFG_BOOT_ROLLBACK=1일 때 쓰는 칩 훅이다.
 *           이미지 종류(KW_UPDATE_*)마다 롤백 방지 하한 하나를 소프트웨어로 낮출 수 없는 셀에 보관한다. 이 트리에는 아직 그런
 *           셀을 지정한 칩이 없어 훅을 정의한 칩도 없다. 스레드에서 호출한다.
 */
/**
 * \~english @brief The lowest level that is accepted for images of this type.
 * \~korean  @brief 이 종류의 이미지에서 허용하는 가장 낮은 수준이다.
 */
uint32_t kw_soc_rollback_get(uint32_t type);
/**
 * \~english @brief Raises that floor to `level`, which is above it.
 *           KW_OK or a negative code, which kw_update_confirm() returns.
 * \~korean  @brief 현재 하한보다 큰 `level`로 하한을 높인다.
 *           KW_OK 또는 음수 코드를 반환하고 kw_update_confirm()이 이를 그대로 반환한다.
 */
int kw_soc_rollback_raise(uint32_t type, uint32_t level);
#endif

#if KW_CFG_UPDATE_SHELL
struct kw_fs;

/**
 * \~english @brief Registers the shell commands boot (how the system was started) and update (every function above); doc/boot.md
 *           has their words.
 *           fs: the mounted file system (kw/kw_fs.h) that "update file" reads image files from; NULL, or an image without
 *           KW_CFG_FS: that word is refused. The commands work before kw_update_init() has returned KW_OK, too: they say
 *           KW_ENODEV. Once, in any order with kw_shell_init(). KW_OK; KW_EEXIST: another command has one of the names. Thread or
 *           boot.
 * \~korean  @brief 부팅 경로를 보여 주는 boot와 위의 모든 함수를 제공하는 update를 셸 명령으로 등록한다.
 *           명령 문법은 doc/boot.md에 있다. fs는 "update file"이 이미지 파일을 읽을 마운트된 파일 시스템이다(kw/kw_fs.h).
 *           NULL이거나 이미지에 KW_CFG_FS가 없으면 file을 거부한다. kw_update_init()이 KW_OK를 반환하기 전에도 명령은 동작하며
 *           KW_ENODEV를 알린다. kw_shell_init()과 순서에 관계없이 한 번 호출한다. 성공하면 KW_OK, 다른 명령이 둘 중 한 이름을
 *           쓰고 있으면 KW_EEXIST다. 스레드 또는 부팅 중에 호출한다.
 */
int kw_update_shell_init(struct kw_fs *fs);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_UPDATE_H / KW_UPDATE_H 헤더 가드 끝. */

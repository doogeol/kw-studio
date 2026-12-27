/**
 * @file
 * \~english @brief kw-rtos: what the firmware knows about its own start, and what it asks of the next one.
 *           Component boot, KW_CFG_BOOT=1.
 *
 *           The stage that ran before the firmware (the ROM of the chip, perhaps a loader) leaves an information block in the
 *           first bytes of data RAM (kw/boot_share.h). The reset code of core 0 calls kw_boot_init(), which checks the block and
 *           copies it to private RAM; every other function here answers from that copy.
 *
 *           A start without a valid block is normal: a debugger has loaded the image, or the chip has no such ROM. It means "no
 *           loader": kw_boot_info() returns NULL and core 0 works alone, because nobody has said where the other cores wait.
 *           KW_CFG_BOOT_REQUIRE_INFO=1 makes it fatal.
 *
 *           KW_CFG_BOOT=0 is for a chip that has no such ROM: every core starts in the image itself and waits in kw_arch_park.
 *           What then remains of this header are inline functions that say "no block, all cores", so that a caller needs no #if.
 *           kw_boot_trial_end(), kw_boot_request() and kw_boot_reset() are missing there: who calls them needs the block.
 * \~korean  @brief kw-rtos 펌웨어가 이번 부팅에 대해 아는 정보와 다음 부팅에 요청하는 내용이다.
 *           boot 컴포넌트에서 KW_CFG_BOOT=1로 켠다. 펌웨어보다 먼저 실행된 단계(칩 ROM, 경우에 따라 로더)가 데이터 RAM 맨 앞에
 *           정보 블록을 남긴다(kw/boot_share.h). 코어 0의 리셋 코드가 kw_boot_init()을 호출해 블록을 검사하고 전용 RAM에
 *           복사한다. 여기 있는 다른 함수는 모두 이 사본을 보고 답한다. 디버거로 이미지를 로드했거나 칩에 해당 ROM이 없으면
 *           유효한 블록 없이 부팅하는 것이 정상이다. 이때는 로더가 없는 것으로 보아 kw_boot_info()가 NULL을 반환한다. 다른 코어가
 *           어디서 기다리는지 알 수 없어 코어 0만 동작한다. KW_CFG_BOOT_REQUIRE_INFO=1이면 이를 치명적 오류로 처리한다.
 *           KW_CFG_BOOT=0은 해당 ROM이 없는 칩용이다. 모든 코어가 이미지 자체에서 시작해 `kw_arch_park`에서 기다린다. 이때
 *           헤더에는 블록이 없고 모든 코어를 쓸 수 있다고 답하는 인라인 함수만 남아 호출자에 #if가 필요 없다. 블록이 필요한
 *           kw_boot_trial_end(), kw_boot_request(), kw_boot_reset()은 제공하지 않는다.
 */
#ifndef KW_BOOT_H
#define KW_BOOT_H

#include <stddef.h>
#include <stdint.h>
#include <kw/boot_share.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>

#ifdef __cplusplus
extern "C" {
#endif

#if KW_CFG_BOOT
/**
 * \~english @brief Reads the shared block, once per start: checks version and CRC of the information block and copies it, takes
 *           the request bits that belong to the firmware and clears the request, so that each of its bits acts in one
 *           start only.
 *           KW_BOOT_REQ_TRIAL_SENT alone stays in RAM while this start is itself a trial: if the image never gets as far as to
 *           confirm, the image that runs next finds the bit. KW_OK; KW_ENOENT: no valid block. Ends in kw_fatal_hook(6) if a
 *           valid block names more cores than KW_BOOT_NUM_CPUS (the gates of the others would lie in RAM that this image uses for
 *           something else) or, on a board without a clock hook (KW_CFG_BOARD_CLOCK_INIT=0), a CPU clock other than
 *           KW_CFG_CPU_HZ. Boot, core 0: the reset code calls it when .bss is cleared, before kw_soc_early_init(). Nobody else
 *           does.
 * \~korean  @brief 부팅할 때마다 한 번 공유 블록을 읽는다.
 *           정보 블록의 버전과 CRC를 검사해 복사하고 펌웨어용 요청 비트를 가져온 뒤 요청을 지워 각 비트가 한 번의 부팅에만
 *           적용되게 한다. 이번 부팅 자체가 시험이면 KW_BOOT_REQ_TRIAL_SENT만 RAM에 남긴다. 이미지가 확정까지 도달하지 못하면
 *           다음에 실행할 이미지가 이 비트를 찾는다. 성공하면 KW_OK, 유효한 블록이 없으면 KW_ENOENT다. 유효한 블록이
 *           KW_BOOT_NUM_CPUS보다 많은 코어를 지정하면 다른 용도로 쓰는 RAM에 추가 코어의 게이트가 놓이므로 kw_fatal_hook(6)으로
 *           종료한다. 클록 훅이 없는 보드(KW_CFG_BOARD_CLOCK_INIT=0)에서 블록의 CPU 클록이 KW_CFG_CPU_HZ와 달라도 마찬가지다.
 *           부팅 중 코어 0의 리셋 코드만 .bss를 지운 뒤 kw_soc_early_init() 전에 호출한다.
 */
int kw_boot_init(void);

/**
 * \~english @brief What was started and how: the private copy of the information block, or NULL without a valid one.
 *           Any context.
 * \~korean  @brief 무엇을 어떻게 부팅했는지 담은 정보 블록의 전용 사본을 반환한다.
 *           유효한 블록이 없으면 NULL이다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
const struct kw_boot_info *kw_boot_info(void);

/**
 * \~english @brief Cores that kw_arch_start_secondaries() may release, core 0 included: the smaller one of what the block says
 *           and KW_CFG_NUM_CORES; 1 without a valid block.
 *           A further core of the chip stays where it waits: this image has neither a stack nor a place in the kernel for it. Any
 *           context.
 * \~korean  @brief kw_arch_start_secondaries()가 풀어 줄 수 있는 코어 수로 코어 0도 포함한다.
 *           블록에 기록된 수와 KW_CFG_NUM_CORES 중 작은 값이며 유효한 블록이 없으면 1이다. 나머지 코어는 이미지에 스택도 커널 내
 *           자리도 없으므로 원래 위치에서 계속 기다린다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
uint32_t kw_boot_cores(void);

/**
 * \~english @brief 1: an earlier stage has set the clock tree (KW_BOOT_F_CLK), and the CPU runs at KW_CFG_CPU_HZ.
 *           0: anything else, also without a valid block. It says nothing about the other clocks of the chip: a board that has a
 *           clock hook runs it at every start, whatever the answer (kw/board_clock.h). Any context.
 * \~korean  @brief 앞 단계가 클록 트리를 설정했고(KW_BOOT_F_CLK) CPU가 KW_CFG_CPU_HZ로 동작하면 1이다.
 *           유효한 블록이 없는 경우를 포함해 나머지는 0이다. 칩의 다른 클록 상태는 알려 주지 않는다. 클록 훅이 있는 보드는 이
 *           결과와 관계없이 매 부팅 때 훅을 실행한다(kw/board_clock.h). 어떤 실행 문맥에서도 호출할 수 있다.
 */
int kw_boot_clock_ready(void);

/**
 * \~english @brief The bits 31:16 of the request that this start has found: KW_BOOT_REQ_NO_MODULES, KW_BOOT_REQ_TRIAL_SENT.
 *           0 if there was no valid request. Any context.
 * \~korean  @brief 이번 부팅에서 찾은 요청의 비트 31:16이다.
 *           KW_BOOT_REQ_NO_MODULES와 KW_BOOT_REQ_TRIAL_SENT가 해당한다. 유효한 요청이 없었으면 0이다. 어떤 실행 문맥에서도 호출할
 *           수 있다.
 */
uint32_t kw_boot_request_bits(void);

/**
 * \~english @brief 1: this start is a trial, of the firmware or of the loader before it (fw_how or bl1_how is KW_BOOT_HOW_TRIAL),
 *           and nobody has confirmed it yet.
 *           If the block has KW_BOOT_F_WDT, the watchdog belongs to the trial until then: do not reprogram it. 0: anything else,
 *           also without a valid block. Any context.
 * \~korean  @brief 이번에 펌웨어나 그 앞 로더를 시험 부팅했고(fw_how 또는 bl1_how가 KW_BOOT_HOW_TRIAL) 아직 확정하지 않았으면
 *           1이다.
 *           블록에 KW_BOOT_F_WDT가 있으면 확정 전까지 watchdog은 시험 부팅용이므로 다시 설정하면 안 된다. 유효한 블록이 없는
 *           경우를 포함해 나머지는 0이다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
int kw_boot_trial_pending(void);

/**
 * \~english @brief Ends that state: kw_boot_trial_pending() is 0 from here on.
 *           For the one that has confirmed every stage which ran on trial in the boot medium, and nobody else. Thread or boot.
 * \~korean  @brief 이 상태를 끝낸다.
 *           이후 kw_boot_trial_pending()은 0이다. 시험 실행한 모든 단계를 부팅 매체에서 확정한 코드만 호출한다. 스레드 또는 부팅
 *           중에 호출한다.
 */
void kw_boot_trial_end(void);

/**
 * \~english @brief Writes the request for the next start.
 *           An earlier request that is still valid is kept, except for the bits `clear`; then the bits `set` are added. Either is
 *           made of the KW_BOOT_REQ_ constants; `clear` = 0xFFFFFFFF starts from nothing. It acts at the next reset, whoever
 *           causes it, and is lost with the power. With a data cache it is cleaned to RAM. KW_OK. Thread or boot; one caller at a
 *           time, because it reads, changes and writes.
 * \~korean  @brief 다음 부팅 요청을 쓴다.
 *           아직 유효한 이전 요청에서 `clear` 비트를 뺀 나머지를 유지한 다음 `set` 비트를 추가한다. 두 값 모두 KW_BOOT_REQ_
 *           상수로 구성한다. `clear` = 0xFFFFFFFF이면 빈 요청에서 시작한다. 누가 리셋하든 다음 리셋 때 적용되며 전원이 끊기면
 *           사라진다. 데이터 캐시가 있으면 RAM에 반영하도록 캐시를 정리한다. KW_OK를 반환한다. 스레드 또는 부팅 중에 호출한다.
 *           읽고 수정해 쓰므로 한 번에 한 호출자만 사용한다.
 */
int kw_boot_request(uint32_t set, uint32_t clear);

/**
 * \~english @brief Brings what was written to every storage device onto its medium (kw_storage_sync_all(), kw/storage.h), then
 *           resets the chip.
 *           An error of a device does not stop the reset: nobody is left who could act on it. Thread context: a handler that
 *           cannot wait for storage calls kw_arch_reset(). Does not return.
 * \~korean  @brief 모든 저장 장치에 쓴 내용을 매체에 반영한 뒤(kw/storage.h의 kw_storage_sync_all()) 칩을 리셋한다.
 *           장치 오류가 나도 처리할 주체가 더는 없으므로 리셋을 중단하지 않는다. 스레드에서 호출한다. 저장 장치를 기다릴 수 없는
 *           핸들러는 kw_arch_reset()을 호출한다. 반환하지 않는다.
 */
void kw_boot_reset(void) __attribute__((noreturn));

#else   /* no stage of the boot contract: the same questions with the answers of a start without a block, for all cores
         * 부트 규약을 따르는 앞 단계가 없다. 모든 코어에 대해 블록 없이 부팅했을 때와 같은 답을 준다. */
static inline int kw_boot_init(void) { return KW_ENOENT; }
static inline const struct kw_boot_info *kw_boot_info(void) { return NULL; }
static inline uint32_t kw_boot_cores(void) { return KW_CFG_NUM_CORES; }
static inline int kw_boot_clock_ready(void) { return 0; }
static inline uint32_t kw_boot_request_bits(void) { return 0u; }
static inline int kw_boot_trial_pending(void) { return 0; }
#endif /* KW_CFG_BOOT / KW_CFG_BOOT 조건부 코드 끝. */

#ifdef __cplusplus
}
#endif
#endif /* KW_BOOT_H / KW_BOOT_H 헤더 가드 끝. */

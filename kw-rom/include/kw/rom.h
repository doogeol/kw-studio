/**
 * @file
 * \~english @brief kw-rom: the one header of the ROM code (BL0): the hooks of SoC and board with their defaults, and every
 *           function that crosses a file.
 *           Every C file includes it first.
 * \~korean  @brief kw-rom의 ROM 코드(BL0)가 쓰는 단일 헤더다.
 *           SoC와 보드의 훅, 기본값, 파일 간에 호출하는 모든 함수를 담는다. 모든 C 파일이 이 헤더부터 포함한다.
 */
#ifndef KW_ROM_H
#define KW_ROM_H
#include <stddef.h>
#include <stdint.h>
#include <devicetree_generated.h>       /* numbers of SoC and board, KW_DT_*: scripts/kwdtgen.py
                                         * SoC와 보드의 수치 KW_DT_*는 scripts/kwdtgen.py에서 만든다. */
#include <kw_levels.h>                  /* comments: a new file of SoC or board builds this again: cmake/kw_dts.cmake
                                         * 주석을 참고한다. SoC나 보드 파일이 새로 생기면 cmake/kw_dts.cmake가 다시 빌드한다. */
#include <kw_soc.h>                     /* hook functions; the include path decides which files these are: cmake/kw_chain.cmake
                                         * 훅 함수의 파일은 include 경로가 정한다(cmake/kw_chain.cmake). */
#include <kw_board.h>
#include <kw/reg.h>
#include <kw/boot_share.h>
#include <kw/arch.h>
#include <kw/drivers/watchdog.h>        /* every loop that can wait longer than 1 ms calls kw_wdt_feed()
                                         * 1 ms 넘게 기다릴 수 있는 모든 루프가 kw_wdt_feed()를 호출한다. */

#ifdef KW_HOST_TEST
void     host_fail_signal(void);        /**<
     * \~english @brief counts the rounds of rom_main(); leaves it by longjmp at the test's limit
     * \~korean  @brief rom_main()의 라운드 수를 세고 테스트 한도에 이르면 longjmp로 빠져나간다.
     */
#undef  board_fail_signal
#define board_fail_signal() host_fail_signal()
#endif

/**
 * \~english @brief Hooks of SoC and board.
 *           kw_soc.h or kw_board.h names the ones it implements by a macro of the same name; the rest get these defaults, so a
 *           build can never contain a hook that is silently not called. What a hook must do:
 *             void soc_early_init(void)      first C call on core 0: clock gates and pins of the ROM's own devices; the reset
 *                                            clock stays
 *             uint32_t soc_reset_reason(void)  code of contract 5.2, 0 = unknown
 *             void soc_emmc_clock_on(void)   clock and block reset of the eMMC host; DW MSHC: also the drive-clock phase, which
 *                                            must not be zero because the driver uses the hold register
 *             void soc_emmc_glue(void)       DWC_mshc: vendor area (card type, pads) and card detect: where the SoC does not tie
 *                                            that input, Host Control 1 (0x28) = 0xC0 forces "card present"
 *             int soc_stream_allowed(void)   0 = the recovery stream was removed for ever (OTP)
 *             uint32_t rom_floor(uint32_t type)  lowest rollback level accepted for an image type (contract 4.6)
 *             int rom_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig)
 *                                            0 = accept. h = the header as it was checked; sizes are h->payload_size and
 *                                            h->sig_size; sig_size 0 = no block, the hook decides
 *             int board_strap_recovery(void) 1 = a strap asks for the stream instead of storage; read in every round
 *             void board_fail_signal(void)   nothing could be started, or an exception in the ROM: LED, pin
 *             uint32_t board_media(void)     order of the storage media, first in bits 7:0, 0 ends; for a board with a strap, the
 *             others
 *                                            say it in the devicetree
 *             uint32_t board_id(void)        board id for the identity check, 0 = unknown: any board passes
 * \~korean  @brief SoC와 보드의 훅이다.
 *           kw_soc.h 또는 kw_board.h에서 구현한 훅은 같은 이름의 매크로로 지정하고 나머지는 여기의 기본값을 쓴다. 따라서 빌드에
 *           포함된 훅이 모르는 사이 호출에서 빠지는 일이 없다. void soc_early_init(void)는 코어 0의 첫 C 호출로 ROM 장치의 클록
 *           게이트와 핀을 설정하고 리셋 클록을 유지한다. uint32_t soc_reset_reason(void)는 계약 5.2의 코드로 0은 미상이다. void
 *           soc_emmc_clock_on(void)는 eMMC 호스트의 클록과 블록 리셋을 처리한다. DW MSHC에서는 드라이버가 홀드 레지스터를 쓰므로
 *           구동 클록 위상도 0이 아닌 값으로 설정한다. void soc_emmc_glue(void)는 DWC_mshc의 벤더 영역(카드 종류, 패드)과 카드
 *           감지를 설정한다. SoC가 입력을 고정하지 않으면 Host Control 1(0x28) = 0xC0으로 카드가 있다고 강제한다. int
 *           soc_stream_allowed(void)가 0이면 복구 스트림을 영구 제거한 상태다(OTP). uint32_t rom_floor(uint32_t type)은 해당
 *           이미지 종류의 최저 허용 롤백 수준이다(계약 4.6). int rom_sig_check(const struct kw_img_hdr *h, const uint8_t
 *           *payload, const uint8_t *sig)는 0이면 허용한다. h는 검사한 그대로의 헤더이고 크기는 h->payload_size와 h->sig_size다.
 *           sig_size가 0이면 블록이 없으며 훅이 결정한다. int board_strap_recovery(void)는 매 라운드에 읽으며 1이면 스트랩이 저장
 *           장치 대신 스트림을 요청한다. void board_fail_signal(void)는 시작할 이미지가 없거나 ROM에 예외가 나면 LED나 핀으로
 *           알린다. uint32_t board_media(void)는 스트랩이 있는 보드의 저장 매체 순서다. 첫 매체는 비트 7:0이고 0에서 끝난다. 다른
 *           보드는 devicetree에 지정한다. uint32_t board_id(void)는 식별 검사용 보드 ID다. 0은 미상이며 모든 보드가 통과한다.
 */
#ifndef soc_early_init
#define soc_early_init()       ((void)0)
#endif
#ifndef soc_reset_reason
#define soc_reset_reason()     0u
#endif
#ifndef soc_emmc_clock_on
#define soc_emmc_clock_on()    ((void)0)
#endif
#ifndef soc_emmc_glue
#define soc_emmc_glue()        ((void)0)
#endif
#ifndef soc_stream_allowed
#define soc_stream_allowed()   1
#endif
#ifndef board_media
#define board_media()          KW_DT_BOOT_MEDIA
#endif
#ifndef board_id
#define board_id()             KW_DT_BOARD_ID
#endif
#ifndef board_strap_recovery
#define board_strap_recovery() 0
#endif
#ifndef board_fail_signal
#define board_fail_signal()    ((void)0)
#endif
#ifdef rom_floor
#define KW_ROM_HAS_FLOOR 1
#else
#define KW_ROM_HAS_FLOOR 0
#endif
#ifdef rom_sig_check
#define KW_ROM_HAS_SIG 1
#else
#define KW_ROM_HAS_SIG 0
#define rom_sig_check(h, payload, sig) 0
#endif

/**
 * \~english @brief Everything below runs on core 0 only, in Thread mode with interrupts masked, on the ROM's own stack.
 *           No image may call it: the ROM offers no services. Results: 0 = done, -1 = failed, unless stated.
 * \~korean  @brief 이 아래는 코어 0에서만 인터럽트를 마스킹한 채 Thread 모드로 ROM 자체 스택을 써서 실행한다.
 *           ROM은 서비스를 제공하지 않으므로 어떤 이미지도 호출하면 안 된다. 따로 명시하지 않으면 0은 완료, -1은 실패다.
 */

/**
 * \~english @brief 1 = the n units from start on lie inside [0, limit).
 *           Nothing is added, so nothing can wrap.
 * \~korean  @brief start부터 n개 단위가 [0, limit) 안에 있으면 1이다.
 *           덧셈을 하지 않아 값이 넘쳐 돌아갈 일이 없다.
 */
static inline int span_ok(uint32_t start, uint32_t n, uint32_t limit)
{
    return start <= limit && n <= limit - start;
}
/**
 * \~english @brief A function of one file that the host tests call directly too: a check behind another check is reached in no
 *           other way.
 * \~korean  @brief 한 파일 안에서만 쓰지만 호스트 테스트에서도 직접 호출하는 함수다.
 *           그래야만 앞선 검사에 가려진 다음 검사에 도달할 수 있다.
 */
#ifdef KW_HOST_TEST
#define KW_HOST_STATIC
#else
#define KW_HOST_STATIC static
#endif

/**
 * \~english @brief CRC-32 (IEEE 802.3, as zlib) of len bytes at p; len may be 0.
 *           Serves the watchdog every 4 KiB.
 * \~korean  @brief p부터 len바이트의 CRC-32(IEEE 802.3, zlib과 같음)를 구한다.
 *           len은 0이어도 된다. 4 KiB마다 watchdog을 갱신한다.
 */
uint32_t kw_crc32(const void *p, uint32_t len);
/**
 * \~english @brief Waits at least ms milliseconds at the reset clock and at most twice as long (KW_DT_LOOP_CYCLES); serves the
 *           watchdog once per millisecond.
 * \~korean  @brief 리셋 클록에서 최소 ms밀리초, 최대 그 두 배만큼 기다린다(KW_DT_LOOP_CYCLES).
 *           1 ms마다 watchdog을 갱신한다.
 */
void kw_delay_ms(uint32_t ms);
#ifdef KW_HOST_TEST
#include <string.h>                     /* the build machine's own memcpy / 빌드 머신 자체의 memcpy */
#else
void *memcpy(void *dst, const void *src, size_t n);     /**<
     * \~english @brief the compiler may call it too
     * \~korean  @brief 컴파일러도 호출할 수 있다.
     */
#endif
/**
 * \~english @brief Examines nslots (1 or 2) slots from slot0 for an image of `type` (KW_IMG_TYPE_*; 0 = either, stream only),
 *           orders them as contract 4.1 says (`want` = slot named by the request, 0 = none), loads and starts the first of
 *           rank >= minrank that passes (2 = requested and confirmed images only, 1 = all).
 *           Writes the reject codes of slots 1..4 into the information block. Returns only when nothing was started: the reject
 *           code of the candidate handled last.
 * \~korean  @brief slot0부터 nslots개(1 또는 2)의 slot에서 `type`에 맞는 이미지(KW_IMG_TYPE_*, 0이면 두 종류 모두 허용하되
 *           스트림에서만 사용)를 찾는다.
 *           계약 4.1에 따라 정렬한다(`want`는 요청한 slot, 0이면 없음). rank >= minrank인 이미지 중 처음 통과한 것을 로드해
 *           시작한다(2는 요청한 이미지와 확정한 이미지만, 1은 모두). 정보 블록에 slot 1..4의 거부 코드를 기록한다. 아무것도
 *           시작하지 못했을 때만 마지막으로 처리한 후보의 거부 코드를 반환한다.
 */
uint32_t rom_boot_pair(uint32_t type, uint32_t slot0, uint32_t nslots, uint32_t want, uint32_t minrank);
/**
 * \~english @brief Leaves the ROM for ever: barriers, MSP = word 0 and pc = word 1 of the table at `table`, r0 = shared block, r1
 *           = 0x4342574B.
 *           Host tests: the harness records the jump and leaves by longjmp.
 * \~korean  @brief ROM을 떠나 다시 돌아오지 않는다.
 *           배리어를 실행하고 `table`의 워드 0을 MSP에, 워드 1을 pc에 넣는다. r0은 공유 블록이고 r1은 0x4342574B다. 호스트
 *           테스트에서는 하네스가 점프를 기록하고 longjmp로 빠져나간다.
 */
void rom_jump(uint32_t table) __attribute__((noreturn));
void rom_main(void) __attribute__((noreturn));      /**<
     * \~english @brief called by the reset code on core 0, bss cleared
     * \~korean  @brief 코어 0의 리셋 코드가 bss를 비운 뒤 호출한다.
     */
void rom_fault(void) __attribute__((noreturn));     /**<
     * \~english @brief every exception inside the ROM: signal, reset request
     * \~korean  @brief ROM에서 예외가 나면 항상 신호를 보내고 리셋을 요청한다.
     */
extern uint32_t rom_req;                /**<
     * \~english @brief bits 15:0 of the request of this start (contract 5.3), 0 = none
     * \~korean  @brief 이번 시작 요청의 비트 15:0(계약 5.3)이다.
     *           0이면 요청이 없다.
     */
extern uint8_t rom_blk[512] __attribute__((aligned(4)));     /**<
     * \~english @brief the one block buffer: a header block, then a state block
     * \~korean  @brief 하나뿐인 블록 버퍼다.
     *           헤더 블록을 담은 뒤 상태 블록을 담는다.
     */

/**
 * \~english @brief Medium layer (rom_medium.c).
 * \~korean  @brief 매체 계층(rom_medium.c).
 */
int  medium_open(uint32_t medium);      /**<
     * \~english @brief KW_MEDIUM_*: start it from reset; -1 absent, dead or not built in
     * \~korean  @brief KW_MEDIUM_* 매체를 리셋부터 시작한다.
     *           없거나 응답하지 않거나 빌드에 빠졌으면 -1이다.
     */
/**
 * \~english @brief Reads n blocks of 512 bytes from block blk of a slot (1..4; 0 = the stream) to dst (word aligned).
 *           blk counts from the first block of the slot. The stream reads forward only. -1 without any access when a block lies
 *           outside of the slot.
 * \~korean  @brief slot(1..4, 0은 스트림)의 블록 blk부터 512바이트 블록 n개를 워드 경계에 맞춘 dst로 읽는다.
 *           blk는 slot의 첫 블록부터 센다. 스트림은 앞으로만 읽는다. 블록이 slot 범위를 벗어나면 접근 없이 -1을 반환한다.
 */
int  medium_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst);
/**
 * \~english @brief 1: this NOR shows the header h of the slot a second time, half of the slots further on, so it is smaller than
 *           they are; or it could not be asked.
 *           0: not so, and every medium that is no NOR. Overwrites rom_blk.
 * \~korean  @brief NOR에서 전체 slot 영역의 절반만큼 뒤에 slot 헤더 h가 다시 보이면 NOR가 slot 영역보다 작으므로 1이다.
 *           확인할 수 없어도 1이다. 그 밖의 경우와 NOR가 아닌 매체는 0이다. rom_blk를 덮어쓴다.
 */
int  medium_repeats(uint32_t slot, const struct kw_img_hdr *h);
void medium_close(void);                /**<
     * \~english @brief before the jump: eMMC CMD0; stream: sends 'K' and lets it leave the line
     * \~korean  @brief 점프 전에 eMMC에는 CMD0을 보내고 스트림에는 'K'를 보낸 뒤 회선으로 나갈 때까지 기다린다.
     */

/**
 * \~english @brief Recovery stream (stream.c) on the UART that the board names as KW_DEV_RECOVERY_UART.
 * \~korean  @brief 보드가 KW_DEV_RECOVERY_UART로 지정한 UART의 복구 스트림(stream.c)이다.
 */
void stream_open(void);                 /**<
     * \~english @brief UART on
     * \~korean  @brief UART를 켠다.
     */
/**
 * \~english @brief Block blk of the stream, asked for with '?'; blocks before it are received and dropped.
 * \~korean  @brief '?'로 요청한 스트림의 블록 blk다.
 *           앞선 블록은 받아서 버린다.
 */
int  stream_read(uint32_t blk, uint8_t *dst);
#endif

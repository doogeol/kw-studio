/* What the suites of the eMMC subsystem share. The suites know no controller: they use the device model, the calls of
 * kw/emmc.h and the class part of the host. <host>_fixture.c brings the hardware; the overlay of an area gives the host the
 * alias mmc0, the partitions "fs", "data", "facts" (read-only), "fw-a" (boot 1) and "fw-b" (boot 2), a second host "emmc1"
 * with nothing behind it, and the block device blk0. HOST has 8 data lines, 52 MHz, high speed and the pin RST_n.
 *
 * DEFINES MMC_WITH_FS=1 adds the suite of the file system, 2 runs it alone. MMC_BOARD_ONLY=1 runs only the short one that fits a
 * board whose HOST has less, MMC_SWEEP=1 only the one that lets the controller fail, 2 only the one in which its internal DMA does
 * not confirm a stop, MMC_RANGES=1 only those of the requests that leave the device and of the guards, MMC_BOOT_WP=1 only that of
 * the protected boot areas, MMC_DOOR=1 only that of the door through which every command leaves (drivers/mmc/mmc_owner.h).
 * An area runs on the real kernel, or, with DEFINES MMC_STAND_IN=1, on the one-thread stand-in, where time is virtual: only
 * there a limit of 60 seconds can be waited for.
 * eMMC 서브시스템 테스트 모음이 공유하는 내용이다. 모음은 컨트롤러를 모르고 장치 모델, kw/emmc.h의 호출, 호스트의 클래스
 * 부분만 사용한다. <host>_fixture.c가 하드웨어를 제공한다. 영역의 오버레이는 호스트에 별칭 mmc0을 붙이고 "fs", "data",
 * "facts"(읽기 전용), "fw-a"(부팅 1), "fw-b"(부팅 2) 파티션, 연결된 장치가 없는 두 번째 호스트 "emmc1", 블록 장치 blk0을 둔다.
 * HOST는 데이터 선 8개, 52 MHz, 고속 모드와 RST_n 핀을 지원한다. DEFINES MMC_WITH_FS=1은 파일 시스템 모음을 추가하고 2는 이
 * 모음만 실행한다. MMC_BOARD_ONLY=1은 HOST 기능이 적은 보드에서도 가능한 짧은 모음만 실행한다. MMC_SWEEP=1은 컨트롤러 실패만,
 * 2는 내부 DMA가 정지를 확인하지 않는 경우만 실행한다. MMC_RANGES=1은 장치 범위를 벗어나는 요청과 보호 검사만, MMC_BOOT_WP=1은
 * 보호된 부팅 영역만, MMC_DOOR=1은 모든 명령이 통과하는 진입점(drivers/mmc/mmc_owner.h)만 시험한다. 각 영역은 실제 커널에서
 * 실행한다. DEFINES MMC_STAND_IN=1이면 가상 시간이 흐르는 단일 스레드 대역에서 실행하며 여기서만 60초 한도까지 기다릴 수 있다. */
#ifndef MMC_FIXTURE_H
#define MMC_FIXTURE_H

#include <devicetree_generated.h>
#include <kw/emmc.h>
#include "mmc/mmc_owner.h"
#include "mmc_life.h"
#include "emmc_card_model.h"
#include "kw_sim_bus.h"
#include "kw_test.h"

#ifndef MMC_STAND_IN
#define MMC_STAND_IN 0
#endif
#ifndef MMC_BOARD_ONLY
#define MMC_BOARD_ONLY 0
#endif
#ifndef MMC_SWEEP
#define MMC_SWEEP 0
#endif
#ifndef MMC_RANGES
#define MMC_RANGES 0
#endif
#ifndef MMC_BOOT_WP
#define MMC_BOOT_WP 0
#endif
#ifndef MMC_DOOR
#define MMC_DOOR 0
#endif
#ifndef MMC_WITH_FS
#define MMC_WITH_FS 0
#endif

#define HOST        KW_DT_ALIAS_MMC0
#define NO_CARD     KW_DT_ALIAS_MMC1
#define H           ((struct kw_mmc_host *)HOST->data)
#define USER        KW_EMMC_AREA_USER
#define BOOT1       KW_EMMC_AREA_BOOT1
#define BOOT2       KW_EMMC_AREA_BOOT2
#define A_BLOCKS    30535680u           /* of the parts 'A' and 'C' / 부품 'A'와 'C'용 */
#define A_BOOT      1024u
#define B_BLOCKS    2097152u            /* of the part 'B' / 부품 'B'용 */
#define TICK_MS     (1000u / KW_CFG_TICK_HZ)

/* ---- <host>_fixture.c --------------------------------------------------------------------------------------------------
 * <host>_fixture.c의 함수 */
/* Places the register models on the bus. Once, behind kw_sim_bus_reset().
 * 버스에 레지스터 모델을 배치한다. kw_sim_bus_reset() 뒤 한 번만 실행한다. */
void mmc_hw_map(void);
/* Power-on state of the controller models, with mmc_card behind HOST; the data of its driver zero, as after a reset.
 * HOST에 mmc_card를 연결하고 컨트롤러 모델을 전원 켠 직후 상태로 둔다. 드라이버 데이터는 리셋 직후처럼 0이다. */
void mmc_hw_power_on(void);
/* 1: a clock of the controller is on.
 * 1이면 컨트롤러의 클록이 켜져 있다. */
int mmc_hw_running(void);
/* 1: the driver of HOST has no request.
 * 1이면 HOST 드라이버에 요청이 없다. */
int mmc_hw_idle(void);
/* DMA mappings that the driver of HOST keeps while no request runs.
 * 진행 중인 요청이 없을 때도 HOST 드라이버가 유지하는 DMA 매핑 수 */
uint32_t mmc_hw_mapped(void);
/* The card clock that HOST sets when it is asked for at most `most` Hz.
 * 최대 `most` Hz를 요청받은 HOST가 설정하는 카드 클록 */
uint32_t mmc_hw_hz(uint32_t most);
/* 0: the controller has no setting for the timing of the bus, and its model follows the device.
 * 0이면 컨트롤러에는 버스 타이밍 설정이 없고 모델이 장치를 따른다. */
int mmc_hw_timing(void);
/* 1: from now on the controller of HOST finishes no command; 0: it works again.
 * 1이면 지금부터 HOST 컨트롤러가 어떤 명령도 끝내지 않는다. 0이면 다시 동작한다. */
void mmc_hw_dead(int on);
/* 1: whatever reaches the controller of HOST from now on, a command, a clock or RST_n, is a violation; 0: it may work again.
 * 1이면 이제부터 명령, 클록, RST_n 중 무엇이든 HOST 컨트롤러에 도달하면 위반이다. 0이면 다시 동작해도 된다. */
void mmc_hw_quiet(int on);
/* Blocks that the DMA of the controller has moved since mmc_hw_power_on().
 * mmc_hw_power_on() 이후 컨트롤러 DMA가 옮긴 블록 수 */
uint32_t mmc_hw_dma_blocks(void);
/* Ends a transfer that the DMA of the controller has under way, without its driver.
 * 드라이버 없이 컨트롤러 DMA가 진행 중인 전송을 끝낸다. */
void mmc_hw_stop_dma(void);
/* 1: the controller has a data phase under way. Not from a callback of the bus.
 * 1이면 컨트롤러가 데이터 단계를 진행 중이다. 버스 콜백에서는 호출하지 않는다. */
int mmc_hw_in_data(void);
/* 1: the bus clock of the controller can be switched off; 0: it always runs.
 * 1이면 컨트롤러의 버스 클록을 끌 수 있고 0이면 항상 동작한다. */
int mmc_hw_gated(void);
/* The clocks of the chip as after a reset, for a test that starts the whole system anew; behind kw_sim_bus_reset().
 * 전체 시스템을 다시 시작하는 테스트용으로 칩의 클록을 리셋 직후처럼 만든다. kw_sim_bus_reset() 뒤에 호출한다. */
void mmc_hw_new_clocks(void);
/* fn is called before every command of HOST, until mmc_hw_power_on(): other threads get their turn. A host that blocks in its
 * requests need not do anything.
 * mmc_hw_power_on()까지 HOST가 명령을 보내기 전에 매번 fn을 호출해 다른 스레드에도 차례가 돌아가게 한다. 요청 중 블록되는
 * 호스트는 아무것도 하지 않아도 된다. */
void mmc_hw_between(void (*fn)(void));
/* fn is called when HOST begins a request, before it asks for its pass (drivers/mmc/mmc_owner.h), until mmc_hw_power_on(). 1; 0: the
 * driver of HOST has no place for that, and nothing happens.
 * mmc_hw_power_on()까지 HOST가 요청을 시작할 때 허가를 요청하기 전에 fn을 호출한다(drivers/mmc/mmc_owner.h). 성공하면 1이다.
 * HOST 드라이버에 해당 지점이 없으면 아무 일도 일어나지 않고 0을 반환한다. */
int  mmc_hw_entry(void (*fn)(void));

/* ---- the device --------------------------------------------------------------------------------------------------------
 * 장치 */
uint32_t mmc_host_irq(void);            /* the interrupt line of HOST, 0 if it has none / HOST의 인터럽트 선. 없으면 0이다. */
extern struct emmc_card mmc_card;
uint64_t mmc_now_ms(void);              /* time of the bus and of the device / 버스와 장치의 시간 */

/* A new device ('A' to 'C' of emmc_card_fixture()) and power-on state of the chip; nothing is probed. The violations so far
 * must be 0, and the driver of HOST has to give everything back when it is removed.
 * 새 장치(emmc_card_fixture()의 'A'~'C')와 전원 켠 직후의 칩 상태를 준비한다. 아직 probe하지 않는다. 지금까지 위반 수가
 * 0이어야 하고 HOST 드라이버는 제거될 때 모든 자원을 반환해야 한다. */
void mmc_power_on(char part);
/* A new device of another size, not probed: it has `blocks` blocks, states `sec_count` in EXT_CSD and `csd_blocks` in the CSD, in
 * whole MiB (0: as a large device does, C_SIZE 0xFFF), and has boot areas of `boot` x 128 KiB.
 * 크기가 다른 새 장치다. probe하지 않았다. `blocks`개 블록이 있으며 EXT_CSD에는 `sec_count`, CSD에는 `csd_blocks`를 정수 MiB
 * 단위로 표시한다. 0이면 대용량 장치처럼 C_SIZE가 0xFFF다. 부팅 영역은 `boot` x 128 KiB다. */
void mmc_power_on_sized(char part, uint32_t blocks, uint32_t sec_count, uint32_t csd_blocks, uint32_t boot);
/* The same, and the host is probed. Returns the state of HOST, KW_DEV_*. The log starts behind the probe.
 * 같은 작업을 하고 호스트를 probe한다. HOST의 상태 KW_DEV_*를 반환한다. 로그는 probe 뒤에 시작한다. */
uint32_t mmc_start(char part);
/* The power of the device alone goes and comes back. mmc_power_cycle_at: at its n-th command from now, 0 being the next.
 * mmc_power_cycles_left: 1 while that has not happened.
 * 장치 전원만 끊었다가 복구한다. mmc_power_cycle_at은 지금부터 몇 번째 명령에서 끊을지를 지정하며 0은 다음 명령이다.
 * mmc_power_cycles_left는 아직 전원이 끊기지 않았으면 1이다. */
void mmc_power_cycle(void);
void mmc_power_cycle_at(uint32_t n);
int mmc_power_cycles_left(void);
/* Probes; returns the number of devices that failed.
 * probe를 실행하고 실패한 장치 수를 반환한다. */
int mmc_probe(void);
/* Suspend and resume of all devices: a new attach, with the board that h->caps and h->f_max describe. Returns the state of
 * HOST. The log starts behind the suspend.
 * 모든 장치를 중단하고 재개한다. h->caps와 h->f_max가 나타내는 보드로 다시 연결한다. HOST의 상태를 반환한다. 로그는 중단 뒤에
 * 시작한다. */
uint32_t mmc_reattach(void);
/* The device is in transfer state, not busy, in the user area, on the width and timing that the card state names, and the clock is
 * the one of the last mmc_probe() or mmc_reattach(); nobody has the lock; no rule was broken.
 * 장치는 사용자 영역의 전송 상태이며 사용 중이 아니다. 폭과 타이밍은 카드 상태가 지정한 값이고 클록은 마지막 mmc_probe() 또는
 * mmc_reattach()의 값이다. 잠금 보유자가 없으며 위반된 규칙도 없다. */
int mmc_sound(void);
/* No rule was broken: by the drivers on the bus, by the host towards the device; and but for the suites that go for it the door and
 * the host driver had nothing to refuse. Prints the last one otherwise.
 * 버스에서 드라이버가 지킬 규칙과 장치에 대해 호스트가 지킬 규칙을 모두 확인한다. 거부를 시험하는 모음 외에는 진입점과 호스트
 * 드라이버의 거부가 없어야 한다. 위반이 있으면 마지막 것을 출력한다. */
int mmc_clean(void);
/* The record of the storage guard as after a reset (kw/guard.h): writes are allowed again. mmc_power_on() does the same.
 * 저장장치 보호 기록을 리셋 직후로 돌려 쓰기를 다시 허용한다(kw/guard.h). mmc_power_on()도 같은 일을 한다. */
void mmc_guard_forget(void);
/* Forgets the violations: after a loss of power that the host cannot know of, its next commands break rules.
 * 위반 기록을 지운다. 호스트가 알 수 없는 전원 차단 뒤에는 다음 명령들이 규칙을 어긴다. */
void mmc_forgive(void);

/* ---- the log of the device ----------------------------------------------------------------------------------------------
 * 장치 로그 */
/* The events since the last emmc_card_log_clear(), separated by a space: "<command>:<argument in hex>"; "R" for RST_n, left
 * out if the text has none; "B<Hz>/<width>/<high speed>", or "B0" for a stopped clock, for a change of the bus. The steps that
 * a host makes between two commands count as one change, and none if they end where they began; <high speed> does not count for a
 * host without that setting. Is it this text, with the rates that HOST makes of those that the text
 * asks for? Prints both when they differ, and starts a new log.
 * 마지막 emmc_card_log_clear() 이후의 이벤트를 공백으로 구분한다. 명령은 "<명령>:<16진수 인수>", RST_n은 "R"이며 텍스트에 R이
 * 없으면 생략한다. 버스 변경은 "B<Hz>/<폭>/<고속 여부>"이고 클록이 멈추면 "B0"이다. 명령 사이에 호스트가 거치는 여러 단계는
 * 변경 한 번으로 세며 시작 상태로 돌아오면 세지 않는다. 고속 설정이 없는 호스트에서는 <고속 여부>를 무시한다. 텍스트의 요청
 * 속도를 HOST가 실제 만들 수 있는 값으로 바꿔 이 텍스트와 같은지 확인한다. 다르면 둘 다 출력하고 새 로그를 시작한다. */
int mmc_logged(const char *want);
/* Number of events of a command with this argument, or of EMMC_EV_RST_N with 0.
 * 해당 인수를 쓰는 명령의 이벤트 수 또는 인수가 0인 EMMC_EV_RST_N의 이벤트 수 */
uint32_t mmc_count(uint8_t command, uint32_t arg);

/* ---- data ---------------------------------------------------------------------------------------------------------------
 * 데이터 */
#define BUF_BLOCKS  1000u
extern uint8_t mmc_buf[BUF_BLOCKS * 512u + 8u], mmc_back[BUF_BLOCKS * 512u + 8u];      /* aligned to 64 bytes / 64바이트 정렬 */
/* Contents that depend on seed and place. same: is it in buf?
 * 시드와 위치에 따라 달라지는 내용이다. same은 buf에 그 내용이 있는지 확인한다. */
void mmc_fill(uint8_t *buf, uint32_t blocks, uint32_t seed);
int  mmc_same(const uint8_t *buf, uint32_t blocks, uint32_t seed);
/* The same for the medium of the device, without a command.
 * 명령 없이 장치 매체에 같은 작업을 한다. */
void mmc_put(uint32_t area, uint32_t block, uint32_t blocks, uint32_t seed);
int  mmc_holds(uint32_t area, uint32_t block, uint32_t blocks, uint32_t seed);

/* ---- faults that happen again and again ----------------------------------------------------------------------------------
 * 반복되는 오류 */
enum { FAULT_CRC, FAULT_SILENT };       /* of the response; no answer / 응답 오류 또는 응답 없음 */
/* Every command `index` gets this fault, `skip` of them later on (0: from the next one), `times` in a row. times 0: off.
 * `index` 명령을 `skip`번 건너뛴 뒤(0이면 다음부터) `times`번 연속으로 이 오류를 낸다. times가 0이면 끈다. */
void mmc_fault_on(uint8_t index, int fault, uint32_t skip, uint32_t times);

/* ---- suites --------------------------------------------------------------------------------------------------------------
 * 테스트 모음 */
/* A suite is one file with a table of static test functions, so that one that is missing there is an unused function.
 * 모음마다 파일 하나에 정적 테스트 함수 표를 둔다. 표에서 빠진 함수는 미사용 함수가 된다. */
void mmc_run(const struct kw_test *tests, unsigned n);
#define MMC_SUITE_BEGIN(name)   static const struct kw_test name##_tests[] = {
#define MMC_SUITE_END(name)     }; void name(void) { mmc_run(name##_tests, sizeof name##_tests / sizeof name##_tests[0]); }
void emmc_core(void);
void emmc_errors(void);
void emmc_pm(void);
void emmc_board(void);
void emmc_fs(void);
void mmc_sweep(void);
void mmc_stuck(void);
void emmc_ranges(void);
void emmc_guard(void);
void emmc_boot_wp(void);
void mmc_door(void);

#endif /* MMC_FIXTURE_H / MMC_FIXTURE_H 헤더 가드 끝 */

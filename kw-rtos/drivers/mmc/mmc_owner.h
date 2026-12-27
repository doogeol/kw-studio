/* The door of the eMMC subsystem to a host controller, and what a host driver of this directory calls.
 *
 * An eMMC takes commands from subsys/emmc and from nobody else (kw/drivers/mmc.h). Three layers see to that:
 *
 *   build   this file is not under include/, none of its functions has an export line, and scripts/kwcheck.py and
 *           scripts/kwlint.py let only drivers/mmc and subsys/emmc name them: a loadable module or an application does not
 *           link against them
 *   door    kw_mmc_owner_request() judges every command as the device will get it, whoever sends it: a table of the commands
 *           that this system uses, the area that is selected, the size of the device, what is closed for writing
 *   issue   the host driver asks kw_mmc_pass() before it touches a register: a call that did not come through the door has no
 *           pass, also when it found its way by dev->api. In probe() and resume(), which reset the controller and identify the
 *           device anew, it asks kw_mmc_life(): a call that found its way by dev->drv does not come from the driver core
 *
 * What no eMMC of this system is ever sent has no row in the table and is refused for the subsystem, too: the RPMB and the
 * general purpose partitions, the boot source, every byte of EXT_CSD that can be programmed only once, sanitize, secure erase,
 * CMD26 to 29 and 42, the commands of the manufacturers. A command that the subsystem is to send in future needs its row there.
 * eMMC 서브시스템이 호스트 컨트롤러에 접근하는 진입점과 이 디렉터리의 호스트 드라이버가 호출하는 함수다. eMMC는
 * subsys/emmc에서 보낸 명령만 받는다(kw/drivers/mmc.h). 세 단계로 이를 보장한다. 빌드 단계에서 이 파일은 include/ 밖에 있고
 * 내보내는 함수가 없다. scripts/kwcheck.py와 scripts/kwlint.py는 drivers/mmc와 subsys/emmc에서만 해당 함수를 쓰게 하므로 로드
 * 가능한 모듈이나 애플리케이션은 이 함수에 링크하지 않는다. 진입 시에는 누가 보내든 kw_mmc_owner_request()가 장치에 실제로
 * 전달될 명령을 검사한다. 이 시스템의 명령 표, 선택된 영역, 장치 크기와 쓰기 금지 영역을 확인한다. 전송 시에는 호스트
 * 드라이버가 레지스터에 접근하기 전에 kw_mmc_pass()로 확인한다. dev->api로 직접 호출해도 진입점을 거치지 않았다면 허가가 없다.
 * 컨트롤러를 리셋하고 장치를 다시 식별하는 probe()와 resume()에서는 kw_mmc_life()로 확인한다. dev->drv를 통한 직접 호출은
 * 드라이버 코어에서 온 것이 아니다. 시스템의 어떤 eMMC에도 보내지 않는 명령은 표에 넣지 않고 서브시스템의 요청도 거부한다.
 * RPMB와 범용 파티션, 부팅 소스, 한 번만 프로그램할 수 있는 모든 EXT_CSD 바이트, sanitize, secure erase, CMD26~29와 42, 제조사
 * 명령이 해당한다. 앞으로 서브시스템이 보낼 명령은 이 표에 행을 추가해야 한다. */
#ifndef DRV_MMC_OWNER_H
#define DRV_MMC_OWNER_H

#include <kw/drivers/mmc.h>

#ifdef KW_MODULE_BUILD
#error "an eMMC is reached with the functions of kw/emmc.h: a loadable module has no way to its host controller"
#endif

/* ---- for subsys/emmc: the operations of struct kw_mmc_ops ----------------------------------------------------------
 * subsys/emmc용 struct kw_mmc_ops 연산 */
/* One command of the eMMC behind `host`. The caller holds the lock of the host (kw_mmc_host_lock()).
 *   KW_EPERM   host is no eMMC host of this image, or the caller does not hold its lock (a handler never does); or a write, trim or
 *              discard meets an area that is closed for writing (kw_guard_write()). Nothing was sent
 *   KW_EGUARD  no eMMC of this system is ever sent this command or argument, or its range leaves the area that is selected: a trip
 *              (kw/guard.h); or a guard has tripped before and this would write. Nothing was sent
 *   else       the result of struct kw_mmc_ops.request
 * Where nothing was sent, req->err is KW_MMC_ERR_HOST and req->resp[0] is 0. Thread.
 * `host`에 연결된 eMMC의 명령 하나를 처리한다. 호출자가 호스트 잠금을 잡고 있어야 한다(kw_mmc_host_lock()). host가 이 이미지의
 * eMMC 호스트가 아니거나 호출자가 잠금을 잡지 않았거나(핸들러는 잡을 수 없다) 쓰기, trim 또는 discard가 쓰기 금지
 * 영역(kw_guard_write())에 닿으면 아무것도 보내지 않고 KW_EPERM을 반환한다. 이 시스템의 어떤 eMMC에도 허용하지 않는 명령 또는
 * 인수이거나 선택한 영역을 벗어나면 보호 기능이 작동한다(kw/guard.h). 이 경우와 이미 보호 기능이 작동한 뒤의 쓰기는 아무것도
 * 보내지 않고 KW_EGUARD를 반환한다. 그 외에는 struct kw_mmc_ops.request의 결과를 반환한다. 아무것도 보내지 않았으면 req->err는
 * KW_MMC_ERR_HOST, req->resp[0]은 0이다. 스레드에서 호출한다. */
int kw_mmc_owner_request(const struct kw_device *host, struct kw_mmc_req *req);
/* The bus conditions and RST_n, for the same caller: KW_EPERM as above, else the result of the operation; KW_ENOTSUP also when the
 * driver has no hw_reset. Behind a reset or without power no address command passes before the next CMD0. Thread.
 * 같은 호출자를 위한 버스 조건과 RST_n 처리다. 위와 같은 조건에서 KW_EPERM, 그 외에는 연산 결과를 반환한다. 드라이버에
 * hw_reset이 없어도 KW_ENOTSUP이다. 리셋 뒤나 전원이 없을 때는 다음 CMD0 전까지 주소 명령을 허용하지 않는다. 스레드에서
 * 호출한다. */
int kw_mmc_owner_set_ios(const struct kw_device *host, const struct kw_mmc_ios *ios);
int kw_mmc_owner_hw_reset(const struct kw_device *host);
/* 1 while the device holds DAT0 low, else 0. It only reads, so there is no check. Thread.
 * 장치가 DAT0을 저레벨로 잡고 있으면 1, 아니면 0이다. 읽기만 하므로 검사하지 않는다. 스레드에서 호출한다. */
static inline __attribute__((always_inline)) int kw_mmc_owner_busy(const struct kw_device *host)
{
    return KW_API(host, struct kw_mmc_ops)->card_busy(host);
}

/* ---- for a host driver ---------------------------------------------------------------------------------------------
 * 호스트 드라이버용 */
/* The first statement behind the argument check of request(), set_ios() and hw_reset(), before the first register is written and
 * before an internal DMA gets the buffer. what: the opcode, or KW_MMC_PASS_*. KW_OK; KW_EGUARD: the call did not come through the
 * door, or not from the thread that is in it: a trip of KW_GUARD_SITE_MMC_PASS. The driver returns it and has touched nothing;
 * request() sets err = KW_MMC_ERR_HOST and resp[0] = 0. A pass is good for one answer KW_OK: what the operation calls (a clock
 * driver, a hook) cannot use it once more. Any context: a handler is refused.
 * request(), set_ios(), hw_reset()의 인수 검사 직후 첫 문장으로 실행한다. 첫 레지스터 쓰기나 내부 DMA에 버퍼를 넘기기 전이다.
 * what은 opcode 또는 KW_MMC_PASS_*다. 성공하면 KW_OK다. 진입점을 거치지 않았거나 그 안에 있는 스레드가 호출하지 않았으면
 * KW_GUARD_SITE_MMC_PASS의 보호 기능이 작동해 KW_EGUARD가 된다. 드라이버는 아무것도 건드리지 않고 이 값을 반환하며 request()는
 * err = KW_MMC_ERR_HOST, resp[0] = 0으로 설정한다. 허가 한 번에 KW_OK 응답 한 번만 가능하므로 연산이 호출하는 클록 드라이버나
 * 훅이 재사용할 수 없다. 모든 실행 문맥에서 호출할 수 있으나 핸들러는 거부한다. */
int kw_mmc_pass(const struct kw_device *host, uint32_t what);
#define KW_MMC_PASS_IOS     0x100u
#define KW_MMC_PASS_RESET   0x101u
/* The first statement of probe() and resume(), with KW_MMC_LIFE_START, before kw_mmc_host_init() and before a clock is switched on.
 * KW_OK: the driver core starts this device now (kw/device.h); KW_EGUARD: somebody has called the function by dev->drv: a trip of
 * KW_GUARD_SITE_MMC_PASS, and the driver returns it and has touched nothing. On a device in use the call would reset the controller in
 * the middle of a command, pulse RST_n and lose what the cache of the device holds. suspend() and remove() need no such line:
 * kw_emmc_detach() asks with KW_MMC_LIFE_STOP. Any context.
 * probe()와 resume()의 첫 문장으로 KW_MMC_LIFE_START를 넘겨 실행한다. kw_mmc_host_init()이나 클록을 켜기 전이다. KW_OK면
 * 드라이버 코어가 지금 이 장치를 시작하고 있다(kw/device.h). dev->drv로 직접 호출했으면 KW_GUARD_SITE_MMC_PASS의 보호 기능이
 * 작동한다. 드라이버는 아무것도 건드리지 않고 KW_EGUARD를 반환한다. 사용 중인 장치에 실행하면 명령 도중 컨트롤러가 리셋되고
 * RST_n 펄스가 나가 장치 캐시 내용이 사라진다. suspend()와 remove()에서는 kw_emmc_detach()가 KW_MMC_LIFE_STOP으로 확인하므로
 * 따로 호출할 필요가 없다. 모든 실행 문맥에서 호출할 수 있다. */
int kw_mmc_life(const struct kw_device *host, uint32_t what);
#define KW_MMC_LIFE_START   0x102u
#define KW_MMC_LIFE_STOP    0x103u
/* Prepares the class part, struct kw_mmc_host at dev->data: the lock, card state "none", and 0 in every other member but
 * `stuck`, which keeps its value; the driver fills f_max, max_blocks and caps afterwards. In probe(), behind kw_mmc_life(). Thread.
 * dev->data의 클래스 부분인 struct kw_mmc_host를 준비한다. 잠금을 초기화하고 카드 상태를 "none"으로 둔다. `stuck`은 유지하고
 * 나머지 멤버는 모두 0으로 만든다. 이후 드라이버가 f_max, max_blocks, caps를 채운다. probe()에서 kw_mmc_life() 뒤에 호출한다.
 * 스레드에서 실행한다. */
void kw_mmc_host_init(const struct kw_device *dev);
#if KW_CFG_MMC_DMA
/* For a host driver whose internal DMA did not confirm its stop, behind its clock disables. fenced: 1 if the bus clock of the
 * node is a clock that can be switched off and its disable returned KW_OK. flags: of the request. Latches host->stuck; from
 * then on the driver touches no register and switches no clock on: probe() and resume() answer KW_EIO.
 * Not fenced and a read: kw_fatal_hook(7), because the buffer of the request goes back to a caller while the controller may
 * still write it. Thread, the lock of the host held.
 * 내부 DMA의 정지를 확인하지 못한 호스트 드라이버가 클록을 끈 뒤 호출한다. 노드의 버스 클록을 끌 수 있고 끄기 결과가 KW_OK이면
 * fenced는 1이다. flags는 요청의 플래그다. host->stuck을 고정하고 이후 드라이버는 레지스터에 접근하거나 클록을 켜지 않는다.
 * probe()와 resume()은 KW_EIO로 응답한다. 차단되지 않은 읽기에서는 컨트롤러가 아직 쓰고 있을 수 있는 요청 버퍼를 호출자에게
 * 돌려주게 되므로 kw_fatal_hook(7)을 호출한다. 스레드에서 호스트 잠금을 잡고 호출한다. */
void kw_mmc_host_stuck(const struct kw_device *dev, int fenced, uint32_t flags);
#endif
/* Takes the lock of the device, under which every command sequence runs. The driver takes it in suspend() and remove().
 * KW_OK; KW_EISR: NOT taken, the caller may not block (an interrupt handler, interrupts masked, a spinlock held, before the
 * scheduler runs). Thread.
 * 모든 명령 열을 보호하는 장치 잠금을 잡는다. 드라이버는 suspend()와 remove()에서 잡는다. 성공하면 KW_OK다. 호출자가 블록될 수
 * 없으면(인터럽트 핸들러, 인터럽트 마스킹 중, 스핀락 보유 중, 스케줄러 시작 전) 잠금을 잡지 않고 KW_EISR을 반환한다.
 * 스레드에서 호출한다. */
__attribute__((warn_unused_result)) int kw_mmc_host_lock(const struct kw_device *dev);
/* Releases it; the caller holds it. Thread.
 * 호출자가 잡고 있는 잠금을 푼다. 스레드에서 호출한다. */
void kw_mmc_host_unlock(const struct kw_device *dev);
/* Identify and set up the device behind a host whose controller is initialised (end of probe and of
 * resume). Takes the lock itself. After an error it repeats the sequence from CMD0, up to
 * KW_CFG_EMMC_RETRIES times. Needs 950 bytes of stack. KW_OK: the card is ready; KW_ENODEV: no device
 * answers (the driver returns it from probe: "not fitted"); KW_ENOTSUP: SPEC_VERS < 4, a 4K-native
 * device, no capacity stated, or KW_CFG_EMMC_BOOT_WP and a device that does not protect its boot areas;
 * KW_EIO / KW_ETIMEOUT: a device answers but cannot be set up or states its size differently when it is
 * asked again, or the controller does not finish a command; KW_EINVAL: the host refuses the clock or the
 * width, or its max_blocks is 0; KW_EISR: the caller may not block; KW_EGUARD: the driver core is not starting this device
 * (kw_mmc_life()), which may be in use: nothing was sent. Thread.
 * 컨트롤러가 초기화된 호스트에서 장치를 식별하고 설정한다(probe와 resume의 끝). 잠금은 직접 잡는다. 오류가 나면 CMD0부터 최대
 * KW_CFG_EMMC_RETRIES회 반복한다. 스택 950바이트가 필요하다. 카드가 준비되면 KW_OK다. 장치가 응답하지 않으면 KW_ENODEV이며
 * 드라이버가 probe에서 미장착으로 반환한다. SPEC_VERS < 4, 4K 네이티브 장치, 용량 미표시 또는 KW_CFG_EMMC_BOOT_WP가 켜져
 * 있는데 부팅 영역을 보호하지 못하는 장치이면 KW_ENOTSUP이다. 장치가 응답하지만 설정할 수 없거나 다시 물었을 때 용량이
 * 다르거나 컨트롤러가 명령을 끝내지 않으면 KW_EIO 또는 KW_ETIMEOUT이다. 호스트가 클록이나 폭을 거부하거나 max_blocks가 0이면
 * KW_EINVAL이다. 호출자가 블록될 수 없으면 KW_EISR이다. 드라이버 코어가 이 장치를 시작하는 중이 아니면(kw_mmc_life()) 사용
 * 중일 수 있어 아무것도 보내지 않고 KW_EGUARD를 반환한다. 스레드에서 호출한다. */
int kw_emmc_attach(const struct kw_device *dev);
/* Give the device up before the controller stops (suspend, remove). The caller HOLDS the lock.
 * park != 0 (suspend): flush the cache, send the power-off notification and the sleep command as
 * the options say; KW_OK, or the error of the flush: then the card stays usable and the driver
 * refuses the suspend. park == 0 (remove): KW_OK. Afterwards the card state is "none", and the
 * driver may stop the card clock at once. With either: KW_EGUARD: the driver core is not stopping this device (kw_mmc_life()):
 * nothing has changed, and the driver releases the lock and leaves the controller as it is. Thread.
 * 컨트롤러를 멈추기 전에 장치를 놓는다(suspend, remove). 호출자가 잠금을 잡고 있어야 한다. park != 0(suspend)이면 캐시를
 * 플러시하고 옵션에 따라 전원 끄기 알림과 절전 명령을 보낸다. 성공하면 KW_OK다. 플러시 오류를 반환하면 카드는 계속 사용
 * 가능하며 드라이버가 중단을 거부한다. park == 0(remove)이면 KW_OK다. 완료 뒤 카드 상태는 "none"이며 드라이버는 즉시 카드
 * 클록을 멈출 수 있다. 어느 쪽이든 드라이버 코어가 이 장치를 정지하는 중이 아니면(kw_mmc_life()) KW_EGUARD다. 이때는 변경이
 * 없으며 드라이버가 잠금을 풀고 컨트롤러를 그대로 둔다. 스레드에서 호출한다. */
int kw_emmc_detach(const struct kw_device *dev, int park);

#if KW_CFG_SIM_BUS
/* Host builds only.
 * 호스트 빌드 전용 */
extern const struct kw_device *kw_mmc_test_host;    /* one more eMMC host, for a test that makes its device at run time. NULL: none
                                                     * 실행 중 장치를 만드는 테스트용 추가 eMMC 호스트 하나. NULL이면 없다. */
extern uint32_t kw_mmc_door_plain;                  /* 1: a test of a controller sends commands of its own: the door asks for the owner and
                                                     * opens the pass, and does not judge the command
                                                     * 1이면 컨트롤러 테스트에서 직접 명령을 보낸다. 진입점은 소유자를 확인하고
                                                     * 허가를 내주지만 명령은 판정하지 않는다. */
/* NULL, or called when the door refuses a command: the device has not seen it.
 * NULL이거나 진입점이 명령을 거부할 때 호출된다. 장치에는 아직 명령이 전달되지 않았다. */
extern void (*kw_mmc_door_refused)(const struct kw_device *host, const struct kw_mmc_req *req);
#endif

#endif /* DRV_MMC_OWNER_H / DRV_MMC_OWNER_H 헤더 가드 끝 */

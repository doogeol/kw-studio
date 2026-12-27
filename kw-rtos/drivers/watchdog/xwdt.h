/* Driver for the PLACEHOLDER watchdog "kw,placeholder-wdt". No such unit exists: the registers are invented, and
 * tests/models/xwdt_model.c behaves as they say. A real watchdog gets a driver of its own; this one shows the shape.
 * 임시 워치독 "kw,placeholder-wdt"의 PLACEHOLDER 드라이버다. 실제로 이런 장치는 없다. 가상 레지스터를 정하고
 * tests/models/xwdt_model.c가 그에 따라 동작한다. 실제 워치독은 전용 드라이버가 필요하며 여기서는 그 구조를 보여 준다. */
#ifndef DRV_XWDT_H
#define DRV_XWDT_H

#include <kw/drivers/watchdog.h>
#include <kw/drv_os.h>
#include <kw/reg.h>

/* 32-bit registers, offsets from the base address. The unit counts milliseconds of a clock of its own.
 * 32비트 레지스터의 시작 주소 기준 오프셋이다. 장치는 자체 클록으로 밀리초를 센다. */
#define XWDT_CTRL       0x00u           /* RW / 읽기와 쓰기(RW) */
#define XWDT_CTRL_EN            KW_BIT(0)   /* it counts. Goes off only by the write that directly follows KEY, and only in a
                                             * chip that lets the watchdog be stopped
                                             * 카운트 중이다. 워치독 정지를 허용하는 칩에서 KEY 직후에 쓸 때만 꺼진다. */
#define XWDT_LOAD       0x04u           /* RW: [11:0] time-out in units of 8 ms, 1 to 4095
                                         * RW [11:0] 제한 시간. 8 ms 단위로 1~4095 */
#define XWDT_LOAD_MS            8u
#define XWDT_LOAD_MAX           4095u
#define XWDT_FEED       0x08u           /* WO: XWDT_FEED_VALUE starts the count again, any other value is a mistake
                                         * WO XWDT_FEED_VALUE를 쓰면 카운트를 다시 시작한다. 다른 값은 잘못된 값이다. */
#define XWDT_FEED_VALUE         0xA5u
#define XWDT_COUNT      0x0Cu           /* RO: milliseconds left, 0 when it does not run / RO 남은 밀리초. 동작하지 않으면 0 */
#define XWDT_CAUSE      0x10u           /* write 1 to clear / 1을 쓰면 지워진다. */
#define XWDT_CAUSE_WDT          KW_BIT(0)   /* the last reset came from this watchdog / 마지막 리셋은 이 워치독에서 발생했다. */
#define XWDT_KEY        0x14u           /* WO / 쓰기 전용(WO) */
#define XWDT_KEY_VALUE          0x57D7u

struct xwdt_data {
    kw_drv_spin_t lock;                 /* registers and all members below / 레지스터와 아래의 모든 멤버를 보호한다. */
    uint16_t load;                      /* value of LOAD in force; 0: none was set yet
                                         * 현재 적용한 LOAD 값. 0이면 아직 설정한 적이 없다. */
    uint8_t  resume_start;              /* it ran when it was suspended / 절전 상태로 들어갈 때 동작 중이었다. */
    uint8_t  on;                        /* the clock of the registers is enabled / 레지스터 클록이 켜져 있다. */
};

/* Enables the clock of the registers and puts the time-out in force: the one of the devicetree, after a suspend the last
 * one. Never starts or stops the watchdog; one that runs is fed. Touches neither while kw_wdt_trial_hold() is 1 and no
 * time-out was set yet. For probe() and resume(): nobody uses the device meanwhile. KW_OK or the error of the clock.
 * 레지스터 클록을 켜고 devicetree의 제한 시간을 적용한다. 절전 복귀 뒤에는 마지막 값을 쓴다. 워치독을 시작하거나 멈추지 않으며
 * 동작 중이면 갱신한다. kw_wdt_trial_hold()가 1이고 아직 제한 시간을 설정하지 않았다면 두 동작 모두 하지 않는다. probe()와
 * resume()에서 다른 곳이 장치를 쓰지 않을 때 호출한다. KW_OK 또는 클록 오류를 반환한다. */
int xwdt_hw_init(const struct kw_device *dev);

#endif /* DRV_XWDT_H / DRV_XWDT_H 헤더 가드 */

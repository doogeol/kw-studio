/* Driver for the PLACEHOLDER hardware timer "kw,placeholder-timer". No such unit exists: the registers are invented, and
 * tests/models/xtimer_model.c behaves as they say. A real timer gets a driver of its own; this one shows the shape.
 * 임시 하드웨어 타이머 "kw,placeholder-timer"의 PLACEHOLDER 드라이버다. 이런 장치는 실제로 없으며 가상 레지스터에 맞춰
 * tests/models/xtimer_model.c가 동작한다. 실제 타이머는 전용 드라이버가 필요하다. 여기서는 그 구조를 보여 준다. */
#ifndef DRV_XTIMER_H
#define DRV_XTIMER_H

#include <kw/drivers/timer.h>
#include <kw/drv_os.h>
#include <kw/reg.h>

/* 32-bit registers, offsets from the base address.
 * 32비트 레지스터. 시작 주소로부터의 오프셋이다. */
#define XTIMER_CTRL     0x00u           /* RW / 읽기와 쓰기(RW) */
#define XTIMER_CTRL_EN          KW_BIT(0)   /* the counter runs / 카운터 실행 중 */
#define XTIMER_CTRL_IE          KW_BIT(1)   /* interrupt while MATCH is set / MATCH가 켜진 동안 인터럽트 발생 */
#define XTIMER_CTRL_PERIODIC    KW_BIT(2)   /* whenever MATCH becomes set, also through FORCE, CMP += PERIOD
                                             * FORCE로 설정한 경우를 포함해 MATCH가 켜질 때마다 CMP += PERIOD */
#define XTIMER_PRESCALE 0x04u           /* RW: [15:0] count rate = input clock / (value + 1)
                                         * RW [15:0]의 카운트 속도는 입력 클록 / (값 + 1) */
#define XTIMER_COUNT    0x08u           /* RO: up-counter modulo 2^32 / RO 2^32에서 다시 시작하는 증가식 카운터 */
#define XTIMER_CMP      0x0Cu           /* RW: MATCH is set when COUNT becomes equal to it
                                         * RW COUNT가 이 값과 같아지면 MATCH를 설정한다. */
#define XTIMER_PERIOD   0x10u           /* RW / 읽기와 쓰기(RW) */
#define XTIMER_STATUS   0x14u           /* write 1 to clear / 1을 쓰면 지워진다. */
#define XTIMER_STATUS_MATCH     KW_BIT(0)
#define XTIMER_FORCE    0x18u           /* WO: 1 sets MATCH / WO 1을 쓰면 MATCH를 설정한다. */

struct xtimer_data {
    kw_drv_spin_t   lock;               /* registers and all members below / 레지스터와 아래의 모든 멤버를 보호한다. */
    kw_hwtimer_cb_t cb;                 /* NULL: no alarm / NULL이면 알람 없음 */
    void           *arg;
    uint8_t         periodic;
    uint8_t         in_cb;              /* the handler is inside cb / 핸들러가 cb를 실행 중이다. */
    uint8_t         cancelling;         /* a thread waits for the end of cb: nothing may be set
                                         * 스레드가 cb가 끝나기를 기다린다. 아무것도 설정할 수 없다. */
    uint8_t         on;                 /* the input clock is enabled and the counter runs
                                         * 입력 클록이 켜져 있고 카운터가 동작 중이다. */
};

/* Brings the hardware from any state to a running counter without an alarm. For probe() and resume(): nobody uses the
 * device meanwhile. KW_OK or the error of the input clock.
 * 어떤 상태에서든 하드웨어를 알람 없이 카운터가 동작하는 상태로 만든다. probe()와 resume()에서 다른 곳이 장치를 쓰지 않을 때
 * 호출한다. KW_OK 또는 입력 클록의 오류를 반환한다. */
int xtimer_hw_init(const struct kw_device *dev);

#endif /* DRV_XTIMER_H / DRV_XTIMER_H 헤더 가드 */

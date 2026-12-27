/* Driver "clk_reg": clocks that are described by register fields (dts/bindings/clock/clk_reg.json).
 * "clk_reg"는 레지스터 필드로 기술한 클록의 드라이버다(dts/bindings/clock/clk_reg.json). */
#ifndef CLK_REG_H
#define CLK_REG_H

#include <kw/drv_os.h>
#include <kw/dtcfg/clk_reg.h>

/* Values of the row members of struct clk_reg_clocks_row, as the binding describes them.
 * 바인딩에서 정한 struct clk_reg_clocks_row의 행 멤버 값이다. */
#define CLK_REG_NO_REG      0xFFFFu     /* *_reg: the clock has no such part
                                         * *_reg 필드에서 이 값은 클록에 해당 부분이 없음을 뜻한다. */
#define CLK_REG_PARENT_IN0  255u        /* parent*: input clock 0 of the controller; other values: number of a clock
                                         * parent*는 컨트롤러의 입력 클록 0이다. 다른 값은 클록 번호다. */
#define CLK_REG_PARENT_IN1  254u        /* parent*: input clock 1 / parent*는 입력 클록 1이다. */
#define CLK_REG_NO_SELECT   255u        /* mux_sel: the mux stays as it is / mux_sel은 mux 설정을 그대로 유지한다. */

/* Clocks of the largest controller of this image. The header of the image says how many; a driver that is built as a
 * module serves images with other tables, so probe() refuses a larger one.
 * 이 이미지에서 가장 큰 컨트롤러의 클록 수다. 이미지 헤더가 개수를 정한다. 모듈로 빌드한 드라이버는 다른 테이블을 쓰는
 * 이미지도 지원하므로 더 큰 테이블은 probe()에서 거부한다. */
#ifndef CLK_REG_CLOCKS_MAX
#define CLK_REG_CLOCKS_MAX  64u
#endif
_Static_assert(CLK_REG_CLOCKS_MAX <= CLK_REG_PARENT_IN1, "kw,reg-clocks: the clocks of a controller have the numbers 0 to 253");

struct clk_reg_data {
    kw_drv_spin_t lock;                 /* the registers and the counts / 레지스터와 카운트 */
    uint8_t count[CLK_REG_CLOCKS_MAX];  /* enables of the clock and of all clocks behind it
                                         * 이 클록과 그 아래 모든 클록의 활성화 횟수 */
    uint8_t own[CLK_REG_CLOCKS_MAX];    /* those that callers have made for this very clock: only they can be taken back
                                         * 호출자가 이 클록 자체에 요청한 횟수다. 이 횟수만큼만 취소할 수 있다. */
};

/* Brings the hardware up for probe() and resume(): sets the muxes that the devicetree selects, opens the gates of every
 * clock with a count, and enables the critical clocks that have none yet. Can be repeated.
 * KW_OK, or the error of the enable of a critical clock: the critical clocks before it stay on. Boot or thread, while
 * nobody else uses the controller.
 * probe()와 resume()에 필요한 하드웨어를 준비한다. devicetree가 지정한 mux를 설정하고 카운트가 있는 모든 클록의 게이트를 열며
 * 카운트가 없는 필수 클록을 켠다. 반복 호출할 수 있다. KW_OK 또는 필수 클록을 켤 때 발생한 오류를 반환한다. 오류 전에 켠 필수
 * 클록은 켜 둔다. 다른 곳에서 컨트롤러를 쓰지 않을 때 부팅 중이나 스레드에서 호출한다. */
int clk_reg_hw_init(const struct kw_device *dev);

#endif /* CLK_REG_H / CLK_REG_H 헤더 가드 끝. */

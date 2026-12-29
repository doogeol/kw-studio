/**
 * @file
 * \~english @brief Class "clock" (KW_CLASS_CLOCK): clock controllers, and the clock inputs of all other devices.
 *
 *           A driver of any class calls kw_clk_enable(), kw_clk_disable(), kw_clk_get_rate() and kw_clk_set_rate() with a
 *           reference from its generated configuration (&cfg->res.clk). kw_clkdev_*() are the operations of the controller behind
 *           them.
 *
 *           Who switches a clock: the driver of the device that the clock feeds, one enable in probe() and resume(), one disable
 *           in suspend() and remove(). Rates: a device computes its own dividers when it is configured and does not notice that
 *           its input clock has changed, so the rate of a clock changes only before the devices behind it start (the clock hook
 *           of the board, kw/board_clock.h), by the driver of the one device that it feeds, or while they are suspended.
 *
 *           All calls may be made in any context (boot, thread, interrupt, with interrupts masked or a spinlock held). None of
 *           them blocks; a controller may busy-wait for a bounded time.
 * \~korean  @brief 클록 컨트롤러와 다른 모든 장치의 클록 입력을 다루는 클래스 "clock"(KW_CLASS_CLOCK).
 *           어느 클래스의 드라이버든 생성된 설정의 참조(&cfg->res.clk)로 kw_clk_enable(), kw_clk_disable(), kw_clk_get_rate(),
 *           kw_clk_set_rate()를 호출한다. 그 뒤에서 컨트롤러 연산 kw_clkdev_*()가 실행된다. 클록을 받는 장치의 드라이버가
 *           probe()와 resume()에서 각각 한 번 켜고 suspend()와 remove()에서 각각 한 번 끈다. 장치는 설정할 때 분주비를 직접
 *           계산하고 입력 클록 변경을 감지하지 못한다. 그래서 클록 속도는 연결된 장치가 시작하기 전(보드의 클록 훅,
 *           kw/board_clock.h)이나 절전 중에만 바꾼다. 장치 하나만 연결됐다면 해당 드라이버도 바꿀 수 있다. 부팅 중, 스레드,
 *           인터럽트, 인터럽트 마스킹 또는 스핀락을 잡은 상태 등 모든 문맥에서 호출할 수 있다. 모두 블록하지 않는다. 컨트롤러는
 *           제한된 시간 동안 바쁜 대기를 할 수 있다.
 */
#ifndef KW_DRIVERS_CLOCK_H
#define KW_DRIVERS_CLOCK_H

#include <kw/device.h>
#include <kw/linker.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Operations of a clock controller.
 *           `id` is the number of the clock at this controller, the cell of a reference clocks = <&controller id>. The mandatory
 *           ones come first: "mandatory-ops": 3 in classes.json. New operations are appended.
 * \~korean  @brief 클록 컨트롤러 연산.
 *           `id`는 이 컨트롤러에서의 클록 번호로 clocks = <&controller id> 참조의 셀 값이다. 필수 연산을 앞에 두고(classes.json의
 *           "mandatory-ops"는 3) 새 연산은 뒤에 붙인다.
 */
struct kw_clock_ops {
    /**
     * \~english @brief Switches the clock on, the clocks it depends on first.
     *           Counted: n enables need n disables.
     * \~korean  @brief 의존하는 클록을 먼저 켠 뒤 이 클록을 켠다.
     *           횟수를 세므로 n번 켜면 n번 꺼야 한다.
     */
    int      (*enable)(const struct kw_device *dev, uint32_t id);
    /**
     * \~english @brief Takes back one enable; the clock stops at the last one.
     *           A clock that the chip cannot run without keeps the enable that the controller has made for it at start: neither
     *           it nor what it depends on ever stops. KW_EINVAL for a clock that runs only because clocks behind it are on: their
     *           enables are not its own.
     * \~korean  @brief 활성화 횟수를 한 번 줄인다.
     *           마지막이면 클록이 멈춘다. 칩 동작에 필수인 클록은 컨트롤러가 시작할 때 켠 한 번을 유지하므로 해당 클록과 그 상위
     *           클록은 멈추지 않는다. 하위 클록을 위해서만 동작 중이면 KW_EINVAL이다. 하위 클록의 활성화는 자체 활성화에 포함하지
     *           않는다.
     */
    int      (*disable)(const struct kw_device *dev, uint32_t id);
    /**
     * \~english @brief Present rate in Hz, read from the hardware.
     *           0: unknown, no such clock, or the controller is not ready.
     * \~korean  @brief 하드웨어에서 읽은 현재 속도(Hz).
     *           0이면 알 수 없거나 해당 클록이 없거나 컨트롤러가 준비되지 않았다.
     */
    uint32_t (*get_rate)(const struct kw_device *dev, uint32_t id);
    /**
     * \~english @brief Optional.
     *           Programs the clock's own divider to the highest rate that is not above hz; no other clock is touched.
     * \~korean  @brief 선택 사항.
     *           이 클록의 분주기만 설정해 hz 이하에서 가장 빠른 속도를 낸다. 다른 클록은 건드리지 않는다.
     */
    int      (*set_rate)(const struct kw_device *dev, uint32_t id, uint32_t hz);
};
_Static_assert(sizeof(struct kw_clock_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

/* ---- the controller: device and clock number ------------------------------------------------------
 * 컨트롤러의 장치와 클록 번호 */
/**
 * \~english @brief `dev`: a device of class clock; `id`: number of the clock at it.
 *           Loadable modules: kw_clkdev_get_rate() is for every module (export group clock), the other three are for drivers
 *           (clock_drv), because nobody takes back the enable of a program that is killed. The user of a controller that a
 *           loadable driver serves calls kw_dev_get() before its first call.
 * \~korean  @brief `dev`는 clock 클래스 장치, `id`는 해당 장치의 클록 번호다.
 *           적재형 모듈은 모두 kw_clkdev_get_rate()를 쓸 수 있다(내보내기 그룹 clock). 나머지 세 함수는
 *           드라이버용(clock_drv)이다. 강제 종료된 프로그램이 켠 클록을 대신 끌 주체가 없기 때문이다. 적재형 드라이버가 맡은
 *           컨트롤러를 쓰려면 첫 호출 전에 kw_dev_get()을 호출한다.
 */

/**
 * \~english @brief Switches the clock on.
 *           Every enable needs one disable. KW_OK; KW_EINVAL: no such clock; KW_ENODEV: the controller is not ready; KW_EBUSY:
 *           it, or a clock it depends on, has 255 enables; KW_ETIMEOUT: it did not start. On an error nothing has changed. Any
 *           context.
 * \~korean  @brief 클록을 켠다.
 *           켠 횟수만큼 꺼야 한다. 성공은 KW_OK, 클록이 없으면 KW_EINVAL, 컨트롤러가 준비되지 않았으면 KW_ENODEV다. 이 클록이나
 *           상위 클록의 활성화 횟수가 255이면 KW_EBUSY, 시작하지 못하면 KW_ETIMEOUT이다. 오류가 나면 아무것도 바뀌지 않는다. 어느
 *           문맥에서나 호출한다.
 */
KW_THIN int kw_clkdev_enable(const struct kw_device *dev, uint32_t id);

/**
 * \~english @brief Takes back one enable; the last one stops the clock.
 *           KW_OK; KW_EINVAL: no such clock, or nobody has enabled this very clock: it is off, it runs only for clocks that
 *           depend on it, or only the controller's own enable of a clock is left that the chip cannot run without; KW_ENODEV: the
 *           controller is not ready. On an error nothing has changed. Any context.
 * \~korean  @brief 활성화 횟수를 한 번 줄이며 마지막이면 클록을 멈춘다.
 *           성공은 KW_OK다. 해당 클록이 없거나 직접 켠 횟수가 없으면 KW_EINVAL이다. 이미 꺼졌거나, 하위 클록을 위해서만
 *           동작하거나, 칩에 필수인 클록을 컨트롤러가 켠 한 번만 남은 경우다. 컨트롤러가 준비되지 않았으면 KW_ENODEV다. 오류가
 *           나면 아무것도 바뀌지 않는다. 어느 문맥에서나 호출한다.
 */
KW_THIN int kw_clkdev_disable(const struct kw_device *dev, uint32_t id);

/**
 * \~english @brief Returns the present rate in Hz, as the registers say; a clock that is off reports the rate it would have.
 *           0: unknown, no such clock, or the controller is not ready. Any context.
 * \~korean  @brief 레지스터가 나타내는 현재 속도(Hz)를 반환한다.
 *           꺼진 클록은 켰을 때의 속도를 알려 준다. 0이면 알 수 없거나 클록이 없거나 컨트롤러가 준비되지 않았다. 어느 문맥에서나
 *           호출한다.
 */
KW_THIN uint32_t kw_clkdev_get_rate(const struct kw_device *dev, uint32_t id);

/**
 * \~english @brief Sets the clock's own divider to the highest rate that is not above `hz` (0xFFFFFFFF: as fast as possible).
 *           Rules for the devices behind the clock: at the top of this file. KW_OK; KW_EINVAL: no such clock, hz is 0 or below
 *           the lowest rate, or the rate of its input is unknown; KW_ENOTSUP: the clock has no divider, or the controller sets no
 *           rates; KW_ENODEV: the controller is not ready. Any context.
 * \~korean  @brief 자체 분주기를 설정해 `hz` 이하의 최고 속도를 낸다(0xFFFFFFFF이면 가능한 최고 속도).
 *           연결된 장치에 대한 규칙은 파일 맨 위에 있다. 성공은 KW_OK다. 클록이 없거나 hz가 0 또는 최저 속도 미만이거나 입력
 *           속도를 모르면 KW_EINVAL이다. 분주기가 없거나 컨트롤러가 속도 설정을 지원하지 않으면 KW_ENOTSUP, 컨트롤러가 준비되지
 *           않았으면 KW_ENODEV다. 어느 문맥에서나 호출한다.
 */
KW_THIN int kw_clkdev_set_rate(const struct kw_device *dev, uint32_t id, uint32_t hz);

#ifndef KW_MODULE_BUILD
KW_THIN int kw_clkdev_enable(const struct kw_device *dev, uint32_t id)
{
    KW_DEVICE_REQUIRE(CLOCK, dev);
    return KW_API(dev, struct kw_clock_ops)->enable(dev, id);
}
KW_THIN int kw_clkdev_disable(const struct kw_device *dev, uint32_t id)
{
    KW_DEVICE_REQUIRE(CLOCK, dev);
    return KW_API(dev, struct kw_clock_ops)->disable(dev, id);
}
KW_THIN uint32_t kw_clkdev_get_rate(const struct kw_device *dev, uint32_t id)
{
    if (!KW_DEVICE_IS(CLOCK, dev))
        return 0u;
    return KW_API(dev, struct kw_clock_ops)->get_rate(dev, id);
}
KW_THIN int kw_clkdev_set_rate(const struct kw_device *dev, uint32_t id, uint32_t hz)
{
    KW_DEVICE_REQUIRE(CLOCK, dev);
    const struct kw_clock_ops *ops = KW_API(dev, struct kw_clock_ops);

    return ops->set_rate != NULL ? ops->set_rate(dev, id, hz) : KW_ENOTSUP;
}
#endif

/* ---- the clock input of a device: a reference from the devicetree ---------------------------------
 * 장치의 클록 입력을 나타내는 devicetree 참조 */
/**
 * \~english @brief clk->dev == NULL is a fixed clock: it always runs, and clk->id is its rate in Hz (0: the device has no clock).
 * \~korean  @brief clk->dev == NULL이면 항상 동작하는 고정 클록이다.
 *           clk->id는 속도(Hz)이며 0이면 장치에 클록이 없다.
 */

/* Share the checked path between clients of a controller. Fixed clocks need no clock core.
 * 컨트롤러를 쓰는 드라이버는 검사 경로를 공유한다. 고정 클록에는 클록 코어가 필요 없다. */
#if defined(KW_DT_CLASS_CLOCK) && KW_DT_CLASS_CLOCK > 0 && !defined(KW_MODULE_BUILD)
#define KW_CLK_CLIENT inline
#else
#define KW_CLK_CLIENT static inline
#endif

/**
 * \~english @brief Switches the clock on (counted).
 *           KW_OK, always for a fixed clock; else as kw_clkdev_enable(). Any context.
 * \~korean  @brief 클록을 켜고 횟수를 센다.
 *           고정 클록이면 항상 KW_OK, 아니면 kw_clkdev_enable()과 같다. 어느 문맥에서나 호출한다.
 */
KW_CLK_CLIENT int kw_clk_enable(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? KW_OK : kw_clkdev_enable(clk->dev, clk->id);
}

/**
 * \~english @brief Takes back one kw_clk_enable().
 *           KW_OK, always for a fixed clock; else as kw_clkdev_disable(). Any context.
 * \~korean  @brief kw_clk_enable() 한 번을 취소한다.
 *           고정 클록이면 항상 KW_OK, 아니면 kw_clkdev_disable()과 같다. 어느 문맥에서나 호출한다.
 */
KW_CLK_CLIENT int kw_clk_disable(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? KW_OK : kw_clkdev_disable(clk->dev, clk->id);
}

/**
 * \~english @brief Returns the present rate in Hz; 0: unknown, or the device has no clock.
 *           Any context.
 * \~korean  @brief 현재 속도(Hz)를 반환한다.
 *           0이면 알 수 없거나 장치에 클록이 없다. 어느 문맥에서나 호출한다.
 */
KW_CLK_CLIENT uint32_t kw_clk_get_rate(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? clk->id : kw_clkdev_get_rate(clk->dev, clk->id);
}

/**
 * \~english @brief Sets the highest rate that is not above `hz`.
 *           A fixed clock: KW_OK if hz is its rate, else KW_ENOTSUP. Every other one: as kw_clkdev_set_rate(). Any context.
 * \~korean  @brief `hz` 이하인 최고 속도를 설정한다.
 *           고정 클록은 hz가 그 속도와 같으면 KW_OK, 다르면 KW_ENOTSUP이다. 나머지는 kw_clkdev_set_rate()와 같다. 어느 문맥에서나
 *           호출한다.
 */
KW_CLK_CLIENT int kw_clk_set_rate(const struct kw_clk_ref *clk, uint32_t hz)
{
    if (clk->dev == NULL)
        return hz == clk->id ? KW_OK : KW_ENOTSUP;
    return kw_clkdev_set_rate(clk->dev, clk->id, hz);
}

#undef KW_CLK_CLIENT

/* ---- drivers in loadable modules ------------------------------------------------------------------
 * 동적으로 로드하는 모듈의 드라이버 */
#if KW_CFG_DRIVER_MODULES
/**
 * \~english @brief What a loadable driver of a clock controller calls instead of kw_driver_register(), whose arguments, results
 *           and context it has.
 *           Thread.
 * \~korean  @brief 적재형 클록 컨트롤러 드라이버가 kw_driver_register() 대신 호출한다.
 *           인자, 결과, 호출 문맥은 같다. 스레드에서 호출한다.
 */
int kw_clock_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_DRIVERS_CLOCK_H / KW_DRIVERS_CLOCK_H 헤더 가드 */

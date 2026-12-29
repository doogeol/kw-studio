/**
 * @file
 * \~english @brief kw-rtos driver model: driver objects, device objects and the calls of the driver core.
 *
 *           A device is used by the functions of its class (kw/drivers/<class>.h), which jump through the table that hangs on the
 *           device: dev->api->op(dev, ...). There is no common open, read, write or ioctl.
 *
 *           With KW_CFG_DRIVER_MODEL = 0 (a firmware without drivers) only the two references struct kw_clk_ref and struct kw_res
 *           are left, and struct kw_device is an incomplete type.
 *
 *           Contexts in the comments: "boot" is the time before the calling core schedules, "thread" a thread with interrupts
 *           enabled, "interrupt" an interrupt handler, "any" all of them, also with interrupts masked. Sizes are those of a
 *           32-bit target. doc/drivers.md is the guide for driver authors.
 * \~korean  @brief kw-rtos 드라이버 모델의 드라이버 객체, 장치 객체, 드라이버 코어 호출을 정의한다.
 *           장치는 해당 클래스의 함수(kw/drivers/<class>.h)로 사용한다. 함수는 장치에 연결된 테이블을 통해 dev->api->op(dev,
 *           ...)를 호출한다. 공통 open, read, write, ioctl은 없다. 드라이버가 없는 펌웨어(KW_CFG_DRIVER_MODEL = 0)에서는 참조용
 *           struct kw_clk_ref와 struct kw_res만 남고 struct kw_device는 불완전 타입이다. 주석에서 "boot"는 호출한 코어가
 *           스케줄링을 시작하기 전, "thread"는 인터럽트가 켜진 스레드, "interrupt"는 인터럽트 핸들러를 뜻한다. "any"는 인터럽트를
 *           마스킹한 경우까지 포함한 모든 실행 문맥이다. 크기는 32비트 타깃 기준이다. 드라이버 작성 방법은 doc/drivers.md를
 *           참고한다.
 */
#ifndef KW_DEVICE_H
#define KW_DEVICE_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/linker.h>
#include <kw/kw_atomic.h>              /* kw_smp_mb() / kw_smp_mb()용이다. */

struct kw_device;

/* ---- references written by the devicetree generator -----------------------------------------------
 * devicetree 생성기가 작성하는 참조 */
/**
 * \~english @brief One clock input of a device: 8 bytes.
 *           The calls that take it belong to class "clock".
 * \~korean  @brief 장치의 클록 입력 하나로 크기는 8바이트다.
 *           이 입력을 받는 함수는 "clock" 클래스에 속한다.
 */
struct kw_clk_ref {
    const struct kw_device *dev;    /* clock controller. NULL: a fixed clock that always runs */
    uint32_t id;                    /**<
         * \~english @brief dev != NULL: number at the controller.
         *           dev == NULL: rate in Hz, 0 = no clock
         * \~korean  @brief dev != NULL이면 컨트롤러의 클록 번호다.
         *           dev == NULL이면 Hz 단위 주파수이며 0은 클록이 없다는 뜻이다.
         */
};

/**
 * \~english @brief Member "res" of the configuration of a memory-mapped device: 12 bytes.
 * \~korean  @brief 메모리 매핑 장치 설정의 "res" 멤버로 크기는 12바이트다.
 */
struct kw_res {
    uintptr_t base;                 /* register base for kw/reg.h: a bus address, never a host pointer */
    struct kw_clk_ref clk;          /**<
         * \~english @brief clock of the register interface
         * \~korean  @brief 레지스터 인터페이스의 클록이다.
         */
};

#if KW_CFG_DRIVER_MODEL
/* ---- driver ---------------------------------------------------------------------------------------
 * 드라이버 */
/**
 * \~english @brief One const object per driver, named kw_drv_<driver>: 6 pointers = 24 bytes.
 *           It holds the life cycle only; what the device can do stands in the table `api`. Initialise it with member names
 *           (.probe = ...). The comments name the context in which the driver core calls each function. NULL is allowed where
 *           they say so. A driver with a mutex or with kw_drv_wait() needs suspend and remove.
 * \~korean  @brief 드라이버마다 kw_drv_<driver>라는 const 객체를 하나 둔다.
 *           포인터 6개로 24바이트다. 수명 주기만 관리하고 장치의 동작은 `api` 테이블에 둔다. 멤버 이름을 지정해 초기화한다(.probe
 *           = ...). 각 함수의 주석은 드라이버 코어가 호출하는 실행 문맥을 설명한다. NULL은 명시적으로 허용한 곳에서만 쓴다.
 *           mutex나 kw_drv_wait()를 쓰는 드라이버에는 suspend와 remove가 필요하다.
 */
struct kw_driver {
    int  (*isr)(const struct kw_device *dev);           /**<
         * \~english @brief interrupt: every line of the device, and the polling of kw_drv_wait().
         *           1 = it had work, 0 = none. NULL only if the devices have no line (the binding has no "isr": true)
         * \~korean  @brief interrupt 문맥에서 장치의 모든 인터럽트 라인과 kw_drv_wait()의 폴링에 쓰인다.
         *           처리한 일이 있으면 1, 없으면 0이다. 장치에 라인이 없을 때만 NULL이 가능하다(바인딩에 "isr": true가 없는
         *           경우).
         */
    int  (*probe)(const struct kw_device *dev);         /**<
         * \~english @brief the init function of a device: once per device.
         *           boot or thread; its lines are off. KW_OK, KW_ENODEV: the device is not there, not an error; other < 0: it
         *           does not work. Never NULL
         * \~korean  @brief 장치별로 한 번 호출하는 초기화 함수다.
         *           boot 또는 thread 문맥에서 호출하며 장치 라인은 꺼져 있다. 성공하면 KW_OK다. KW_ENODEV는 장치가 없는 경우로
         *           오류로 보지 않는다. 그 외 음수면 동작하지 않는다. NULL은 허용하지 않는다.
         */
    void (*remove)(const struct kw_device *dev);        /**<
         * \~english @brief thread (boot after a probe at boot whose line was refused); lines off; must not fail, also after a
         *           failed resume.
         *           NULL = nothing to do
         * \~korean  @brief thread 문맥에서 호출한다.
         *           부팅 중 probe 후 라인이 거부된 경우는 boot 문맥이다. 라인은 꺼져 있다. resume 실패 후라도 이 함수는 실패하면
         *           안 된다. 할 일이 없으면 NULL이다.
         */
    int  (*suspend)(const struct kw_device *dev);       /**<
         * \~english @brief thread; lines still on; < 0 refuses.
         *           NULL = nothing to do
         * \~korean  @brief thread 문맥에서 호출하며 라인은 아직 켜져 있다.
         *           음수를 반환하면 거부한다. 할 일이 없으면 NULL이다.
         */
    int  (*resume)(const struct kw_device *dev);        /**<
         * \~english @brief thread; lines off; like probe: the hardware may have lost its state.
         *           NULL = nothing to do
         * \~korean  @brief thread 문맥에서 호출하며 라인은 꺼져 있다.
         *           하드웨어 상태가 사라졌을 수 있으므로 probe처럼 처리한다. 할 일이 없으면 NULL이다.
         */
    const void *api;                                    /**<
         * \~english @brief &<driver>_api, a const struct kw_<class>_ops with the mandatory operations of the class; NULL for
         *           class none
         * \~korean  @brief 클래스의 필수 연산을 담은 const struct kw_<class>_ops 객체의 주소 &<driver>_api다.
         *           none 클래스는 NULL이다.
         */
};

/* ---- device ---------------------------------------------------------------------------------------
 * 장치 */
/**
 * \~english @brief Mutable part of a device: 4 bytes of zero-initialised RAM.
 *           For the driver core; others use the calls below.
 * \~korean  @brief 장치에서 변경 가능한 부분이다.
 *           0으로 초기화한 RAM 4바이트를 쓴다. 드라이버 코어 전용이며 다른 코드는 아래 함수를 쓴다.
 */
struct kw_devstate {
    uint8_t state;      /**<
         * \~english @brief KW_DEV_*: written by the driver core only
         * \~korean  @brief KW_DEV_* 값이다.
         *           드라이버 코어만 쓴다.
         */
    uint8_t flags;      /**<
         * \~english @brief KW_DEV_F_*: written under the core lock
         * \~korean  @brief KW_DEV_F_* 값이다.
         *           코어 잠금을 잡고 쓴다.
         */
    uint8_t refs;       /**<
         * \~english @brief kw_dev_get() references: written under the core lock
         * \~korean  @brief kw_dev_get() 참조 수다.
         *           코어 잠금을 잡고 쓴다.
         */
    int8_t  err;        /**<
         * \~english @brief why the device is KW_DEV_FAILED
         * \~korean  @brief 장치가 KW_DEV_FAILED 상태가 된 원인이다.
         */
};
/**
 * \~english @brief Values of kw_devstate.state.
 * \~korean  @brief kw_devstate.state에 들어갈 값이다.
 */
#define KW_DEV_UNBOUND   0u     /* no driver yet, or not probed yet */
#define KW_DEV_STARTING  1u     /* probe() or resume() is running */
#define KW_DEV_READY     2u     /* the only state in which the device is used */
#define KW_DEV_STOPPING  3u     /* suspend() or remove() is running */
#define KW_DEV_SUSPENDED 4u     /* until kw_pm_resume() */
#define KW_DEV_FAILED    5u     /* probe() or resume() failed, or a line was refused: kw_dev_error() */
/**
 * \~english @brief Bits of kw_devstate.flags.
 * \~korean  @brief kw_devstate.flags의 비트다.
 */
#define KW_DEV_F_IRQ     0x01u  /**<
     * \~english @brief its interrupt lines are on: waits block instead of polling
     * \~korean  @brief 장치 인터럽트 라인이 켜져 있어 폴링하지 않고 블록해서 기다린다.
     */

/**
 * \~english @brief Const part: 20 bytes, written by the devicetree generator as kw_dev_<label>.
 *           A device that waits for a loadable driver is the same structure in RAM; the driver core writes `api` and `drv`,
 *           always both.
 * \~korean  @brief 상수 부분은 20바이트이며 devicetree 생성기가 kw_dev_<label>로 작성한다.
 *           동적 로드 드라이버를 기다리는 장치는 같은 구조체를 RAM에 두고 드라이버 코어가 `api`와 `drv`를 항상 함께 쓴다.
 */
struct kw_device {
    const void *api;                /**<
         * \~english @brief const struct kw_<class>_ops * of the driver that serves the device: what the class functions jump
         *           through.
         *           kw_api_none while the device waits for a loadable driver. NULL only with a driver of class none, which has no
         *           class function
         * \~korean  @brief 장치를 담당하는 드라이버의 const struct kw_<class>_ops *다.
         *           클래스 함수가 이 테이블을 통해 호출한다. 동적 로드 드라이버를 기다릴 때는 kw_api_none이다. 클래스 함수가 없는
         *           none 클래스 드라이버만 NULL이다.
         */
    const void *cfg;                /**<
         * \~english @brief const struct <driver>_cfg *; NULL if the binding has no fields
         * \~korean  @brief const struct <driver>_cfg *다.
         *           바인딩에 필드가 없으면 NULL이다.
         */
    void *data;                     /**<
         * \~english @brief struct <driver>_data *, NULL if the driver has none.
         *           RAM that is zero before every probe() of a loadable driver, but for the part that its class keeps
         *           (kw_drv_class_part() in kw/drv_os.h); for a built-in one zero at reset
         * \~korean  @brief struct <driver>_data *다.
         *           드라이버 데이터가 없으면 NULL이다. 동적 로드 드라이버는 probe()를 호출할 때마다 클래스가 유지하는
         *           부분(kw/drv_os.h의 kw_drv_class_part())을 제외한 RAM을 0으로 초기화한다. 내장 드라이버는 리셋 때 0으로
         *           초기화한다.
         */
    struct kw_devstate *state;
    const struct kw_driver *drv;    /**<
         * \~english @brief NULL: waits for a loadable driver
         * \~korean  @brief NULL이면 동적 로드 드라이버를 기다리는 중이다.
         */
};

/**
 * \~english @brief Table of a device that waits for a loadable driver: every entry is one function that returns KW_ENODEV, so a
 *           class call on such a device is refused instead of jumping to address 0.
 *           A class function that returns uint32_t gives 0xFFFFFFF2 then, not what its contract says for "unknown": call
 *           kw_dev_get() before the first use of a device that a loadable driver may serve. Exists only in images with such a
 *           device (KW_DT_NUM_UNBOUND > 0).
 * \~korean  @brief 동적 로드 드라이버를 기다리는 장치의 테이블이다.
 *           모든 항목이 KW_ENODEV를 반환하는 같은 함수를 가리키므로 이 장치의 클래스 함수를 호출하면 주소 0으로 뛰지 않고 요청이
 *           거부된다. 단, uint32_t를 반환하는 클래스 함수는 이때 규약상 ‘알 수 없음’ 값 대신 0xFFFFFFF2를 반환한다. 동적 로드
 *           드라이버가 맡을 수 있는 장치는 처음 사용하기 전에 kw_dev_get()을 호출한다. 이런 장치가 있는 이미지(KW_DT_NUM_UNBOUND
 *           > 0)에만 존재한다.
 */
#define KW_API_NONE_OPS 16u         /**<
     * \~english @brief its entries: the most operations that the table of a class can have.
     *           The core of every class asserts that its table is not longer
     * \~korean  @brief 이 테이블의 항목 수가 클래스 테이블의 최대 연산 수다.
     *           모든 클래스 코어가 자기 테이블이 이보다 길지 않은지 단언문으로 검사한다.
     */
extern const void *const kw_api_none[KW_API_NONE_OPS];

/* ---- generated tables (devicetree_generated.c) ----------------------------------------------------
 * 생성된 테이블(devicetree_generated.c) */
/**
 * \~english @brief A name and device pointer for existing callers. The generated registry stores separate names and indices.
 * \~korean  @brief 기존 호출자가 쓰는 이름과 장치 포인터 쌍이다. 생성된 장치 목록은 이름과 인덱스를 분리해 저장한다.
 */
struct kw_devname {
    const char *name;
    const struct kw_device *dev;
};
/**
 * \~english @brief One device that waits for a loadable driver: 12 bytes.
 * \~korean  @brief 동적 로드 드라이버를 기다리는 장치 하나로 크기는 12바이트다.
 */
struct kw_unbound {
    uint32_t compat;                /**<
         * \~english @brief KW_DT_COMPAT_<DRIVER>
         * \~korean  @brief KW_DT_COMPAT_<DRIVER> 값이다.
         */
    struct kw_device *dev;
    uint8_t api_ops;                /**<
         * \~english @brief number of mandatory operations of its class, 0 for class none: checked in drv->api
         * \~korean  @brief 클래스의 필수 연산 수다.
         *           none 클래스는 0이다. drv->api에서 검사한다.
         */
    uint16_t data_bytes;            /**<
         * \~english @brief size of what dev->data points at, 0 without data: cleared before every probe()
         * \~korean  @brief dev->data가 가리키는 데이터의 크기다.
         *           없으면 0이며 probe()를 호출할 때마다 그 전에 데이터를 지운다.
         */
};
#define KW_DEV_CF_ALWAYS_ON 0x01u   /**<
     * \~english @brief bit of kw_dev_cflags[]: kw_pm_suspend() leaves the device on
     * \~korean  @brief kw_dev_cflags[]의 비트다.
     *           설정하면 kw_pm_suspend()가 장치를 켜 둔다.
     */
/**
 * \~english @brief Alignment in bytes of the RAM that the firmware reserves for the data of a loadable driver ("data-words" of
 *           its binding).
 * \~korean  @brief 펌웨어가 동적 로드 드라이버의 데이터(바인딩의 "data-words")를 위해 확보하는 RAM의 정렬 단위다.
 *           바이트로 표시한다.
 */
#define KW_DEV_DATA_ALIGN   (KW_CFG_DMA_CACHE_LINE > 8 ? KW_CFG_DMA_CACHE_LINE : 8)

/* ---- life cycle -----------------------------------------------------------------------------------
 * 수명 주기 */
/**
 * \~english @brief Probes the devices of one phase in table order, providers first.
 *           phase 0: the early devices; boot, on the boot core, nothing blocks. phase 1: all others; thread. Returns the number
 *           of devices that failed (not counted: devices that are absent, KW_ENODEV, and devices that need a failed one), or
 *           KW_EBUSY: another sequence is running.
 * \~korean  @brief 한 단계에 속한 장치를 공급 장치부터 테이블 순서로 probe한다.
 *           phase 0은 초기 장치로 부팅 코어의 boot 문맥에서 실행하며 블록하는 동작이 없다. phase 1은 나머지 장치로 thread
 *           문맥에서 실행한다. 실패한 장치 수를 반환하되 존재하지 않는 장치(KW_ENODEV)와 실패한 장치에 의존하는 장치는 세지
 *           않는다. 다른 절차가 진행 중이면 KW_EBUSY를 반환한다.
 */
int kw_dev_init(uint32_t phase);

/**
 * \~english @brief The next three are read in place by built-in code and are real functions for a module (KW_THIN in
 *           kw/linker.h).
 * \~korean  @brief 아래 세 함수는 내장 코드에서 인라인으로 읽고 모듈에서는 실제 함수를 호출한다(kw/linker.h의 KW_THIN).
 */
/**
 * \~english @brief Returns the state of the device, KW_DEV_*.
 *           It may change right after. Any context.
 * \~korean  @brief 장치 상태 KW_DEV_*를 반환한다.
 *           반환 직후 바뀔 수 있다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
KW_THIN uint32_t kw_dev_state(const struct kw_device *dev);
/**
 * \~english @brief Returns 1 if the device is KW_DEV_READY, else 0.
 *           An operation asks twice: before it takes the lock of the driver, which probe() has created if the device was ever
 *           ready, and under the lock: suspend() and remove() take it, too, so that answer holds until it is released. Any
 *           context.
 * \~korean  @brief 장치가 KW_DEV_READY이면 1, 아니면 0을 반환한다.
 *           연산마다 드라이버 잠금을 잡기 전과 잡은 뒤 두 번 검사한다. 장치가 한 번이라도 준비됐다면 probe()가 이미 잠금을
 *           만들었다. suspend()와 remove()도 이 잠금을 잡으므로 잠금을 풀 때까지 두 번째 검사 결과가 유효하다. 어떤 실행
 *           문맥에서도 호출할 수 있다.
 */
KW_THIN int kw_dev_is_ready(const struct kw_device *dev);
/**
 * \~english @brief Returns the error (< 0) of a device that is KW_DEV_FAILED.
 *           Who has found that state gets the error, also while a sequence on another core tries the device again; 0 once that
 *           has made it ready, or its driver is gone. Any context.
 * \~korean  @brief KW_DEV_FAILED 상태인 장치의 오류(< 0)를 반환한다.
 *           이 상태를 확인한 호출자는 다른 코어가 장치를 재시도하는 동안에도 오류를 얻는다. 재시도로 장치가 준비되거나 드라이버가
 *           사라지면 0을 반환한다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
KW_THIN int kw_dev_error(const struct kw_device *dev);
#ifndef KW_MODULE_BUILD
KW_THIN uint32_t kw_dev_state(const struct kw_device *dev) { return dev != NULL ? dev->state->state : KW_DEV_UNBOUND; }
KW_THIN int kw_dev_is_ready(const struct kw_device *dev) { return dev != NULL && dev->state->state == KW_DEV_READY; }
KW_THIN int kw_dev_error(const struct kw_device *dev)
{
    kw_smp_mb();                        /**<
         * \~english @brief the state that the caller has read comes first
         * \~korean  @brief 호출자가 읽은 상태가 먼저다.
         */
    return dev != NULL ? dev->state->err : KW_EINVAL;
}
#endif

/**
 * \~english @brief Returns the device with this alias (a name of /aliases in the devicetree), or NULL.
 *           class_id: KW_CLASS_* of kw/class.h, then a device of another class is NULL, too; 0: any class. Built-in code uses the
 *           generated symbols instead; a module calls it once at its start. Any context.
 * \~korean  @brief 이 별칭(devicetree의 /aliases에 있는 이름)에 해당하는 장치를 반환하며 없으면 NULL이다.
 *           class_id에 kw/class.h의 KW_CLASS_*를 지정하면 다른 클래스 장치도 NULL로 처리한다. 0이면 모든 클래스가 대상이다. 내장
 *           코드는 생성된 심볼을 쓰고 모듈은 시작할 때 한 번 호출한다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
const struct kw_device *kw_dev_find_class(const char *name, uint32_t class_id);
/**
 * \~english @brief One-based device slot for a typed handle. Zero means no match. Valid only in this firmware image.
 * \~korean  @brief 타입별 핸들에 쓰는 1부터 시작하는 장치 번호다. 일치하는 장치가 없으면 0이다. 현재 이미지 안에서만 쓴다.
 */
uint8_t kw_dev_find_slot(const char *name, uint32_t class_id);
/**
 * \~english @brief Resolve a slot after checking its range and class. Returns NULL for an invalid slot or class.
 * \~korean  @brief 번호의 범위와 장치 종류를 검사한 뒤 포인터를 얻는다. 범위나 종류가 틀리면 NULL을 반환한다.
 */
const struct kw_device *kw_dev_resolve_slot(uint32_t slot, uint32_t class_id);
/**
 * \~english @brief The same for a device of any class.
 * \~korean  @brief 클래스에 관계없이 같은 방법으로 장치를 찾는다.
 */
static inline const struct kw_device *kw_dev_find(const char *name) { return kw_dev_find_class(name, 0u); }

#if KW_CFG_MODULES || defined(KW_MODULE_BUILD)
/**
 * \~english @brief What kw_dev_get() and kw_dev_put() below are in the code of a module, which passes an address of its own: the
 *           driver core notes the reference under the module that contains `self`, any address inside it.
 *           A return address would not tell who calls: a call at the end of a function is a jump on ARMv7-M, in a module and in
 *           the firmware alike.
 * \~korean  @brief 모듈 코드에서 아래 kw_dev_get()과 kw_dev_put()에 해당하는 함수다.
 *           모듈이 내부 주소 하나를 `self`로 넘기면 드라이버 코어는 그 주소가 속한 모듈에 참조를 기록한다. ARMv7-M에서는 모듈과
 *           펌웨어 모두 함수 끝의 호출이 점프로 바뀌므로 복귀 주소로는 호출자를 알 수 없다.
 */
/**
 * \~english @brief Takes a reference.
 *           Results of kw_dev_get(), and KW_EINVAL: `self` lies in no module. Any context.
 * \~korean  @brief 참조를 하나 얻는다.
 *           반환값은 kw_dev_get()과 같으며 `self`가 어느 모듈에도 속하지 않으면 KW_EINVAL이다. 어떤 실행 문맥에서도 호출할 수
 *           있다.
 */
int  kw_dev_get_from(const struct kw_device *dev, const void *self);
/**
 * \~english @brief Gives back a reference that this module holds on this device; if it holds none, nothing changes.
 *           Any context.
 * \~korean  @brief 이 모듈이 이 장치에 대해 보유한 참조를 하나 돌려준다.
 *           참조가 없으면 아무것도 바꾸지 않는다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
void kw_dev_put_from(const struct kw_device *dev, const void *self);
#endif

#ifdef KW_MODULE_BUILD
extern const char __kwm_self[];         /**<
     * \~english @brief scripts/kwmod.ld: start of the image of this module
     * \~korean  @brief scripts/kwmod.ld가 정한 이 모듈 이미지의 시작 주소다.
     */
#define KW_DEV_REF_ static inline __attribute__((always_inline))
#else
#define KW_DEV_REF_
#endif
/**
 * \~english @brief Takes a reference: until kw_dev_put() the driver of the device cannot be unregistered, so its module stays
 *           loaded.
 *           For the user of a device that a loadable driver may serve: once before its first class call. The device can still be
 *           suspended. Returns KW_OK on success, KW_EINVAL for an unregistered pointer in a populated registry,
 *           KW_ENODEV for an empty registry or a device that is waiting for its driver or not ready, KW_EBUSY when
 *           255 references exist; KW_ENOMEM, only in the code of a module: modules hold 8 references already. The references of
 *           the firmware are only counted. Those of a module are noted under it, whatever thread or handler runs its code, and
 *           its unload gives back what it has forgotten. Any context.
 * \~korean  @brief 참조를 얻는다.
 *           kw_dev_put() 전에는 장치 드라이버를 등록 해제할 수 없어 해당 모듈이 로드된 채로 남는다. 동적 로드 드라이버가 맡을 수
 *           있는 장치는 첫 클래스 함수 호출 전에 한 번 호출한다. 장치는 여전히 일시 중지될 수 있고 이때 클래스 함수는 KW_ENODEV를
 *           반환한다. 성공하면 KW_OK다. 장치 목록에 없는 포인터는 KW_EINVAL, 목록이 비었거나 장치가 준비되지 않았으면
 *           KW_ENODEV, 이미 참조가 255개면 KW_EBUSY다.
 *           모듈 코드에서만 모듈들이 이미 참조 8개를 보유하면 KW_ENOMEM이다. 펌웨어의 참조는 수만 센다. 모듈의 참조는 코드를
 *           실행한 스레드나 핸들러와 관계없이 해당 모듈에 기록하며 미처 돌려주지 못한 참조는 언로드 때 반환한다. 어떤 실행
 *           문맥에서도 호출할 수 있다.
 */
KW_DEV_REF_ int kw_dev_get(const struct kw_device *dev);
/**
 * \~english @brief Gives back one reference of kw_dev_get(); a module only one that it holds itself.
 *           Any context.
 * \~korean  @brief kw_dev_get()으로 얻은 참조 하나를 돌려준다.
 *           모듈은 자신이 보유한 참조만 돌려줄 수 있다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
KW_DEV_REF_ void kw_dev_put(const struct kw_device *dev);
#ifdef KW_MODULE_BUILD
KW_DEV_REF_ int kw_dev_get(const struct kw_device *dev) { return kw_dev_get_from(dev, __kwm_self); }
KW_DEV_REF_ void kw_dev_put(const struct kw_device *dev) { kw_dev_put_from(dev, __kwm_self); }
#endif
#undef KW_DEV_REF_

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/* ---- for the unload of a module -------------------------------------------------------------------
 * 모듈 언로드용 */
/**
 * \~english @brief Both take the address range [lo, hi) of the block of the module.
 *           For the module loader. Thread.
 * \~korean  @brief 두 함수 모두 모듈 블록의 주소 범위 [lo, hi)를 받는다.
 *           모듈 로더가 스레드에서 호출한다.
 */

/**
 * \~english @brief When no thread of the module is left: gives back every reference that its code still holds.
 *           Returns their number.
 * \~korean  @brief 모듈의 스레드가 하나도 남지 않았을 때 모듈 코드가 아직 보유한 참조를 모두 돌려주고 그 수를 반환한다.
 */
uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi);
/**
 * \~english @brief While threads of the module may still run, behind kw_driver_unregister_range(): cancels what would call into
 *           the module later: receive callbacks (class serial), targets (i2c), channels (dma), alarms of timers.
 *           Returns their number. A result other than 0 means "ask again": a callback may still be on its way, or belongs to a
 *           device that is suspended, where it can only be cancelled after kw_pm_resume().
 * \~korean  @brief kw_driver_unregister_range() 이후 모듈 스레드가 아직 실행될 수 있을 때 나중에 모듈을 호출할 수 있는 수신
 *           콜백(serial 클래스), 타깃(i2c), 채널(dma), 타이머 알람을 취소한다.
 *           그 수를 반환한다. 결과가 0이 아니면 다시 호출해야 한다. 콜백 호출이 이미 진행 중이거나 장치가 일시 중지돼
 *           kw_pm_resume() 이후에야 취소할 수 있기 때문이다.
 */
uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi);
#endif

/* ---- power management -----------------------------------------------------------------------------
 * 전원 관리 */
/**
 * \~english @brief Suspends every ready device but the always-on ones, consumers first.
 *           KW_OK; else the first refusal: what was suspended has been resumed; KW_EBUSY: another sequence is running. Thread.
 * \~korean  @brief 항상 켜 두는 장치를 제외한 모든 준비된 장치를 소비 장치부터 일시 중지한다.
 *           성공하면 KW_OK, 실패하면 이미 중지한 장치를 재개하고 첫 거부 사유를 반환한다. 다른 절차가 진행 중이면 KW_EBUSY다.
 *           스레드에서 호출한다.
 */
int kw_pm_suspend(void);
/**
 * \~english @brief Resumes every suspended device, providers first.
 *           Returns the number of devices that failed, or KW_EBUSY: another sequence is running. Thread.
 * \~korean  @brief 일시 중지한 장치를 공급 장치부터 모두 재개한다.
 *           실패한 장치 수를 반환하며 다른 절차가 진행 중이면 KW_EBUSY다. 스레드에서 호출한다.
 */
int kw_pm_resume(void);

/* ---- drivers in loadable modules ------------------------------------------------------------------
 * 동적으로 로드하는 모듈의 드라이버 */
#if KW_CFG_DRIVER_MODULES
/**
 * \~english @brief Binds a loadable driver to every waiting device with the id `compat` (KW_DT_COMPAT_<DRIVER>) whose providers
 *           are ready: the table of the driver is hung on the device, then probe() runs.
 *           KW_OK: at least one more device is bound. Otherwise nothing new is bound and the result is
 *             KW_EINVAL   no probe(), no table or a mandatory operation of the class is NULL, a table for a device of class none,
 *                         or the device has interrupt lines and the driver no isr(): found before any probe() of the device
 *             KW_EEXIST   the driver serves a device since an earlier call, and there is no other one for it now
 *             KW_ENODEV   the driver serves no device: there is none with this id, each is bound to another driver, or its
 *                         providers are not ready
 *             KW_EBUSY    another sequence is running
 *           other       the first error of probe() A device whose probe failed is KW_DEV_FAILED and is tried again by the next
 *                       call. The data of the device is cleared before every probe(). Thread. The driver of a class calls
 *                       kw_<class>_driver_register() instead (same contract): its export key covers the operations table of the
 *                       class.
 * \~korean  @brief ID가 `compat`(KW_DT_COMPAT_<DRIVER>)이고 공급 장치가 준비된 모든 대기 장치에 동적 로드 드라이버를 연결한다.
 *           드라이버 테이블을 장치에 먼저 연결한 다음 probe()를 실행한다. 새로 연결한 장치가 하나라도 있으면 KW_OK다. 그 외에는
 *           새로 연결하지 않고 다음 결과를 반환한다. probe()나 테이블이 없거나 클래스 필수 연산이 NULL이거나 none 클래스 장치에
 *           테이블이 있거나 인터럽트 라인이 있는 장치의 드라이버에 isr()이 없으면 KW_EINVAL이다. 이 검사는 장치의 첫 probe() 전에
 *           한다. 이전 호출에서 연결한 장치가 있고 지금 더 연결할 장치가 없으면 KW_EEXIST다. 이 ID의 장치가 없거나 모두 다른
 *           드라이버에 연결됐거나 공급 장치가 준비되지 않아 담당 장치가 하나도 없으면 KW_ENODEV다. 다른 절차가 진행 중이면
 *           KW_EBUSY, 그 외에는 probe()의 첫 오류다. probe가 실패한 장치는 KW_DEV_FAILED가 되며 다음 호출에서 재시도한다. 매번
 *           probe() 전에 장치 데이터를 지운다. 스레드에서 호출한다. 클래스 드라이버는 같은 규약을 따르는
 *           kw_<class>_driver_register()를 쓴다. 이 함수의 내보내기 키에는 클래스의 연산 테이블도 포함된다.
 */
int kw_driver_register(const struct kw_driver *drv, uint32_t compat);
/**
 * \~english @brief Calls remove() for all devices of the driver in reverse probe order; they wait for a driver again.
 *           KW_OK; KW_EINVAL: drv is NULL; KW_ENODEV: no device is bound to it; KW_EBUSY: the driver must stay loaded, because
 *             - one of its devices is referenced, suspended or needed by a bound device of another driver, or another sequence is
 *               running: nothing has changed;
 *             - or a thread still owns the lock of the class of a device (kw_drv_class_part() in kw/drv_os.h) or waits for it,
 *               KW_CFG_MOD_KILL_WAIT_MS after remove(): the devices are KW_DEV_FAILED with this error and stay bound until a
 *               later
 *               call finds that the thread has left.
 *           Thread.
 * \~korean  @brief 이 드라이버의 모든 장치에 probe 역순으로 remove()를 호출한다.
 *           장치는 다시 드라이버를 기다린다. 성공하면 KW_OK, drv가 NULL이면 KW_EINVAL, 연결된 장치가 없으면 KW_ENODEV다.
 *           드라이버를 계속 로드해야 하면 KW_EBUSY다. 장치에 참조가 있거나 일시 중지됐거나 다른 드라이버에 연결된 장치가 이
 *           장치를 필요로 하거나 다른 절차가 진행 중이면 아무것도 바꾸지 않는다. remove() 후 KW_CFG_MOD_KILL_WAIT_MS가 지나도
 *           장치의 클래스 잠금(kw/drv_os.h의 kw_drv_class_part())을 소유하거나 기다리는 스레드가 있으면 장치는 이 오류와 함께
 *           KW_DEV_FAILED가 되고 이후 호출에서 스레드가 떠난 것을 확인할 때까지 연결을 유지한다. 스레드에서 호출한다.
 */
int kw_driver_unregister(const struct kw_driver *drv);
/**
 * \~english @brief The same for every driver object that lies in [lo, hi), all or nothing: for the module loader, before the
 *           module's exit().
 *           KW_OK also when no device is bound to such a driver. Thread.
 * \~korean  @brief [lo, hi)에 있는 모든 드라이버 객체에 같은 처리를 한다.
 *           전부 처리하거나 하나도 처리하지 않는다. 모듈 로더가 모듈의 exit() 전에 호출한다. 해당 드라이버에 연결된 장치가 없어도
 *           KW_OK다. 스레드에서 호출한다.
 */
int kw_driver_unregister_range(const void *lo, const void *hi);
#else
static inline int kw_driver_unregister_range(const void *lo, const void *hi) { (void)lo; (void)hi; return KW_OK; }
#endif

/* ---- interrupts -----------------------------------------------------------------------------------
 * 인터럽트 */
/**
 * \~english @brief Interrupt lines belong to the driver core; a driver never switches one.
 *           They go on when probe() or resume() has succeeded, and off, with no handler left running, after suspend() and before
 *           remove(). A line or priority that the controller refuses fails the device; if probe() had succeeded, the core then
 *           calls remove(). Inside probe(), resume() and remove() kw_drv_wait() polls.
 * \~korean  @brief 인터럽트 라인은 드라이버 코어가 관리하며 드라이버가 직접 켜거나 끄지 않는다.
 *           probe() 또는 resume() 성공 후 켠다. suspend() 후와 remove() 전에는 라인을 끄고 실행 중인 핸들러가 없도록 한다.
 *           컨트롤러가 라인이나 우선순위를 거부하면 장치가 실패 상태가 되고 probe()가 성공했었다면 코어가 remove()를 호출한다.
 *           probe(), resume(), remove() 안에서는 kw_drv_wait()가 폴링한다.
 */

/**
 * \~english @brief Serves an external line: calls isr() of the device on it (kw_irq_devs[]).
 *           For the interrupt entry of the architecture: interrupt, on the assigned core, for an enabled line: a device
 *           whose lines are off may have no driver, and the dispatch does not ask. A line without a device, or whose handler
 *           reports "no work" KW_IRQ_IDLE_LIMIT times in a row (counted per line, from zero whenever the core switches the line
 *           on), is disabled and counted; on a board with lines of hardware without a driver, kw_soc_irq() of kw/drv_arch.h is
 *           asked first.
 * \~korean  @brief 외부 라인을 처리하기 위해 해당 라인 장치의 isr()을 호출한다(kw_irq_devs[]).
 *           아키텍처의 인터럽트 진입 코드가 담당 코어의 인터럽트 문맥에서 켜진 라인에 대해 호출한다. 라인이 꺼진
 *           장치는 드라이버가 없을 수 있으며 디스패치는 이를 검사하지 않는다. 장치가 없는 라인이나 핸들러가 연속으로
 *           KW_IRQ_IDLE_LIMIT번 처리할 일이 없다고 보고한 라인은 끄고 개수를 센다. 연속 횟수는 라인마다 코어가 라인을 켤 때 0부터
 *           센다. 드라이버가 없는 하드웨어의 라인이 있는 보드는 먼저 kw/drv_arch.h의 kw_soc_irq()에 처리를 요청한다.
 */
void kw_irq_dispatch(uint32_t line);
#define KW_IRQ_IDLE_LIMIT 100u
extern uint32_t kw_irq_spurious;        /**<
     * \~english @brief number of lines that were disabled for that reason
     * \~korean  @brief 위의 이유로 끈 라인 수다.
     */
extern uint16_t kw_irq_spurious_line;   /**<
     * \~english @brief the last one
     * \~korean  @brief 마지막 항목
     */

/* ---- for class headers and class cores ------------------------------------------------------------
 * 클래스 헤더와 클래스 코어용 */
/**
 * \~english @brief KW_API(dev, type): the operations of the device, const type * (type: struct kw_<class>_ops).
 *           A class function is one jump through it, KW_API(dev, struct kw_x_ops)->go(dev), and does not ask for the state: the
 *           driver does, under its lock. Any context. With KW_CFG_DRIVER_DEBUG a call to a device that is not ready is counted,
 *           and made all the same. Not in a module build: a module calls the real class functions of the firmware (KW_THIN in
 *           kw/linker.h) and reads no table.
 * \~korean  @brief KW_API(dev, type)은 장치의 연산 테이블을 const type *로 제공한다.
 *           type은 struct kw_<class>_ops다. 클래스 함수는 KW_API(dev, struct kw_x_ops)->go(dev)처럼 이 테이블을 통해 한 번
 *           점프하며 상태 검사는 드라이버가 잠금을 잡은 상태에서 한다. 어떤 실행 문맥에서도 호출할 수 있다. KW_CFG_DRIVER_DEBUG를
 *           켜면 준비되지 않은 장치에 대한 호출 수를 세고 호출 자체는 그대로 수행한다. 모듈 빌드에서는 쓰지 않는다. 모듈은
 *           펌웨어의 실제 클래스 함수를 호출하며(kw/linker.h의 KW_THIN) 테이블을 읽지 않는다.
 */
#if KW_CFG_DRIVER_DEBUG && !defined(KW_MODULE_BUILD)
extern uint32_t kw_dev_unready_calls;               /**<
     * \~english @brief class calls to devices that were not ready
     * \~korean  @brief 준비되지 않은 장치에 대한 클래스 함수 호출 수다.
     */
extern const struct kw_device *kw_dev_unready_last; /**<
     * \~english @brief the device of the last one
     * \~korean  @brief 마지막 호출의 대상 장치다.
     */
/**
 * \~english @brief Behind KW_API(): counts, and returns dev->api.
 *           Any context.
 * \~korean  @brief KW_API() 내부에서 호출 수를 세고 dev->api를 반환한다.
 *           어떤 실행 문맥에서도 호출할 수 있다.
 */
const void *kw_dev_api(const struct kw_device *dev);
#define KW_API(dev, type) ((const type *)kw_dev_api(dev))
#else
#define KW_API(dev, type) ((const type *)(dev)->api)
#endif

/* Use on a parameter, before the first access to its fields. Modules call the same checks in the firmware.
 * 장치 필드를 처음 읽기 전에 매개변수를 검사한다. 모듈은 펌웨어에서 동일한 검사를 거친다. */
#if defined(KW_DT_HAS_REGISTRY) && !defined(KW_MODULE_BUILD)
#include <devicetree_generated.h>
#define KW_DEVICE_IS(kind, dev) KW_DT_IS_##kind(dev)
#else
/* A stand-alone driver can be built without a board or a device registry.
 * 보드나 장치 목록 없이 독립 드라이버를 빌드할 수도 있다. */
#define KW_DEVICE_IS(kind, dev) ((dev) != NULL)
#endif
#define KW_DEVICE_REQUIRE(kind, dev) do { if (!KW_DEVICE_IS(kind, dev)) return KW_EINVAL; } while (0)

#endif /* KW_CFG_DRIVER_MODEL / KW_CFG_DRIVER_MODEL 설정 */

#endif /* KW_DEVICE_H / KW_DEVICE_H 헤더 가드 끝. */

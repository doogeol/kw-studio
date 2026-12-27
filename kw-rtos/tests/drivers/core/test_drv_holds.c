/* Host test of what the driver core keeps for modules: the references that their code holds on devices, and the callbacks
 * that they leave at devices. One host thread, no hardware. With and without loadable drivers: the module that holds a
 * reference needs no driver of its own.
 *
 * Two "modules" are functions in sections of their own. As the code of kw/device.h does in a module, they pass an address
 * inside the module to the driver core. Their calls end the function, so the compiler makes jumps of them and the return
 * address is that of the caller, which lies in no module, as on ARMv7-M. The cores of the classes with callbacks and a
 * timer driver are part of this file.
 * 드라이버 코어가 모듈을 위해 관리하는 장치 참조와 장치에 남긴 콜백을 호스트에서 시험한다. 하드웨어 없이 호스트 스레드 하나로
 * 실행한다. 참조를 잡는 모듈에 자체 드라이버는 필요 없으므로 로드 가능 드라이버가 있을 때와 없을 때 모두 시험한다. 두 "모듈"은
 * 각각 별도 섹션의 함수다. 모듈 안의 kw/device.h 코드처럼 모듈 내부 주소를 드라이버 코어에 넘긴다. 이 호출이 함수의 마지막이라
 * 컴파일러가 점프로 바꾼다. 따라서 ARMv7-M에서처럼 복귀 주소는 어느 모듈에도 속하지 않는 호출자 쪽 주소다. 콜백이 있는
 * 클래스의 코어와 타이머 드라이버도 이 파일에 포함된다. */
#include <stdio.h>
#include <string.h>
#include <kw/kw.h>
#include <kw/device.h>
#include "core/kw_core.h"
#include "devicetree_generated.h"
#include <kw/dtcfg/hodma.h>
#include <kw/dtcfg/hoi2c.h>
#include <kw/dtcfg/hoserial.h>
#include <kw/dtcfg/hotimer.h>
#include <kw/dtcfg/hotmod.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- class "timer", as far as an alarm needs it --------------------------------------------------------
 * 알람에 필요한 범위의 "timer" 클래스 */
typedef int (*timer_op_t)(const struct kw_device *dev);
struct kw_timer_ops {
    timer_op_t set_alarm, cancel_alarm;
    timer_op_t other[KW_API_NONE_OPS - 2u];         /* the class may have any number of mandatory operations
                                                     * 클래스의 필수 연산 수는 제한이 없다. */
};
static uint32_t armed, cancels;                     /* armed: one bit per timer / armed는 타이머마다 한 비트를 쓴다. */
static uint32_t asked_in_vain;                      /* cancel_alarm() of a device that was not ready: it may have no clock
                                                     * 준비되지 않은 장치에 대한 cancel_alarm()이다. 클록이 없을 수 있다. */
static int in_suspend;                              /* result of kw_dev_cb_purge() inside a sequence, -1: not asked
                                                     * 작업 순서 안에서 kw_dev_cb_purge()를 호출한 결과다. -1이면 호출하지
                                                     * 않았다. */
static int ask_in_suspend;

static uint32_t bit_of(const struct kw_device *dev)
{
    uint32_t i;

    for (i = 0; kw_devices[i] != dev; i++)
        ;
    return 1u << i;
}
static int tm_other(const struct kw_device *dev) { (void)dev; return KW_ENOTSUP; }
static int tm_set(const struct kw_device *dev) { armed |= bit_of(dev); return KW_OK; }
static int tm_cancel(const struct kw_device *dev)
{
    if (!kw_dev_is_ready(dev)) {
        asked_in_vain++;
        return KW_ENODEV;                           /* driver rule 6 / 드라이버 규칙 6 */
    }
    cancels++;
    armed &= ~bit_of(dev);
    return KW_OK;
}
static int tm_probe(const struct kw_device *dev) { (void)dev; return KW_OK; }
static void tm_remove(const struct kw_device *dev) { armed &= ~bit_of(dev); }       /* it stops everything it started
     * 시작한 모든 것을 멈춘다. */
static int tm_suspend(const struct kw_device *dev)
{
    (void)dev;
    if (ask_in_suspend)
        in_suspend = (int)kw_dev_cb_purge(1, UINTPTR_MAX);
    return KW_OK;
}
static int (*hook)(const struct kw_device *dev);    /* the callback of a module, in the handler of the timer
                                                     * 타이머 핸들러에서 실행되는 모듈의 콜백 */
static int hook_result, hook_in_isr;
static int tm_isr(const struct kw_device *dev)
{
    if (hook != NULL) {
        hook_in_isr = kw_is_in_isr();
        hook_result = hook(dev);
    }
    return 1;
}
#define TIMER_API { .set_alarm = tm_set, .cancel_alarm = tm_cancel, \
    .other = { tm_other, tm_other, tm_other, tm_other, tm_other, tm_other, tm_other, tm_other, tm_other, tm_other, \
               tm_other, tm_other, tm_other, tm_other } }
const struct kw_timer_ops hotimer_api = TIMER_API;
const struct kw_driver kw_drv_hotimer = {
    .isr = tm_isr, .probe = tm_probe, .remove = tm_remove, .suspend = tm_suspend, .api = &hotimer_api,
};

/* The real copy of the class function, which exists in every image with modules.
 * 모듈이 있는 모든 이미지에 존재하는 실제 클래스 함수 */
int kw_hwtimer_cancel_alarm(const struct kw_device *dev);
int kw_hwtimer_cancel_alarm(const struct kw_device *dev) { return KW_API(dev, struct kw_timer_ops)->cancel_alarm(dev); }

/* What a module gets as kw_hwtimer_set_alarm(); cb: the callback of the alarm, a function of the module.
 * 모듈에서 kw_hwtimer_set_alarm()으로 받는 함수다. cb는 모듈 함수인 알람 콜백이다. */
static __attribute__((noinline)) int timer_mod_set_alarm(const struct kw_device *dev, int (*cb)(const struct kw_device *dev))
{
    if (kw_dev_hold_mark(dev, (const void *)(uintptr_t)cb) != KW_OK)
        return KW_EPERM;
    return KW_API(dev, struct kw_timer_ops)->set_alarm(dev);
}

/* ---- classes "serial", "i2c" and "dma": one callback of each of two modules ------------------------------
 * "serial", "i2c", "dma" 클래스에 두 모듈의 콜백을 하나씩 둔다. */
struct kw_serial_ops { int (*none)(const struct kw_device *dev); };
struct kw_i2c_ops { int (*none)(const struct kw_device *dev); };
struct kw_dma_ops { int (*none)(const struct kw_device *dev); };
const struct kw_serial_ops hoserial_api = { tm_other };
const struct kw_i2c_ops hoi2c_api = { tm_other };
const struct kw_dma_ops hodma_api = { tm_other };
const struct kw_driver kw_drv_hoserial = { .probe = tm_probe, .api = &hoserial_api };
const struct kw_driver kw_drv_hoi2c = { .probe = tm_probe, .api = &hoi2c_api };
const struct kw_driver kw_drv_hodma = { .probe = tm_probe, .api = &hodma_api };

static uintptr_t callbacks[3][2];                   /* class, module: an address in the module, or 0
                                                     * 클래스와 모듈. 모듈 안의 주소 또는 0이다. */
static uint32_t purge(uint32_t class_index, uintptr_t lo, uintptr_t hi)
{
    uint32_t i, n = 0;

    for (i = 0; i < 2u; i++)
        if (callbacks[class_index][i] >= lo && callbacks[class_index][i] < hi) {
            callbacks[class_index][i] = 0;
            n++;
        }
    return n;
}
uint32_t kw_serial_purge(uintptr_t lo, uintptr_t hi);
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi);
uint32_t kw_dma_purge(uintptr_t lo, uintptr_t hi);
uint32_t kw_serial_purge(uintptr_t lo, uintptr_t hi) { return purge(0, lo, hi); }
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi) { return purge(1, lo, hi); }
uint32_t kw_dma_purge(uintptr_t lo, uintptr_t hi) { return purge(2, lo, hi); }

/* ---- two modules -----------------------------------------------------------------------------------------
 * 모듈 두 개 */
#ifdef __APPLE__
#define MODULE(m) __attribute__((noinline, section("__TEXT,__mod_" #m ",regular,pure_instructions")))
#define BOUND(m, end) __asm__("section$" #end "$__TEXT$__mod_" #m)
extern const char a_lo[] BOUND(a, start), a_hi[] BOUND(a, end), b_lo[] BOUND(b, start), b_hi[] BOUND(b, end);
#else
#define MODULE(m) __attribute__((noinline, section("mod_" #m)))
extern const char a_lo[] __asm__("__start_mod_a"), a_hi[] __asm__("__stop_mod_a");
extern const char b_lo[] __asm__("__start_mod_b"), b_hi[] __asm__("__stop_mod_b");
#endif
#define A (uintptr_t)a_lo, (uintptr_t)a_hi
#define B (uintptr_t)b_lo, (uintptr_t)b_hi
/* Functions of the firmware that take and give back a reference for their caller, as kw_dma_request() and kw_dma_release()
 * do. The second one ends in kw_dev_put().
 * kw_dma_request()와 kw_dma_release()처럼 호출자를 대신해 참조를 잡고 돌려주는 펌웨어 함수다. 두 번째 함수는 kw_dev_put()으로
 * 끝난다. */
static __attribute__((noinline)) int fw_request(const struct kw_device *dev) { return kw_dev_get(dev); }
static __attribute__((noinline)) void fw_release(const struct kw_device *dev) { kw_dev_put(dev); }
#define CODE(m) \
static MODULE(m) int m##_get(const struct kw_device *dev) { return kw_dev_get_from(dev, m##_lo + 1); } \
static MODULE(m) void m##_put(const struct kw_device *dev) { kw_dev_put_from(dev, m##_lo + 1); } \
static MODULE(m) int m##_alarm(const struct kw_device *dev) { return timer_mod_set_alarm(dev, m##_get); }
CODE(a)
CODE(b)
static MODULE(a) int a_request(const struct kw_device *dev) { return fw_request(dev); }
static MODULE(a) void a_release(const struct kw_device *dev) { fw_release(dev); }

#define TM0 (&kw_dev_tm0)
#define TM1 (&kw_dev_tm1)
#define SER (&kw_dev_ser0)
#define REFS(dev) ((dev)->state->refs)
#define ARMED(dev) ((armed & bit_of(dev)) != 0u)

/* All devices ready, nothing held, nothing armed.
 * 모든 장치가 준비되었으며 보유한 참조나 설정된 알람은 없다. */
static void start(void)
{
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof(struct kw_devstate));
    armed = 0; cancels = 0; asked_in_vain = 0; hook = NULL; ask_in_suspend = 0; in_suspend = -1;
    memset(callbacks, 0, sizeof callbacks);
    kw_stub_module(0, a_lo, a_hi);
    kw_stub_module(1, b_lo, b_hi);
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(TM0) && kw_dev_is_ready(TM1) && kw_dev_is_ready(SER));
}

/* How many more references the modules can take: the rest of the table. Leaves it as it was.
 * 표의 남은 공간, 즉 모듈이 더 잡을 수 있는 참조 수다. 표는 원래대로 둔다. */
static uint32_t room(void)
{
    uint32_t n = 0, i;

    while (n < 100u && b_get(SER) == KW_OK)
        n++;
    for (i = 0; i < n; i++)
        b_put(SER);
    return n;
}

/* ---- references --------------------------------------------------------------------------------------------
 * 참조 */
static void test_owner(void)
{
    uint32_t i;

    start();
    CHECK(a_lo < a_hi && b_lo < b_hi && room() == 8);
    /* firmware code: never noted, also more often than the table has entries, and nobody else gives it back
     * 펌웨어 코드의 참조는 표의 항목 수보다 많이 잡아도 기록하지 않으며 다른 쪽이 돌려주지 않는다. */
    for (i = 0; i < 9u; i++)
        CHECK(kw_dev_get(TM0) == KW_OK);
    CHECK(REFS(TM0) == 9 && room() == 8 && kw_dev_purge(A) == 0 && kw_dev_purge(1, UINTPTR_MAX) == 0 && REFS(TM0) == 9);
    a_put(TM0);
    CHECK(REFS(TM0) == 9);                      /* a module cannot give back what it does not hold
                                                 * 모듈은 보유하지 않은 참조를 돌려줄 수 없다. */
    for (i = 0; i < 9u; i++)
        kw_dev_put(TM0);
    CHECK(REFS(TM0) == 0);

    /* a module: what one call takes, another one of the same module gives back, whoever runs the code
     * 모듈 코드를 누가 실행하든 한 호출에서 잡은 참조를 같은 모듈의 다른 호출에서 돌려준다. */
    CHECK(a_get(TM0) == KW_OK && REFS(TM0) == 1 && room() == 7);
    b_put(TM0);                                 /* another module / 다른 모듈 */
    a_put(TM1);                                 /* another device / 다른 장치 */
    CHECK(REFS(TM0) == 1 && REFS(TM1) == 0 && room() == 7);
    a_put(TM0);
    CHECK(REFS(TM0) == 0 && room() == 8);
    a_put(TM0);
    CHECK(REFS(TM0) == 0 && room() == 8);

    /* taken by the module's callback in an interrupt handler, given back in a thread
     * 인터럽트 핸들러에서 모듈 콜백이 잡아 스레드에서 돌려준다. */
    hook = a_get;
    kw_sim_irq_raise(KW_DT_TM1_IRQ);
    kw_sim_time_advance(1);
    CHECK(hook_in_isr == 1 && hook_result == KW_OK && REFS(TM1) == 1 && room() == 7);
    hook = NULL;
    a_put(TM1);
    CHECK(REFS(TM1) == 0 && room() == 8);

    /* an address that lies in no module takes nothing and gives nothing back
     * 어느 모듈에도 속하지 않는 주소로는 참조를 잡지도 돌려주지도 않는다. */
    CHECK(a_get(TM0) == KW_OK && kw_dev_get(TM0) == KW_OK);
    CHECK(kw_dev_get_from(TM0, (const void *)(uintptr_t)test_owner) == KW_EINVAL && kw_dev_get_from(TM0, NULL) == KW_EINVAL);
    CHECK(REFS(TM0) == 2 && room() == 7);
    kw_dev_put_from(TM0, (const void *)(uintptr_t)test_owner);
    kw_dev_put_from(TM0, NULL);
    CHECK(REFS(TM0) == 2 && room() == 7);
    kw_dev_put(TM0);
    a_put(TM0);
    CHECK(REFS(TM0) == 0 && room() == 8);
}

/* The firmware takes a reference for a module that calls it, and gives it back by itself.
 * 펌웨어가 자신을 호출한 모듈을 위해 참조를 잡고 직접 돌려준다. */
static void test_firmware_for_a_module(void)
{
    start();
    CHECK(a_request(TM0) == KW_OK && REFS(TM0) == 1 && room() == 8);        /* counted, not noted
         * 개수는 세지만 표에 기록하지 않는다. */
    a_release(TM0);
    CHECK(REFS(TM0) == 0 && room() == 8);
    /* beside a hold of the module itself, which stays
     * 모듈이 직접 잡은 참조도 있으며 그 참조는 남는다. */
    CHECK(a_get(TM0) == KW_OK && a_request(TM0) == KW_OK && REFS(TM0) == 2 && room() == 7);
    a_release(TM0);
    CHECK(REFS(TM0) == 1 && room() == 7);
    a_put(TM0);
    CHECK(REFS(TM0) == 0 && room() == 8);
    /* the module goes in between: its hold is given back, that of the firmware is not
     * 그사이 모듈이 내려가면 모듈의 참조만 반환하고 펌웨어의 참조는 그대로 둔다. */
    CHECK(a_get(TM0) == KW_OK && a_request(TM0) == KW_OK && kw_dev_purge(A) == 1 && REFS(TM0) == 1);
    a_release(TM0);
    CHECK(REFS(TM0) == 0 && room() == 8 && kw_sim_violations == 0);
}

static void test_refused(void)
{
    uint32_t i, ok = 0;

    start();
    /* the table is full: the ninth is refused and changes nothing; the firmware is not affected
     * 표가 가득 차면 아홉 번째 요청은 거부되고 아무것도 바뀌지 않는다. 펌웨어에는 영향이 없다. */
    for (i = 0; i < 8u; i++)
        ok += (i & 1u ? a_get(TM0) : b_get(TM1)) == KW_OK;
    CHECK(ok == 8 && a_get(TM0) == KW_ENOMEM && REFS(TM0) == 4 && REFS(TM1) == 4);
    CHECK(kw_dev_get(TM0) == KW_OK && REFS(TM0) == 5);
    kw_dev_put(TM0);
    b_put(TM1);
    CHECK(a_get(TM0) == KW_OK && REFS(TM0) == 5 && REFS(TM1) == 3 && a_get(TM0) == KW_ENOMEM);
    CHECK(kw_dev_purge(A) == 5 && kw_dev_purge(B) == 3 && REFS(TM0) == 0 && REFS(TM1) == 0 && room() == 8);
    /* a device that is not ready, a counter that is full: no entry is used up
     * 장치가 준비되지 않았거나 카운터가 가득 차면 표의 항목을 소모하지 않는다. */
    TM0->state->state = KW_DEV_FAILED;
    CHECK(a_get(TM0) == KW_ENODEV && room() == 8);
    TM0->state->state = KW_DEV_READY;
    TM0->state->refs = 255;
    CHECK(a_get(TM0) == KW_EBUSY && REFS(TM0) == 255 && room() == 8);
    TM0->state->refs = 0;
}

static void test_purge(void)
{
    start();
    /* a program is killed: what its code held is given back, and nothing else
     * 프로그램이 강제 종료되면 그 코드가 잡은 참조만 돌려준다. */
    CHECK(a_get(TM0) == KW_OK && a_get(TM0) == KW_OK && a_get(TM1) == KW_OK && b_get(TM0) == KW_OK && kw_dev_get(TM0) == KW_OK);
    CHECK(REFS(TM0) == 4 && REFS(TM1) == 1);
    CHECK(kw_dev_purge((uintptr_t)a_hi, (uintptr_t)a_hi) == 0 && REFS(TM0) == 4);
    CHECK(kw_dev_purge(A) == 3 && REFS(TM0) == 2 && REFS(TM1) == 0 && kw_dev_purge(A) == 0 && REFS(TM0) == 2);
    CHECK(room() == 7 && kw_dev_purge(B) == 1 && REFS(TM0) == 1 && room() == 8);
    kw_dev_put(TM0);
    CHECK(REFS(TM0) == 0 && kw_sim_violations == 0);
}

/* ---- callbacks ---------------------------------------------------------------------------------------------
 * 콜백 */
static void test_alarm(void)
{
    start();
    /* only a module that holds the device sets an alarm
     * 장치 참조를 보유한 모듈만 알람을 설정한다. */
    CHECK(kw_dev_hold_mark(TM0, (const void *)test_alarm) == KW_ENOENT && a_alarm(TM0) == KW_EPERM && armed == 0);
    CHECK(kw_dev_get(TM0) == KW_OK && kw_dev_hold_mark(TM0, (const void *)test_alarm) == KW_ENOENT);    /* not noted: not marked
         * 기록되지 않아 표시도 없다. */
    kw_dev_put(TM0);
    CHECK(a_get(TM1) == KW_OK && a_alarm(TM0) == KW_EPERM && b_alarm(TM1) == KW_EPERM && armed == 0);
    a_put(TM1);
    CHECK(a_alarm(TM1) == KW_EPERM && room() == 8);
    /* it is cancelled for its module only, once; the reference is another matter
     * 해당 모듈의 알람만 한 번 취소한다. 참조는 별개다. */
    CHECK(a_get(TM0) == KW_OK && a_alarm(TM0) == KW_OK && a_alarm(TM0) == KW_OK && b_get(TM1) == KW_OK && b_alarm(TM1) == KW_OK);
    CHECK(ARMED(TM0) && ARMED(TM1) && room() == 6);
    CHECK(kw_dev_cb_purge(A) == 1 && !ARMED(TM0) && ARMED(TM1) && cancels == 1 && REFS(TM0) == 1);
    CHECK(kw_dev_cb_purge(A) == 0 && cancels == 1 && kw_dev_purge(A) == 1 && REFS(TM0) == 0 && room() == 7);
    /* the module gives the reference back and leaves the alarm: the entry waits for the purge
     * 모듈이 참조를 돌려주고 알람을 남기면 항목은 정리를 기다린다. */
    b_put(TM1);
    CHECK(REFS(TM1) == 0 && ARMED(TM1) && room() == 7);
    b_put(TM1);
    CHECK(REFS(TM1) == 0 && b_alarm(TM1) == KW_EPERM);
    CHECK(b_get(TM1) == KW_OK && REFS(TM1) == 1 && room() == 7);        /* and is used again / 다시 사용된다. */
    b_put(TM1);
    CHECK(kw_dev_cb_purge(B) == 1 && !ARMED(TM1) && kw_dev_cb_purge(B) == 0 && kw_dev_purge(B) == 0 && room() == 8);
    /* two references: the one without the alarm goes first
     * 참조 두 개 중 알람이 없는 쪽을 먼저 놓는다. */
    CHECK(a_get(TM0) == KW_OK && a_get(TM0) == KW_OK && a_alarm(TM0) == KW_OK && room() == 6);
    a_put(TM0);
    CHECK(REFS(TM0) == 1 && room() == 7);
    a_put(TM0);
    CHECK(REFS(TM0) == 0 && room() == 7);
    CHECK(kw_dev_purge(A) == 0 && REFS(TM0) == 0 && room() == 8);       /* an entry without a reference counts for nothing
         * 참조 없는 항목은 세지 않는다. */
    CHECK(kw_sim_violations == 0);
}

static void test_not_now(void)
{
    start();
    CHECK(a_get(TM0) == KW_OK && a_alarm(TM0) == KW_OK);
    /* suspended: the driver cannot cancel, and the alarm would come after the resume
     * 중단 중에는 드라이버가 취소할 수 없어 재개 뒤 알람이 오게 된다. */
    CHECK(kw_pm_suspend() == KW_OK && kw_dev_cb_purge(A) == 1 && kw_dev_cb_purge(A) == 1 && cancels == 0 && ARMED(TM0));
    CHECK(kw_dev_cb_purge(B) == 0);
    a_put(TM0);
    CHECK(REFS(TM0) == 0 && kw_dev_cb_purge(A) == 1 && ARMED(TM0));
    CHECK(kw_pm_resume() == 0 && kw_dev_cb_purge(A) == 1 && cancels == 1 && !ARMED(TM0) && kw_dev_cb_purge(A) == 0);
    CHECK(kw_dev_purge(A) == 0 && REFS(TM0) == 0 && room() == 8);
    /* another sequence of the driver core runs: ask again
     * 드라이버 코어의 다른 작업 순서가 실행 중이므로 다시 요청한다. */
    CHECK(a_get(TM0) == KW_OK && a_alarm(TM0) == KW_OK);
    ask_in_suspend = 1;
    CHECK(kw_pm_suspend() == KW_OK && in_suspend == 1 && cancels == 1 && ARMED(TM0) && kw_pm_resume() == 0);
    ask_in_suspend = 0;
    /* a device that has failed since: nobody calls back any more, nothing is left to cancel
     * 그사이 장치가 실패했다. 더는 콜백을 실행하지 않아 취소할 것이 없다. */
    TM0->state->state = KW_DEV_FAILED;
    CHECK(kw_dev_cb_purge(A) == 0 && cancels == 1 && kw_dev_purge(A) == 1 && REFS(TM0) == 0 && room() == 8);
    CHECK(asked_in_vain == 0);
}

static void test_classes(void)
{
    uint32_t i;

    start();
    for (i = 0; i < 3u; i++) {
        callbacks[i][0] = (uintptr_t)a_get;
        callbacks[i][1] = (uintptr_t)b_get;
    }
    CHECK(a_get(TM0) == KW_OK && a_alarm(TM0) == KW_OK && b_get(TM1) == KW_OK && b_alarm(TM1) == KW_OK);
    CHECK(kw_dev_cb_purge(A) == 4 && !ARMED(TM0) && ARMED(TM1));        /* one of every class; those outside stay
         * 클래스마다 하나씩 처리한다. 범위 밖의 항목은 유지한다. */
    for (i = 0; i < 3u; i++)
        CHECK(callbacks[i][0] == 0 && callbacks[i][1] == (uintptr_t)b_get);
    CHECK(kw_dev_cb_purge(A) == 0 && kw_dev_cb_purge(B) == 4 && armed == 0);
    CHECK(kw_dev_purge(A) == 1 && kw_dev_purge(B) == 1 && room() == 8);
}

/* ---- the driver of the device is a module, too -------------------------------------------------------------
 * 장치의 드라이버도 모듈인 경우 */
#if KW_DT_NUM_UNBOUND > 0
static void test_loadable(void)
{
    static const struct kw_timer_ops api = TIMER_API;
    static const struct kw_driver drv = { .isr = tm_isr, .probe = tm_probe, .remove = tm_remove, .api = &api };
    const struct kw_device *tm2 = &kw_dev_tm2;

    start();
    CHECK(a_get(tm2) == KW_ENODEV && a_alarm(tm2) == KW_EPERM && room() == 8);      /* it waits for its driver
         * 드라이버를 기다린다. */
    CHECK(kw_driver_register(&drv, KW_DT_COMPAT_HOTMOD) == KW_OK && a_get(tm2) == KW_OK && a_alarm(tm2) == KW_OK);
    /* the driver stays while the program holds the device; the purge of the program frees it
     * 프로그램이 장치 참조를 잡고 있는 동안 드라이버는 유지된다. 프로그램을 정리하면 해제할 수 있다. */
    CHECK(kw_driver_unregister(&drv) == KW_EBUSY && kw_dev_cb_purge(A) == 1 && !ARMED(tm2));
    CHECK(kw_driver_unregister(&drv) == KW_EBUSY && kw_dev_purge(A) == 1 && kw_driver_unregister(&drv) == KW_OK);
    /* the driver goes while an entry waits for its purge: remove() has stopped the alarm
     * 항목이 정리를 기다리는 동안 드라이버가 내려간다. remove()가 알람을 멈췄다. */
    CHECK(kw_driver_register(&drv, KW_DT_COMPAT_HOTMOD) == KW_OK && a_get(tm2) == KW_OK && a_alarm(tm2) == KW_OK);
    a_put(tm2);
    CHECK(kw_driver_unregister(&drv) == KW_OK && !ARMED(tm2) && kw_dev_cb_purge(A) == 0 && cancels == 1);
    CHECK(kw_dev_purge(A) == 0 && room() == 8 && kw_sim_violations == 0);
}
#endif

int main(void)
{
    test_owner();
    test_firmware_for_a_module();
    test_refused();
    test_purge();
    test_alarm();
    test_not_now();
    test_classes();
#if KW_DT_NUM_UNBOUND > 0
    test_loadable();
#endif
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

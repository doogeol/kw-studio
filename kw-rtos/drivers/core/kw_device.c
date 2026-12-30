/* kw-rtos driver core: device life cycle, references, look-up, power
 * management, run-time binding of loadable drivers, what a module that goes
 * has left behind.
 * kw-rtos 드라이버 코어는 장치 수명 주기, 참조, 검색, 전원 관리, 동적 로드 드라이버의 실행 중 연결, 언로드된 모듈이 남긴
 * 자원을 처리한다. */
#include <string.h>
#include "devicetree_generated.h"
#include <kw/drv_os.h>
#include <kw/kw_arch.h>
#include <kw/kw_atomic.h>
#include <kw/kw_export.h>
#include <kw/linker.h>
#include "kw_core.h"

#if KW_CFG_DRIVER_MODEL

#if KW_DT_NUM_UNBOUND > 0 && !KW_CFG_DRIVER_MODULES
#error "the devicetree has devices for loadable drivers (MODULES), but KW_CFG_DRIVER_MODULES is 0"
#endif
/* A line is enabled on the interrupt core, and only core 0 runs while the early devices are probed: with another
 * interrupt core every early device that has a line would end as KW_DEV_FAILED.
 * 인터럽트 라인은 인터럽트 코어에서 켜는데 초기 장치를 probe하는 동안은 코어 0만 실행된다. 다른 코어가 인터럽트 코어라면
 * 라인이 있는 초기 장치는 모두 KW_DEV_FAILED가 된다. */
#if KW_CFG_IRQ_CORE != 0 && KW_DT_NUM_EARLY_DEVICES > 0
#error "KW_CFG_IRQ_CORE != 0: early devices are probed on the boot core, core 0, before another core runs, and their interrupt lines cannot be enabled on a core that is not running: use KW_CFG_IRQ_CORE=0 or have no early device"
#endif

#if KW_CFG_DRIVER_MODULES
/* Loadable drivers are compiled against these layouts. If one changes, change this line AND bump
 * SIG_VERSION in scripts/kwdt/binding.py: then every module built before is refused (KW_ENODEV).
 * 동적 로드 드라이버는 이 배치에 맞춰 컴파일한다. 배치가 바뀌면 이 줄을 고치고 scripts/kwdt/binding.py의 SIG_VERSION도 올린다.
 * 그러면 이전에 빌드한 모든 모듈이 KW_ENODEV로 거부된다. */
_Static_assert(sizeof(struct kw_driver) == 6u * sizeof(void *) && sizeof(struct kw_device) == 5u * sizeof(void *) &&
               offsetof(struct kw_device, api) == 0u && sizeof(struct kw_devstate) == 4u &&
               sizeof(struct kw_res) == 3u * sizeof(void *), "driver module ABI changed: bump SIG_VERSION");
/* No key covers these two: they lie in the configuration of a driver, and its binding id has only the names of their types.
 * 이 두 구조체는 어떤 키에도 포함되지 않는다. 드라이버 설정 안에 있으며 바인딩 ID에는 타입 이름만 들어간다. */
_Static_assert(offsetof(struct kw_res, base) == 0u && offsetof(struct kw_res, clk) == sizeof(void *) &&
               sizeof(struct kw_clk_ref) == 2u * sizeof(void *) && offsetof(struct kw_clk_ref, dev) == 0u &&
               offsetof(struct kw_clk_ref, id) == sizeof(void *), "driver module ABI changed: bump SIG_VERSION");
#endif

kw_spinlock_t kw_core_lock;

#if KW_DT_NUM_UNBOUND > 0
/* Called through pointers of other types. That is outside ISO C, and exact with the calling conventions of Arm, RISC-V
 * and the hosts: the arguments are ignored and the result is in the first register.
 * 다른 타입의 포인터로 호출한다. ISO C 범위 밖이지만 Arm, RISC-V와 호스트 호출 규약에서는 정확히 동작한다. 인자는 무시하고
 * 결과는 첫 레지스터에 넣는다. */
static int api_none(void) { return KW_ENODEV; }
#define NONE4 (const void *)api_none, (const void *)api_none, (const void *)api_none, (const void *)api_none
const void *const kw_api_none[KW_API_NONE_OPS] = { NONE4, NONE4, NONE4, NONE4 };
#endif

#if KW_CFG_DRIVER_DEBUG
uint32_t kw_dev_unready_calls;
const struct kw_device *kw_dev_unready_last;

const void *kw_dev_api(const struct kw_device *dev)
{
    if (dev->state->state != KW_DEV_READY) {
        kw_dev_unready_calls++;
        kw_dev_unready_last = dev;
    }
    return dev->api;
}
#endif

#if KW_DT_NUM_DEVICES > 0
/* ---- references ------------------------------------------------------------
 * 참조 */
#if KW_CFG_MODULES
/* The references that modules hold, one entry each, under kw_core_lock: a program that is killed or a module that forgets
 * one must not keep the driver of the device loaded for ever. The owner is the module that contains the CALL, not the
 * calling thread: init() and exit() of a module run in the thread of the loader, its callbacks in threads and handlers of
 * the firmware. base: address of the block of the module, from kw_mod_base(); its two lowest bits, 0 in the address, are
 * marks.
 * 모듈이 보유한 참조마다 항목 하나를 두고 kw_core_lock으로 보호한다. 프로그램이 강제 종료되거나 모듈이 참조 반납을 잊어도 장치
 * 드라이버가 영원히 로드된 채 남아서는 안 된다. 소유자는 호출 코드가 있는 모듈이다. 모듈의 init()과 exit()는 로더 스레드에서,
 * 콜백은 펌웨어의 스레드와 핸들러에서 실행되므로 호출 스레드로 판단하지 않는다. base는 kw_mod_base()로 얻은 모듈 블록 주소이며
 * 주소에서 0인 하위 두 비트를 표시용으로 쓴다. */
#define HOLD_ALARM 1u       /* the module has set the alarm of this device, which is of class "timer"
                             * 모듈이 "timer" 클래스인 이 장치의 알람을 설정했다. */
#define HOLD_IDLE  2u       /* the reference is given back; because of the alarm the entry stays until kw_dev_purge()
                             * 참조는 반납했지만 알람 때문에 kw_dev_purge()까지 항목을 유지한다. */
struct hold {
    const struct kw_device *dev;        /* NULL: free, base is 0 / NULL이면 빈 항목으로 base가 0이다. */
    uintptr_t base;
};
static struct hold kw_dev_holds[8];
#define HOLDS_END (kw_dev_holds + sizeof kw_dev_holds / sizeof kw_dev_holds[0])

/* The first entry { dev, base } becomes { dev2, base2 }. 0: there is none. { NULL, 0 } is a free entry.
 * 첫 { dev, base } 항목을 { dev2, base2 }로 바꾼다. 없으면 0이다. { NULL, 0 }은 빈 항목이다. */
static int hold_change(const struct kw_device *dev, uintptr_t base, const struct kw_device *dev2, uintptr_t base2)
{
    struct hold *h;

    for (h = kw_dev_holds; h < HOLDS_END; h++)
        if (h->dev == dev && h->base == base) {
            h->dev = dev2;
            h->base = base2;
            return 1;
        }
    return 0;
}

/* The module takes a reference: its entry that waits because of an alarm is used again, else a free one. 0: none.
 * 모듈이 참조를 얻는다. 알람 때문에 남은 자기 항목을 재사용하며 없으면 빈 항목을 쓴다. 쓸 항목이 없으면 0이다. */
static int hold_add(const struct kw_device *dev, uintptr_t base)
{
    return hold_change(dev, base | HOLD_ALARM | HOLD_IDLE, dev, base | HOLD_ALARM) || hold_change(NULL, 0u, dev, base);
}

/* It gives one back; the one with the alarm goes last. 0: the module holds no reference on this device.
 * 참조 하나를 돌려준다. 알람이 있는 참조는 마지막에 돌려준다. 이 장치에 대한 모듈 참조가 없으면 0이다. */
static int hold_drop(const struct kw_device *dev, uintptr_t base)
{
    return hold_change(dev, base, NULL, 0u) || hold_change(dev, base | HOLD_ALARM, dev, base | HOLD_ALARM | HOLD_IDLE);
}

int kw_dev_hold_mark(const struct kw_device *dev, const void *caller)
{
    uintptr_t base = (uintptr_t)kw_mod_base(caller);        /* 0, the firmware: it has no entry / 0은 펌웨어이며 항목이 없다. */
    uint32_t key = kw_spin_lock(&kw_core_lock);
    int found = hold_change(dev, base | HOLD_ALARM, dev, base | HOLD_ALARM) || hold_change(dev, base, dev, base | HOLD_ALARM);

    kw_spin_unlock(&kw_core_lock, key);
    return found ? KW_OK : KW_ENOENT;
}
#else
#define hold_add(dev, base) 1
#define hold_drop(dev, base) 1
#endif

static uint32_t dev_index(const struct kw_device *dev)
{
    uint32_t i;

    for (i = 0; i < KW_DT_NUM_DEVICES && kw_devices[i] != dev; i++)
        ;
    return i;
}

/* On a single core the IRQ mask is the entire lock (kw_spin_acquire is a no-op).
 * Keep the full spinlock path for SMP and lock diagnostics.
 * 단일 코어에서는 인터럽트 마스크만으로 잠긴다(kw_spin_acquire는 빈 연산).
 * 여러 코어와 잠금 진단 빌드에서는 공용 스핀락을 사용한다. */
#if KW_CFG_NUM_CORES == 1 && !KW_CFG_LOCK_DEBUG
#define ref_lock()      kw_irq_lock()
#define ref_unlock(key) kw_irq_unlock(key)
#else
#define ref_lock()      kw_spin_lock(&kw_core_lock)
#define ref_unlock(key) kw_spin_unlock(&kw_core_lock, key)
#endif

/* With one device registration is a single comparison. Inline it to avoid a call and the module branch
 * on the firmware path. Share the search loop on boards with more devices.
 * 장치가 하나면 등록 확인은 비교 한 번이다. 펌웨어 경로에서 호출과 모듈 분기를 없애고 여러 장치에서는 검색 루프를 공유한다. */
#if KW_DT_NUM_DEVICES == 1
#define REF_INLINE inline __attribute__((always_inline))
#else
#define REF_INLINE __attribute__((noinline))
#endif

/* Check registration before dereferencing dev or masking IRQs. A zero base denotes the firmware.
 * 장치 역참조와 IRQ 차단 전에 등록 여부를 확인한다. base가 0이면 펌웨어의 참조다. */
static REF_INLINE int ref_change(const struct kw_device *dev, uintptr_t base, int take)
{
    struct kw_devstate *st;
    uint32_t key;
    int r = KW_OK;

    if (dev_index(dev) == KW_DT_NUM_DEVICES)
        return KW_EINVAL;
    st = dev->state;
    key = ref_lock();
    if (!take) {
        if (st->refs != 0u && (base == 0u || hold_drop(dev, base)))
            st->refs--;
    } else if (st->state != KW_DEV_READY) {
        r = KW_ENODEV;
    } else if (st->refs == 0xFFu) {
        r = KW_EBUSY;
    } else if (base != 0u && !hold_add(dev, base)) {
        r = KW_ENOMEM;
    } else {
        st->refs++;
    }
    ref_unlock(key);
    return r;
}

int kw_dev_get(const struct kw_device *dev) { return ref_change(dev, 0u, 1); }
void kw_dev_put(const struct kw_device *dev) { (void)ref_change(dev, 0u, 0); }

#if KW_CFG_MODULES
int kw_dev_get_from(const struct kw_device *dev, const void *self)
{
    uintptr_t base = (uintptr_t)kw_mod_base(self);

    return base != 0u ? ref_change(dev, base, 1) : KW_EINVAL;
}

void kw_dev_put_from(const struct kw_device *dev, const void *self)
{
    uintptr_t base = (uintptr_t)kw_mod_base(self);

    if (base != 0u)
        (void)ref_change(dev, base, 0);
}
#endif

/* ---- sequences -------------------------------------------------------------
 * 순차 처리 */
/* One boot / register / unregister / suspend / resume sequence at a time.
 * Its holder is the only writer of every state byte.
 *
 * What one sequence has written reaches the next one, and what probe() has written reaches whoever finds the
 * device ready, although neither core_busy nor the state is stored under the lock: a full barrier stands between
 * the data and the store (core_leave(); irq_flag() in kw_core_lines_on()) and another one between the load, which
 * is made under the lock, and the use of the data. The second one, and that of irq_flag(), is the barrier with
 * which kw_spin_unlock() begins.
 * 부팅, 등록, 등록 해제, 일시 중지, 재개 절차는 한 번에 하나만 진행한다. 절차를 진행하는 쪽만 모든 상태 바이트를 쓴다.
 * core_busy와 상태를 잠금 없이 저장해도 한 절차가 쓴 값은 다음 절차에서 보이고 probe()가 쓴 값은 장치가 준비됐음을 확인한
 * 쪽에서 보인다. 데이터와 저장 사이에 완전한 배리어(core_leave()와 kw_core_lines_on()의 irq_flag())가 있고 잠금을 잡고 값을
 * 읽은 뒤 데이터를 사용하기 전에도 또 하나 있기 때문이다. 두 번째 배리어와 irq_flag()의 배리어는 kw_spin_unlock() 시작 부분의
 * 배리어다. */
static uint8_t core_busy;

#if KW_CFG_MODULES
/* The thread that runs a sequence owns this mutex from the store of core_busy to its clearing, both with interrupts masked:
 * kw_thread_scan_range() ends no thread that owns a mutex. A thread of a module, for example in kw_driver_register() with a
 * probe() that sleeps, goes behind the sequence and not inside it, where core_busy would stay for ever. Nobody waits for
 * the mutex: core_busy decides.
 * 절차를 실행하는 스레드는 core_busy를 쓸 때부터 지울 때까지 이 mutex를 소유하며 두 시점 모두 인터럽트를 마스킹한다.
 * kw_thread_scan_range()는 mutex 소유 스레드를 종료하지 않는다. 따라서 kw_driver_register()에서 probe() 도중 잠든 모듈 스레드
 * 등은 절차가 끝난 뒤 종료된다. 도중에 종료되면 core_busy가 영원히 남을 수 있다. 진행 여부는 core_busy가 결정하므로 mutex를
 * 기다리는 코드는 없다. */
static kw_mutex_t core_keep;        /* as kw_mutex_init() leaves it, but for the queue, which stays unused
                                     * 쓰지 않는 큐만 제외하면 kw_mutex_init() 직후와 같다. */
#endif

/* state and err have one writer, the sequence, and are stored without the lock; flags and refs
 * of the same word are written under kw_core_lock by any core. Like all C code for several
 * cores this needs a RAM that takes byte stores and leaves the neighbouring bytes alone.
 * state와 err는 절차를 진행하는 한 곳에서만 잠금 없이 쓴다. 같은 워드의 flags와 refs는 모든 코어가 kw_core_lock을 잡고 쓴다.
 * 다른 멀티코어 C 코드처럼 바이트 단위 쓰기가 인접 바이트에 영향을 주지 않는 RAM이 필요하다. */
static void st_set(const struct kw_device *dev, uint32_t state)
{
    dev->state->state = (uint8_t)state;     /* on the way: the reason of the last failure stays until the end
                                             * 진행 중에는 마지막 실패 원인을 끝까지 유지한다. */
}

static void st_end(const struct kw_device *dev, uint32_t state, int err)
{
    dev->state->err = (int8_t)err;
    kw_smp_mb();                    /* who finds the device KW_DEV_FAILED finds the reason, too: kw_dev_error()
                                     * KW_DEV_FAILED를 확인한 쪽은 kw_dev_error()로 원인도 알 수 있다. */
    st_set(dev, state);
}

static int core_enter(void)
{
    uint32_t key = kw_spin_lock(&kw_core_lock);
    int busy = core_busy;

    if (!busy) {                    /* a loser must not touch the flag: the holder clears it without the lock
                                     * 소유자가 잠금 없이 플래그를 지우므로 경쟁에서 진 쪽은 플래그를 건드리면 안 된다. */
        core_busy = 1;
#if KW_CFG_MODULES
        (void)kw_mutex_lock(&core_keep, KW_NO_WAIT);    /* free: core_leave() releases it before it clears the flag
                                                         * 비어 있다. core_leave()가 플래그를 지우기 전에 해제한다. */
#endif
    }
    kw_spin_unlock(&kw_core_lock, key);
    return busy ? KW_EBUSY : KW_OK;
}

static void core_leave(void)
{
#if KW_CFG_MODULES
    uint32_t key = kw_irq_lock();

    (void)kw_mutex_unlock(&core_keep);      /* a thread that is to go does so when the interrupts are unmasked
                                             * 종료 대상 스레드는 인터럽트 마스킹을 풀 때 종료된다. */
#endif
    kw_smp_mb();                    /* the next sequence sees everything this one has written. No test on a host has shown
                                     * what goes wrong without it: it stands here by the rule above
                                     * 이번 절차에서 쓴 모든 값을 다음 절차가 보게 한다. 생략했을 때의 문제는 호스트 테스트에서
                                     * 재현되지 않았지만 위 규칙에 따라 넣는다. */
    core_busy = 0;                  /* a single byte store; core_enter() reads it under the lock
                                     * 바이트 하나를 쓴다. core_enter()가 잠금을 잡고 읽는다. */
#if KW_CFG_MODULES
    kw_irq_unlock(key);
#endif
}

/* ---- probe and resume -------------------------------------------------------
 * 장치 탐색과 재개 */
static int deps_ready(uint32_t i)
{
#if KW_DT_NUM_DEPS > 0
    uint32_t k = i ? kw_dev_dep_end[i - 1u] : 0u;

    for (; k < kw_dev_dep_end[i]; k++)
        if (kw_devices[kw_dev_deps[k]]->state->state != KW_DEV_READY)
            return 0;
#else
    (void)i;
#endif
    return 1;
}

/* Run probe() or resume() of device i and switch its interrupt lines on.
 * Returns KW_OK, or the error: the device is then KW_DEV_FAILED and its
 * lines are off (they are off whenever this function is entered).
 * 장치 i의 probe() 또는 resume()을 실행하고 인터럽트 라인을 켠다. KW_OK 또는 오류를 반환한다. 오류면 장치는 KW_DEV_FAILED
 * 상태이고 라인은 꺼져 있다. 이 함수 진입 시에는 항상 꺼져 있다. */
static int start_one(uint32_t i, int (*fn)(const struct kw_device *dev))
{
    const struct kw_device *dev = kw_devices[i];
    uint32_t was = dev->state->state;
    int r = KW_ENODEV;              /* something it needs is not ready / 필요한 장치가 준비되지 않았다. */

    if (deps_ready(i)) {
        st_set(dev, KW_DEV_STARTING);
        r = fn != NULL ? fn(dev) : KW_OK;
        if (r >= 0) {
            r = kw_core_lines_on(dev);
            if (r >= 0) {
                st_end(dev, KW_DEV_READY, 0);
                return KW_OK;
            }
            /* The controller refused a line after probe() had succeeded: nobody else would stop
             * what probe() started. (After resume() the device stays bound: remove() follows at
             * unregister, as after a failed resume().)
             * probe() 성공 후 컨트롤러가 라인을 거부했다. 여기서 멈추지 않으면 probe()가 시작한 작업을 멈출 곳이 없다.
             * resume() 후에는 연결을 유지하며 resume()이 실패했을 때처럼 등록 해제 시 remove()를 호출한다. */
            if (was != KW_DEV_SUSPENDED && dev->drv->remove != NULL)
                dev->drv->remove(dev);
        }
    }
    st_end(dev, KW_DEV_FAILED, r);
    return r;
}

int kw_dev_init(uint32_t phase)
{
    uint32_t i = phase ? KW_DT_NUM_EARLY_DEVICES : 0u;
    uint32_t end = phase ? KW_DT_NUM_DEVICES : KW_DT_NUM_EARLY_DEVICES;
    int failed = 0;
    int r = core_enter();

    if (r < 0)
        return r;
    for (; i < end; i++) {
        const struct kw_device *dev = kw_devices[i];
        const struct kw_driver *drv = dev->drv;

        if (drv == NULL || dev->state->state != KW_DEV_UNBOUND)
            continue;               /* waits for a loadable driver / 동적 로드 드라이버를 기다린다. */
        r = start_one(i, drv->probe);
        if (r < 0 && r != KW_ENODEV)
            failed++;
    }
    core_leave();
    return failed;
}

/* ---- lookup ----------------------------------------------------------------
 * 검색 */
uint8_t kw_dev_find_slot(const char *name, uint32_t class_id)
{
#if KW_DT_NUM_DEVNAMES > 0
    uint32_t i;

    if (name == NULL)
        return 0u;
    for (i = 0; i < KW_DT_NUM_DEVNAMES; i++) {
        if (strcmp(name, kw_devnames[i]) == 0) {
            uint32_t d = kw_devname_index[i];
            return class_id == 0u || kw_dev_class[d] == class_id ? (uint8_t)(d + 1u) : 0u;
        }
    }
#else
    (void)name; (void)class_id;
#endif
    return 0u;
}

const struct kw_device *kw_dev_find_class(const char *name, uint32_t class_id)
{
    uint32_t slot = kw_dev_find_slot(name, class_id);

    return slot != 0u ? kw_devices[slot - 1u] : NULL;
}

const struct kw_device *kw_dev_resolve_slot(uint32_t slot, uint32_t class_id)
{
    uint32_t i = slot - 1u;

    if (i >= KW_DT_NUM_DEVICES || kw_dev_class[i] != class_id)
        return NULL;
    return kw_devices[i];
}

/* ---- power management ------------------------------------------------------
 * 전원 관리 */
/* Providers first, also when undoing a partial suspend.
 * 부분 정지를 되돌릴 때도 공급 장치부터 재개한다. */
static int resume_from(uint32_t i)
{
    int failed = 0;

    for (; i < KW_DT_NUM_DEVICES; i++) {
        const struct kw_device *dev = kw_devices[i];

        if (dev->state->state == KW_DEV_SUSPENDED && start_one(i, dev->drv->resume) < 0)
            failed++;
    }
    return failed;
}

int kw_pm_suspend(void)
{
    uint32_t i;
    int r = core_enter();

    if (r < 0)
        return r;
    for (i = KW_DT_NUM_DEVICES; i-- > 0u; ) {
        const struct kw_device *dev = kw_devices[i];

        if (dev->state->state != KW_DEV_READY)
            continue;
#if KW_DT_HAS_DEV_CFLAGS
        if (kw_dev_cflags[i] & KW_DEV_CF_ALWAYS_ON)
            continue;
#endif
        st_set(dev, KW_DEV_STOPPING);       /* from now on the operations of the driver answer KW_ENODEV
                                             * 이제 드라이버 연산은 KW_ENODEV를 반환한다. */
        if (dev->drv->suspend != NULL && (r = dev->drv->suspend(dev)) < 0) {
            st_set(dev, KW_DEV_READY);      /* it refused, so it is still fully working
                                             * 요청을 거부했으므로 여전히 정상 동작한다. */
            /* Undo: everything behind i that was suspended comes back, providers first.
             * 되돌리기 위해 i 뒤에서 일시 중지된 장치를 공급 장치부터 모두 재개한다. */
            (void)resume_from(i + 1u);
            break;
        }
        kw_core_lines_off(dev);
        st_set(dev, KW_DEV_SUSPENDED);
        r = KW_OK;
    }
    core_leave();
    return r;
}

int kw_pm_resume(void)
{
    int r = core_enter();

    if (r < 0)
        return r;
    r = resume_from(0u);
    core_leave();
    return r;
}

/* ---- loadable drivers ------------------------------------------------------
 * 동적 로드 드라이버 */
#if KW_CFG_DRIVER_MODULES && KW_DT_NUM_UNBOUND > 0
/* Per device that waits for a loadable driver. Only a sequence writes it.
 * 동적 로드 드라이버를 기다리는 장치마다 하나씩 둔다. 해당 절차에서만 쓴다. */
static struct {
    kw_drv_mutex_t *lock;           /* the mutex in the part of the class, or NULL / 클래스 영역의 mutex 또는 NULL */
    uint16_t bytes;                 /* size of that part, at the start of the data; 0: there is none
                                     * 데이터 맨 앞에 있는 해당 영역의 크기다. 없으면 0이다. */
    uint8_t removed;                /* remove() has run, and the device still waits for the last user of `lock`
                                     * remove()는 실행됐지만 장치가 아직 `lock`의 마지막 사용자를 기다린다. */
} class_part[KW_DT_NUM_UNBOUND];

int kw_drv_class_part(const struct kw_device *dev, uint32_t bytes, kw_drv_mutex_t *lock)
{
    uint32_t u;

    for (u = 0; u < KW_DT_NUM_UNBOUND; u++)
        if (kw_unbound[u].dev == dev) {
            if (class_part[u].bytes != 0u)
                return 0;           /* a thread may be about to use it / 스레드가 곧 사용할 수도 있다. */
            class_part[u].bytes = (uint16_t)bytes;
            class_part[u].lock = lock;
        }
    if (lock != NULL)
        kw_drv_mutex_init(lock);
    return 1;
}

/* The device waits for a driver again.
 * 장치가 다시 드라이버를 기다린다. */
static void detach(struct kw_device *dev)
{
    dev->api = kw_api_none;
    dev->drv = NULL;
}

/* 1 if the first n words of a table of function pointers are all non-NULL. n = 0, class none: 1 if there is no table.
 * 함수 포인터 테이블의 첫 n워드가 모두 NULL이 아니면 1이다. n = 0인 none 클래스는 테이블이 없으면 1이다. */
static int table_ok(const void *table, uint32_t n)
{
    void (*const *fn)(void) = (void (*const *)(void))table;
    uint32_t k;

    if ((table == NULL) != (n == 0u))
        return 0;
    for (k = 0; k < n; k++)
        if (fn[k] == NULL)
            return 0;
    return 1;
}

int kw_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    uint32_t u;
    uint32_t bound = 0;
    int active = 0;                 /* a device is bound to it since an earlier call / 앞선 호출 때부터 연결된 장치가 있다. */
    int err = KW_OK;                /* the first error / 첫 오류 */
    int r;

    if (drv == NULL || drv->probe == NULL)
        return KW_EINVAL;
    if ((r = core_enter()) < 0)
        return r;
    for (u = 0; u < KW_DT_NUM_UNBOUND; u++) {
        struct kw_device *dev = kw_unbound[u].dev;
        uint32_t i;

        if (dev->drv == drv)
            active = 1;
        if (kw_unbound[u].compat != compat || dev->drv != NULL)
            continue;               /* not for this driver, or bound already / 이 드라이버용이 아니거나 이미 연결됐다. */
        if (!table_ok(drv->api, kw_unbound[u].api_ops) || (drv->isr == NULL && kw_core_has_lines(dev))) {
            err = KW_EINVAL;
            break;
        }
        i = dev_index(dev);
        if (i == KW_DT_NUM_DEVICES || !deps_ready(i))
            continue;               /* stays unbound: load the driver of its provider first
                                     * 연결하지 않는다. 공급 장치의 드라이버부터 로드한다. */
        /* What the last driver, or a failed probe(), has left goes; the part of the class stays.
         * 이전 드라이버나 실패한 probe()가 남긴 내용을 지우되 클래스 영역은 유지한다. */
        if (kw_unbound[u].data_bytes != 0u)
            memset((uint8_t *)dev->data + class_part[u].bytes, 0, kw_unbound[u].data_bytes - class_part[u].bytes);
        if (drv->api != NULL)       /* class none has no table: the api of a device in RAM is never NULL
                                     * none 클래스에는 테이블이 없다. RAM에 있는 장치의 api는 절대 NULL이 아니다. */
            dev->api = drv->api;
        dev->drv = drv;
        r = start_one(i, drv->probe);
        if (r == KW_OK) {
            bound++;
        } else {
            /* KW_DEV_FAILED, its err says why; a later register tries again. The loader frees the driver next: a
             * class call, which does not ask for the state, must not find its table any more.
             * KW_DEV_FAILED 상태이며 원인은 err에 있다. 나중에 다시 등록하면 재시도한다. 이제 로더가 드라이버를 해제하므로
             * 상태를 확인하지 않는 클래스 호출이 더는 해당 테이블을 찾지 못하게 해야 한다. */
            detach(dev);
            if (err == KW_OK)
                err = r;
        }
    }
    core_leave();
    if (bound != 0u)
        return KW_OK;
    return err != KW_OK ? err : (active ? KW_EEXIST : KW_ENODEV);
}

/* Is the device bound to a driver object that lies in [lo, hi)?
 * 장치가 [lo, hi) 범위 안의 드라이버 객체에 연결돼 있는지 확인한다. */
static int bound_in(const struct kw_device *dev, uintptr_t lo, uintptr_t hi)
{
    return dev->drv != NULL && (uintptr_t)dev->drv >= lo && (uintptr_t)dev->drv < hi;
}

/* Threads take the lock of a class without a reference on the device. Behind remove() of the devices in [lo, hi): whoever
 * gets such a lock finds that the device is not ready, and leaves. KW_OK when nobody owns one or waits for one any more;
 * KW_EBUSY: somebody still does after KW_CFG_MOD_KILL_WAIT_MS.
 * 스레드는 장치 참조 없이 클래스 잠금을 얻는다. [lo, hi) 범위의 장치에서 remove()를 마친 뒤에는 이 잠금을 얻은 쪽이 장치가
 * 준비되지 않았음을 확인하고 빠져나온다. 아무도 해당 잠금을 소유하거나 기다리지 않으면 KW_OK, KW_CFG_MOD_KILL_WAIT_MS가 지나도
 * 누군가 남아 있으면 KW_EBUSY다. */
static int class_locks_idle(uintptr_t lo, uintptr_t hi)
{
    kw_tick_t start = kw_tick_get();
    uint32_t u;

    for (u = 0; u < KW_DT_NUM_UNBOUND; u++)
        while (bound_in(kw_unbound[u].dev, lo, hi) && class_part[u].lock != NULL && !kw_mutex_idle(class_part[u].lock)) {
            if (kw_tick_get() - start >= KW_MS(KW_CFG_MOD_KILL_WAIT_MS) || kw_thread_sleep(1) == KW_EISR)
                return KW_EBUSY;
        }
    return KW_OK;
}

/* Unbind every device whose driver object lies in [lo, hi): all of them or
 * none. KW_OK, KW_ENODEV (there is no such device) or KW_EBUSY: nothing has
 * changed, or they are removed and KW_DEV_FAILED but still bound, because a
 * thread has the lock of a class: the next call goes on from there.
 * 드라이버 객체가 [lo, hi)에 있는 장치의 연결을 전부 해제하거나 하나도 해제하지 않는다. 성공하면 KW_OK, 해당 장치가 없으면
 * KW_ENODEV다. KW_EBUSY이면 변경이 없거나, 제거돼 KW_DEV_FAILED지만 스레드가 클래스 잠금을 잡고 있어 아직 연결된 상태다. 다음
 * 호출이 그 지점부터 계속한다. */
static int unbind(uintptr_t lo, uintptr_t hi)
{
    uint32_t u, i, key;
    int found = 0;
    int busy = 0;
    int r;

    if ((r = core_enter()) < 0)
        return r;
#if KW_DT_NUM_DEPS > 0
    /* Does a device that is bound to a driver outside the range need one of
     * ours? Even a failed one counts: its remove() may still call its
     * provider. Devices cannot be bound or unbound now: this is the sequence.
     * 범위 밖 드라이버에 연결된 장치가 이쪽 장치에 의존하는지 확인한다. 실패한 장치의 remove()도 공급 장치를 호출할 수 있어
     * 포함한다. 현재 절차가 진행 중이므로 장치를 연결하거나 연결 해제할 수 없다. */
    for (i = 0; i < KW_DT_NUM_DEVICES; i++) {
        uint32_t k = i ? kw_dev_dep_end[i - 1u] : 0u;

        if (kw_devices[i]->drv == NULL || bound_in(kw_devices[i], lo, hi))
            continue;
        for (; k < kw_dev_dep_end[i]; k++)
            if (bound_in(kw_devices[kw_dev_deps[k]], lo, hi))
                busy = 1;
    }
#else
    (void)i;
#endif
    /* Under the lock that guards the reference counts: every device of the
     * range is unused and either ready or failed, or nothing changes.
     * 참조 수를 보호하는 잠금 아래에서 범위 안의 모든 장치가 미사용이고 준비 또는 실패 상태인지 확인한다. 아니면 아무것도
     * 바꾸지 않는다. */
    key = kw_spin_lock(&kw_core_lock);
    for (u = 0; u < KW_DT_NUM_UNBOUND; u++) {
        const struct kw_devstate *st = kw_unbound[u].dev->state;

        if (!bound_in(kw_unbound[u].dev, lo, hi))
            continue;
        found = 1;
        if ((st->state != KW_DEV_READY && st->state != KW_DEV_FAILED) || st->refs != 0u)
            busy = 1;
    }
    if (!busy)
        for (u = 0; u < KW_DT_NUM_UNBOUND; u++)
            if (bound_in(kw_unbound[u].dev, lo, hi))
                kw_unbound[u].dev->state->state = KW_DEV_STOPPING;
    kw_spin_unlock(&kw_core_lock, key);
    r = !found ? KW_ENODEV : busy ? KW_EBUSY : KW_OK;
    for (u = KW_DT_NUM_UNBOUND; r == KW_OK && u-- > 0u; ) {     /* last probed, first removed
                                                                 * 마지막에 probe한 장치부터 제거한다. */
        struct kw_device *dev = kw_unbound[u].dev;

        if (!bound_in(dev, lo, hi) || class_part[u].removed)
            continue;
        /* Waits for a running handler. In a class with a lock a thread without a reference may still be blocked in
         * kw_drv_wait(): it sees that the lines are off and polls, and remove() waits for it at the lock.
         * 실행 중인 핸들러를 기다린다. 잠금이 있는 클래스에서는 참조가 없는 스레드가 아직 kw_drv_wait()에서 블록돼 있을 수
         * 있다. 스레드는 라인이 꺼진 것을 보고 폴링으로 바꾸며 remove()는 잠금에서 이 스레드를 기다린다. */
        kw_core_lines_off(dev);
        if (dev->drv->remove != NULL)
            dev->drv->remove(dev);
        class_part[u].removed = 1;
    }
    if (r == KW_OK) {
        r = class_locks_idle(lo, hi);
        for (u = 0; u < KW_DT_NUM_UNBOUND; u++) {
            struct kw_device *dev = kw_unbound[u].dev;

            if (!bound_in(dev, lo, hi))
                continue;
            if (r == KW_OK) {
                class_part[u].removed = 0;
                detach(dev);
            }
            st_end(dev, r == KW_OK ? KW_DEV_UNBOUND : KW_DEV_FAILED, r);
        }
    }
    core_leave();
    return r;
}

int kw_driver_unregister(const struct kw_driver *drv)
{
    return drv != NULL ? unbind((uintptr_t)drv, (uintptr_t)drv + 1u) : KW_EINVAL;
}

int kw_driver_unregister_range(const void *lo, const void *hi)
{
    int r = unbind((uintptr_t)lo, (uintptr_t)hi);

    return r == KW_ENODEV ? KW_OK : r;
}
#endif

/* ---- a module that goes ----------------------------------------------------
 * 언로드하는 모듈 */
#if KW_CFG_MODULES
/* What the classes that keep callbacks have for the purge, each in the core of its class whenever KW_CFG_MODULES is 1 (class
 * i2c: and the target role, or the map, is on). The driver core includes no header of a class. The first cancels the alarm of a
 * timer device and waits for a callback that is running; the others cancel what they have in [lo, hi) and return its number.
 * 콜백을 유지하는 클래스의 정리 함수다. KW_CFG_MODULES가 1이면 각 클래스 코어에 포함된다(i2c는 타깃 역할 또는 맵도 켜져 있어야
 * 한다). 드라이버 코어는 클래스 헤더를 포함하지 않는다. 첫 함수는 타이머 장치의 알람을 취소하고 실행 중인 콜백을 기다린다.
 * 나머지는 [lo, hi) 안의 항목을 취소하고 그 수를 반환한다. */
int kw_hwtimer_cancel_alarm(const struct kw_device *dev);
uint32_t kw_serial_purge(uintptr_t lo, uintptr_t hi);
uint32_t kw_i2c_map_purge(uintptr_t lo, uintptr_t hi);
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi);
uint32_t kw_dma_purge(uintptr_t lo, uintptr_t hi);

uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t n = 0;
#if KW_DT_CLASS_TIMER > 0
    struct hold *h;

    if (core_enter() < 0)               /* inside the sequence no device changes its state or loses its driver
                                         * 절차 도중 어느 장치도 상태가 바뀌거나 드라이버를 잃지 않는다. */
        return 1u;                      /* somebody else's runs: ask again / 다른 절차가 실행 중이므로 다시 요청한다. */
    for (h = kw_dev_holds; h < HOLDS_END; h++) {
        uint32_t state, key = kw_spin_lock(&kw_core_lock);
        const struct kw_device *dev = (h->base & HOLD_ALARM) && h->base - lo < hi - lo ? h->dev : NULL;

        /* The mark goes before the alarm: one that the module sets from now on marks the entry again. In a device that
         * is suspended nothing can be cancelled, and the alarm would come after the resume: the mark stays.
         * 알람보다 표시를 먼저 지운다. 지금부터 모듈이 알람을 설정하면 항목에 다시 표시한다. 일시 중지된 장치에서는 취소할 수
         * 없고 재개 뒤 알람이 울리므로 표시를 남겨 둔다. */
        if (dev != NULL && kw_dev_state(dev) != KW_DEV_SUSPENDED)
            h->base &= ~(uintptr_t)HOLD_ALARM;
        kw_spin_unlock(&kw_core_lock, key);
        if (dev == NULL)
            continue;
        state = kw_dev_state(dev);
        if (state == KW_DEV_READY)                                  /* else its registers may have no clock
             * 그렇지 않으면 레지스터에 클록이 없을 수 있다. */
            (void)kw_hwtimer_cancel_alarm(dev);
        n += state == KW_DEV_READY || state == KW_DEV_SUSPENDED;    /* else it has failed or lost its driver: silent
             * 그 외에는 장치가 실패했거나 드라이버를 잃어 아무 동작도 하지 않는다. */
    }
    core_leave();
#endif
#if KW_DT_CLASS_SERIAL > 0
    n += kw_serial_purge(lo, hi);
#endif
#if KW_DT_CLASS_I2C > 0 && KW_CFG_I2C_TARGET
#if KW_CFG_I2C_MAP
    n += kw_i2c_map_purge(lo, hi);                  /* first: a port calls the target functions itself
                                                     * 포트가 타깃 함수를 직접 호출하므로 먼저 처리한다. */
#endif
    n += kw_i2c_target_purge(lo, hi);
#endif
#if KW_DT_CLASS_DMA > 0
    n += kw_dma_purge(lo, hi);
#endif
    (void)lo; (void)hi;
    return n;
}

uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t key = kw_spin_lock(&kw_core_lock);
    uint32_t n = 0;
    struct hold *h;

    for (h = kw_dev_holds; h < HOLDS_END; h++) {
        if (h->base - lo >= hi - lo)                    /* not in the range; the base of a free entry is 0
                                                         * 범위 밖이다. 빈 항목의 base는 0이다. */
            continue;
        if (!(h->base & HOLD_IDLE)) {
            h->dev->state->refs--;
            n++;
        }
        h->dev = NULL;
        h->base = 0u;
    }
    kw_spin_unlock(&kw_core_lock, key);
    return n;
}
#endif

#else /* KW_DT_NUM_DEVICES == 0 / KW_DT_NUM_DEVICES == 0인 경우 */
/* ---- a board without devices ------------------------------------------------
 * 장치가 없는 보드 */
/* No device can be found, so nothing above is ever reached with one.
 * 찾을 수 있는 장치가 없으므로 장치를 인자로 위 코드에 도달할 수 없다. */
int kw_dev_init(uint32_t phase) { (void)phase; return 0; }
const struct kw_device *kw_dev_find_class(const char *name, uint32_t class_id) { (void)name; (void)class_id; return NULL; }
uint8_t kw_dev_find_slot(const char *name, uint32_t class_id) { (void)name; (void)class_id; return 0u; }
const struct kw_device *kw_dev_resolve_slot(uint32_t slot, uint32_t class_id) { (void)slot; (void)class_id; return NULL; }
int kw_dev_get(const struct kw_device *dev) { (void)dev; return KW_ENODEV; }
void kw_dev_put(const struct kw_device *dev) { (void)dev; }
int kw_pm_suspend(void) { return KW_OK; }
int kw_pm_resume(void) { return 0; }
#if KW_CFG_MODULES
int kw_dev_get_from(const struct kw_device *dev, const void *self) { (void)dev; (void)self; return KW_ENODEV; }
void kw_dev_put_from(const struct kw_device *dev, const void *self) { (void)dev; (void)self; }
uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; return 0; }
uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; return 0; }
#endif
#endif /* KW_DT_NUM_DEVICES / KW_DT_NUM_DEVICES 조건 끝. */

#if KW_CFG_DRIVER_MODULES && KW_DT_NUM_UNBOUND == 0
/* No device of this board waits for a loadable driver.
 * 이 보드에는 동적 로드 드라이버를 기다리는 장치가 없다. */
int kw_drv_class_part(const struct kw_device *dev, uint32_t bytes, kw_drv_mutex_t *lock)
{
    (void)dev; (void)bytes;
    if (lock != NULL)
        kw_drv_mutex_init(lock);
    return 1;
}
int kw_driver_register(const struct kw_driver *drv, uint32_t compat) { (void)drv; (void)compat; return KW_ENODEV; }
int kw_driver_unregister(const struct kw_driver *drv) { (void)drv; return KW_ENODEV; }
int kw_driver_unregister_range(const void *lo, const void *hi) { (void)lo; (void)hi; return KW_OK; }
#endif

/* ---- exports for loadable modules ------------------------------------------------------------------
 * 동적 모듈용 내보내기 항목 */
KW_EXPORT_HEADER(device, "kw/device.h");
KW_EXPORT_RULE(device, "const " KW_EXPORT_CODES
               " KW_DEV_UNBOUND KW_DEV_STARTING KW_DEV_READY KW_DEV_STOPPING KW_DEV_SUSPENDED KW_DEV_FAILED");
KW_EXPORT_RULE(device, "nofollow kw_driver kw_devstate");   /* no module reads them: the state through the functions below
                                                             * 모듈은 직접 읽지 않고 아래 함수로 상태를 확인한다. */
/* A device in a structure, the bus of an exchange for example, is only handed on: to a function that takes a device, whose key
 * covers the layout.
 * 교환 작업의 버스처럼 구조체에 든 장치는 장치를 받는 함수에 전달만 한다. 해당 함수의 키에 배치 정보가 들어간다. */
KW_EXPORT_RULE(device, "nofollow kw_device");
#if KW_CFG_MODULES
KW_EXPORT_THIN(device, kw_dev_state);
KW_EXPORT_THIN(device, kw_dev_is_ready);
KW_EXPORT_THIN(device, kw_dev_error);
KW_EXPORT(device, kw_dev_get_from);                         /* kw_dev_get() and kw_dev_put() of a module
                                                             * 모듈의 kw_dev_get()과 kw_dev_put() */
KW_EXPORT(device, kw_dev_put_from);
#endif
KW_EXPORT(device, kw_dev_find_class);
KW_EXPORT(device, kw_dev_find_slot);
KW_EXPORT(device, kw_dev_resolve_slot);
#if KW_CFG_DRIVER_MODULES
KW_EXPORT(device_drv, kw_driver_register);
KW_EXPORT(device_drv, kw_driver_unregister);
#endif
#endif /* KW_CFG_DRIVER_MODEL / KW_CFG_DRIVER_MODEL 설정 */

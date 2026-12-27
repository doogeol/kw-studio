/* A firmware whose devicetree has a device and whose driver comes later, as a module file: the life of both, with a program of
 * two threads that uses the device meanwhile. Then a program of plain C on a stack of its own.
 *
 * The runner tests/emu/run_drvmod.py is the hardware behind the driver, writes the module files into file[] and starts the test
 * with `go`. Exit code 0, or 0x100 + the line of the check that failed.
 * devicetree에 장치가 있고 드라이버는 나중에 모듈 파일로 들어오는 펌웨어다. 두 스레드가 있는 프로그램이 장치를 사용하는 동안
 * 장치와 드라이버의 수명 주기를 확인한다. 이후 자체 스택에서 일반 C 프로그램을 실행한다. 실행기 tests/emu/run_drvmod.py가
 * 드라이버 아래 하드웨어 역할을 하며 모듈 파일을 file[]에 쓰고 `go`로 테스트를 시작한다. 종료 코드는 0 또는 0x100 + 실패한
 * 검사 줄 번호다. */
#include "../kernel/test_image.h"
#include "core/kw_core.h"
#include <kw/drivers/spmi.h>
#include <kw/drv_os.h>
#include <kw/kw_export.h>
#include <kw/kw_module.h>
#include <kw/linker.h>
#include "devicetree_generated.h"
#include "drvmod.h"
#include <string.h>

FATAL_ENDS_THE_RUN

#define MUST(c) do { if (!(c)) finish(0x100u + __LINE__); } while (0)
#define BUS     KW_DT_ALIAS_SPMI0
#define SLAVE   2u
#define WAIT    2000u                       /* ticks: far more than anything here takes
                                             * 틱 단위이며 여기서 어떤 작업보다도 훨씬 길다 */

/* ---- for the program ------------------------------------------------------------------------------------------
 * 프로그램용 */
KW_EXPORT_HEADER(app, "drvmod.h");

static int order;
static kw_atomic_t good[2], asleep[2], bad;   /* results of each thread: KW_OK; KW_ENODEV; anything else
                                               * 스레드별 결과를 KW_OK, KW_ENODEV, 그 외로 나눈다 */

int drvmod_order(void) { return __atomic_load_n(&order, __ATOMIC_ACQUIRE); }
KW_EXPORT(app, drvmod_order);

void drvmod_count(uint32_t who, int result)
{
    kw_atomic_t *n = who > 1u ? &bad : result == KW_OK ? &good[who] : result == KW_ENODEV ? &asleep[who] : &bad;

    (void)kw_atomic_inc(n);
}
KW_EXPORT(app, drvmod_count);

static void set_order(int to) { __atomic_store_n(&order, to, __ATOMIC_RELEASE); }

/* Waits until *p has grown by n.
 * *p가 n만큼 늘 때까지 기다린다. */
static void grows(const kw_atomic_t *p, uint32_t n)
{
    uint32_t from = kw_atomic_get(p), t;

    for (t = 0; kw_atomic_get(p) - from < n; t++) {
        MUST(t < WAIT);
        (void)kw_thread_sleep(1);
    }
}

/* ---- module files -----------------------------------------------------------------------------------------------
 * 모듈 파일 */
enum { DRIVER, PAIR, PLAIN, FILES };
KW_USED volatile struct { const void *data; uint32_t size; } file[FILES];
KW_USED volatile uint32_t ready, go;

static int load(uint32_t which, int argc, char *const argv[]) { return kw_mod_load(file[which].data, file[which].size, argc, argv); }

/* 1: there is a module of this name.
 * 1이면 이 이름의 모듈이 있다. */
static int loaded(const char *name, kw_mod_status_t *out)
{
    kw_mod_status_t list[4];
    uint32_t n = kw_mod_list(list, 4);

    while (n-- > 0u)
        if (strcmp(list[n].name, name) == 0) {
            *out = list[n];
            return 1;
        }
    return 0;
}

static uint32_t refs(void) { return __atomic_load_n(&BUS->state->refs, __ATOMIC_ACQUIRE); }

/* The driver cannot go, and nothing has changed by the attempt: the device works on.
 * 드라이버는 제거할 수 없고 시도해도 아무것도 바뀌지 않아 장치가 계속 동작한다. */
static void driver_stays(uint32_t state)
{
    kw_mod_status_t st;

    MUST(kw_mod_unload("xspmi") == KW_EBUSY);
    MUST(loaded("xspmi", &st) && st.state == KW_MOD_STATE_LIVE && kw_dev_state(BUS) == state);
}

static void no_driver(void)
{
    uint8_t v;

    MUST(kw_dev_state(BUS) == KW_DEV_UNBOUND && !kw_dev_is_ready(BUS));
    MUST(kw_dev_get(BUS) == KW_ENODEV && kw_spmi_reg_read(BUS, SLAVE, 0, &v) == KW_ENODEV);
}

/* ---- the driver and its users -------------------------------------------------------------------------------------
 * 드라이버와 사용자 */
static void driver_and_users(void)
{
    uint32_t before = kw_mod_free_bytes(), n;
    int code = 99;

    /* The device is there from the start, its driver is not.
     * 장치는 처음부터 있지만 드라이버는 없다. */
    no_driver();
    MUST(load(PAIR, 0, NULL) == KW_OK && kw_mod_wait("pair", &code, WAIT) == KW_OK && code == 1);

    /* Loaded: init() has registered the driver, and the driver core has given it the device.
     * 로드하면 init()이 드라이버를 등록하고 드라이버 코어가 장치를 연결한다. */
    MUST(load(DRIVER, 0, NULL) == KW_OK && kw_dev_is_ready(BUS) && refs() == 0u);

    /* Two threads use it.
     * 두 스레드가 사용한다. */
    set_order(DRVMOD_USE);
    MUST(load(PAIR, 0, NULL) == KW_OK);
    grows(&good[0], 20);
    grows(&good[1], 20);
    MUST(refs() == 2u);
    driver_stays(KW_DEV_READY);

    /* The device sleeps: calls of its users end with KW_ENODEV, their references stay good, and it cannot lose its driver.
     * 장치가 절전 상태이면 사용자 호출은 KW_ENODEV로 끝난다. 참조는 계속 유효하고 드라이버는 제거할 수 없다. */
    for (n = 0; n < 5u; n++) {
        MUST(kw_pm_suspend() == KW_OK && kw_dev_state(BUS) == KW_DEV_SUSPENDED);
        grows(&asleep[0], 2);
        grows(&asleep[1], 2);
        driver_stays(KW_DEV_SUSPENDED);
        MUST(kw_pm_resume() == 0 && kw_dev_is_ready(BUS));
        grows(&good[0], 5);
        grows(&good[1], 5);
    }

    /* One of them leaves. The other one still holds the device.
     * 한쪽이 떠나도 다른 쪽이 여전히 장치를 잡고 있다. */
    set_order(DRVMOD_ONE_LEAVES);
    for (n = 0; refs() != 1u; n++) {
        MUST(n < WAIT);
        (void)kw_thread_sleep(1);
    }
    driver_stays(KW_DEV_READY);
    grows(&good[1], 20);

    /* The last one leaves: the driver can go.
     * 마지막 사용자도 떠나면 드라이버를 제거할 수 있다. */
    set_order(DRVMOD_END);
    MUST(kw_mod_wait("pair", &code, WAIT) == KW_OK && code == 0 && refs() == 0u);
    MUST(kw_pm_suspend() == KW_OK);         /* but not while the device sleeps, also without users
                                             * 사용자가 없어도 장치가 절전 상태인 동안에는 안 된다 */
    driver_stays(KW_DEV_SUSPENDED);
    MUST(kw_pm_resume() == 0);
    MUST(kw_mod_unload("xspmi") == KW_OK && BUS->drv == NULL);
    no_driver();
    MUST(kw_mod_free_bytes() == before);

    /* Once more, but the program is ended while it holds two references. They do not outlive it.
     * 이번에는 참조 두 개를 가진 상태에서 프로그램을 종료한다. 두 참조 모두 프로그램과 함께 사라진다. */
    set_order(DRVMOD_USE);
    MUST(load(DRIVER, 0, NULL) == KW_OK && load(PAIR, 0, NULL) == KW_OK);
    grows(&good[0], 5);
    grows(&good[1], 5);
    set_order(DRVMOD_HOLD);                 /* a thread that is ended inside the driver would keep the lock of the bus
                                             * 드라이버 안에서 스레드를 종료하면 버스 잠금을 놓지 못한다 */
    (void)kw_thread_sleep(20);
    MUST(refs() == 2u);
    driver_stays(KW_DEV_READY);
    MUST(kw_mod_unload("pair") == KW_OK && refs() == 0u);
    MUST(kw_mod_unload("xspmi") == KW_OK);
    no_driver();
    MUST(kw_mod_free_bytes() == before && kw_atomic_get(&bad) == 0u);
    MUST(kw_drv_irq_missed == 0u && kw_irq_spurious == 0u);
}

/* ---- a program of plain C -------------------------------------------------------------------------------------------
 * 일반 C 프로그램 */
static int plain(int argc, char *const argv[], kw_mod_status_t *st)
{
    int code = 0;

    MUST(load(PLAIN, argc, argv) == KW_OK && loaded("plain", st) && st->type == KW_MOD_APP);     /* less urgent than this thread
         * 이 스레드보다 우선순위가 낮다 */
    MUST(kw_mod_wait("plain", &code, WAIT) == KW_OK && !loaded("plain", st + 1));
    return code;
}

static void plain_program(void)
{
    static char sum[] = "sum", stack[] = "stack", twice[] = "twice", a[] = "40", b[] = "0x10", c[] = "-14";
    char *const args[] = { sum, a, b, c }, *const where[] = { stack }, *const again[] = { twice };
    kw_mod_status_t st[2];
    uint32_t before = kw_mod_free_bytes(), at;

    MUST(plain(4, args, st) == 42);
    MUST(plain(0, NULL, st) == -1);
    MUST(plain(1, again, st) == 1 && plain(1, again, st) == 1);
    at = (uint32_t)plain(1, where, st);                         /* on its own stack, inside its block
                                                                 * 자체 블록 안에 있는 자기 스택에서 */
    MUST(at >= (uintptr_t)st[0].base && at < (uintptr_t)st[0].base + st[0].size);
    MUST(kw_mod_free_bytes() == before);
}

/* ---- start ------------------------------------------------------------------------------------------------------------
 * 시작 */
static kw_thread_t host_thread;
static uint32_t host_stack[384] TEST_STACK;

static void host(void *arg)
{
    (void)arg;
    MUST(kw_dev_init(1) == 0);
    ready = 1;
    while (!go)
        (void)kw_thread_sleep(1);
    driver_and_users();
    plain_program();
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_mod_init(__kw_code_free_start, (uint32_t)((uintptr_t)__kw_code_free_end - (uintptr_t)__kw_code_free_start)) == KW_OK);
    MUST(kw_dev_init(0) == 0);
    MUST(kw_thread_create(&host_thread, "host", host, NULL, host_stack, sizeof host_stack, 4, KW_CORE(0)) == KW_OK);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}

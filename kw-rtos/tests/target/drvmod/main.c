/* A firmware whose devicetree has a device and whose driver comes later, as a module file: the life of both, with a program of
 * two threads that uses the device meanwhile. Then a program of plain C on a stack of its own.
 *
 * The runner tests/emu/run_drvmod.py is the hardware behind the driver, writes the module files into file[] and starts the test
 * with `go`. Exit code 0, or 0x100 + the line of the check that failed. */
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
#define WAIT    2000u                       /* ticks: far more than anything here takes */

/* ---- for the program ------------------------------------------------------------------------------------------ */
KW_EXPORT_HEADER(app, "drvmod.h");

static int order;
static kw_atomic_t good[2], asleep[2], bad;   /* results of each thread: KW_OK; KW_ENODEV; anything else */

int drvmod_order(void) { return __atomic_load_n(&order, __ATOMIC_ACQUIRE); }
KW_EXPORT(app, drvmod_order);

void drvmod_count(uint32_t who, int result)
{
    kw_atomic_t *n = who > 1u ? &bad : result == KW_OK ? &good[who] : result == KW_ENODEV ? &asleep[who] : &bad;

    (void)kw_atomic_inc(n);
}
KW_EXPORT(app, drvmod_count);

static void set_order(int to) { __atomic_store_n(&order, to, __ATOMIC_RELEASE); }

/* Waits until *p has grown by n. */
static void grows(const kw_atomic_t *p, uint32_t n)
{
    uint32_t from = kw_atomic_get(p), t;

    for (t = 0; kw_atomic_get(p) - from < n; t++) {
        MUST(t < WAIT);
        (void)kw_thread_sleep(1);
    }
}

/* ---- module files ----------------------------------------------------------------------------------------------- */
enum { DRIVER, PAIR, PLAIN, FILES };
KW_USED volatile struct { const void *data; uint32_t size; } file[FILES];
KW_USED volatile uint32_t ready, go;

static int load(uint32_t which, int argc, char *const argv[]) { return kw_mod_load(file[which].data, file[which].size, argc, argv); }

/* 1: there is a module of this name. */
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

/* The driver cannot go, and nothing has changed by the attempt: the device works on. */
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

/* ---- the driver and its users ------------------------------------------------------------------------------------- */
static void driver_and_users(void)
{
    uint32_t before = kw_mod_free_bytes(), n;
    int code = 99;

    /* The device is there from the start, its driver is not. */
    no_driver();
    MUST(load(PAIR, 0, NULL) == KW_OK && kw_mod_wait("pair", &code, WAIT) == KW_OK && code == 1);

    /* Loaded: init() has registered the driver, and the driver core has given it the device. */
    MUST(load(DRIVER, 0, NULL) == KW_OK && kw_dev_is_ready(BUS) && refs() == 0u);

    /* Two threads use it. */
    set_order(DRVMOD_USE);
    MUST(load(PAIR, 0, NULL) == KW_OK);
    grows(&good[0], 20);
    grows(&good[1], 20);
    MUST(refs() == 2u);
    driver_stays(KW_DEV_READY);

    /* The device sleeps: calls of its users end with KW_ENODEV, their references stay good, and it cannot lose its driver. */
    for (n = 0; n < 5u; n++) {
        MUST(kw_pm_suspend() == KW_OK && kw_dev_state(BUS) == KW_DEV_SUSPENDED);
        grows(&asleep[0], 2);
        grows(&asleep[1], 2);
        driver_stays(KW_DEV_SUSPENDED);
        MUST(kw_pm_resume() == 0 && kw_dev_is_ready(BUS));
        grows(&good[0], 5);
        grows(&good[1], 5);
    }

    /* One of them leaves. The other one still holds the device. */
    set_order(DRVMOD_ONE_LEAVES);
    for (n = 0; refs() != 1u; n++) {
        MUST(n < WAIT);
        (void)kw_thread_sleep(1);
    }
    driver_stays(KW_DEV_READY);
    grows(&good[1], 20);

    /* The last one leaves: the driver can go. */
    set_order(DRVMOD_END);
    MUST(kw_mod_wait("pair", &code, WAIT) == KW_OK && code == 0 && refs() == 0u);
    MUST(kw_pm_suspend() == KW_OK);         /* but not while the device sleeps, also without users */
    driver_stays(KW_DEV_SUSPENDED);
    MUST(kw_pm_resume() == 0);
    MUST(kw_mod_unload("xspmi") == KW_OK && BUS->drv == NULL);
    no_driver();
    MUST(kw_mod_free_bytes() == before);

    /* Once more, but the program is ended while it holds two references. They do not outlive it. */
    set_order(DRVMOD_USE);
    MUST(load(DRIVER, 0, NULL) == KW_OK && load(PAIR, 0, NULL) == KW_OK);
    grows(&good[0], 5);
    grows(&good[1], 5);
    set_order(DRVMOD_HOLD);                 /* a thread that is ended inside the driver would keep the lock of the bus */
    (void)kw_thread_sleep(20);
    MUST(refs() == 2u);
    driver_stays(KW_DEV_READY);
    MUST(kw_mod_unload("pair") == KW_OK && refs() == 0u);
    MUST(kw_mod_unload("xspmi") == KW_OK);
    no_driver();
    MUST(kw_mod_free_bytes() == before && kw_atomic_get(&bad) == 0u);
    MUST(kw_drv_irq_missed == 0u && kw_irq_spurious == 0u);
}

/* ---- a program of plain C ------------------------------------------------------------------------------------------- */
static int plain(int argc, char *const argv[], kw_mod_status_t *st)
{
    int code = 0;

    MUST(load(PLAIN, argc, argv) == KW_OK && loaded("plain", st) && st->type == KW_MOD_APP);     /* less urgent than this thread */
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
    at = (uint32_t)plain(1, where, st);                         /* on its own stack, inside its block */
    MUST(at >= (uintptr_t)st[0].base && at < (uintptr_t)st[0].base + st[0].size);
    MUST(kw_mod_free_bytes() == before);
}

/* ---- start ------------------------------------------------------------------------------------------------------------ */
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

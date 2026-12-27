/* Host test of class spmi and its model controller, with a stand-in for the kernel: one host thread, virtual time, every run
 * the same. Beside the common cases: every place at which the hardware can fail or the interrupt can come, the time a
 * sequence takes, the life cycle with a clock that fails, devices on the bus, and the driver loaded at run time.
 * 커널 대역, 호스트 스레드 하나, 가상 시간으로 spmi 클래스와 모델 컨트롤러를 매번 똑같이 호스트 테스트한다. 공통 케이스 외에
 * 하드웨어 오류나 인터럽트가 발생할 수 있는 모든 위치, 시퀀스 소요 시간, 클록 오류가 있는 수명 주기, 버스의 장치와 실행 중에
 * 로드되는 드라이버를 시험한다. */
#include "spmi_world.h"
#include "kw_stub_kernel.h"
#ifdef SPMI_LOADABLE
#include <kw/dtcfg/xspmi.h>
#endif

int checks, failures;

/* Power-on state of everything. boot: the device is up, but nothing schedules and no interrupt is taken.
 * 모든 것을 전원 켠 직후 상태로 둔다. boot이면 장치는 가동 중이지만 스케줄링하지 않고 인터럽트도 받지 않는다. */
static void world_reset(int boot)
{
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof(struct kw_devstate));
    memset(kw_dev_spmi0.data, 0, sizeof(struct xspmi_data));
    kw_drv_irq_missed = 0;
    kw_irq_spurious = 0;
    world_power_on();
    if (!boot)
        kw_stub_start();
#ifdef SPMI_LOADABLE
    for (i = 0; i < KW_DT_NUM_UNBOUND; i++) {
        kw_unbound[i].dev->api = kw_api_none;
        kw_unbound[i].dev->drv = NULL;
    }
    CHECK(kw_dev_init(1) == 0 && !kw_dev_is_ready(BUS));
    CHECK(kw_spmi_driver_register(&kw_drv_xspmi, KW_DT_COMPAT_XSPMI) == KW_OK);
#else
    CHECK(kw_dev_init(1) == 1);                     /* the slave whose node hides its version
                                                     * 노드에서 버전을 밝히지 않는 슬레이브 */
#endif
    CHECK(kw_dev_is_ready(BUS));
    (void)world_trace();
}

static void test_cases(void)
{
    world_reset(0);
    spmi_cases();
    CHECK(kw_sim_violations == 0u && kw_drv_irq_missed == 0u && kw_irq_spurious == 0u);
    if (kw_sim_violations != 0u)
        printf("%s\n", kw_sim_last_violation());
}

/* ---- devices on the bus, or the driver of the bus ------------------------------------------------------------
 * 버스의 장치 또는 버스 드라이버 */
#ifndef SPMI_LOADABLE
static void test_devices(void)
{
    world_reset(0);
    CHECK(kw_dev_is_ready(&kw_dev_new) && kw_dev_is_ready(&kw_dev_old));
    CHECK(spmi_slave_reg(s3, 0x10) == 0x5A && spmi_slave_reg(s5, 0x10) == 0x5A);
    CHECK(kw_dev_error(&kw_dev_mistaken) == KW_EIO);        /* the reason why the property exists / 이 속성이 있는 이유 */
}
#else
static void test_devices(void)
{
    const struct kw_driver bad = { .isr = kw_drv_xspmi.isr, .probe = kw_drv_xspmi.probe,
                                   .api = &(const struct kw_spmi_ops){ .cmd = xspmi_api.cmd, .read_cmd = xspmi_api.read_cmd } };
    uint8_t v = 0;

    world_reset(0);
    CHECK(kw_spmi_write(BUS, 3, 0, &v, 1) == KW_OK);
    CHECK(kw_driver_unregister(&kw_drv_xspmi) == KW_OK && simclk_on[1] == 0 && clockless == 0u);
    CHECK(kw_spmi_write(BUS, 3, 0, &v, 1) == KW_ENODEV);
    CHECK(kw_spmi_driver_register(&bad, KW_DT_COMPAT_XSPMI) == KW_EINVAL);          /* no write_cmd() / write_cmd()가 없다. */
    CHECK(kw_spmi_driver_register(&kw_drv_xspmi, KW_DT_COMPAT_XSPMI) == KW_OK && simclk_on[1] == 1);
    CHECK(kw_spmi_read(BUS, 3, 0, &v, 1) == KW_OK && kw_sim_violations == 0u);
}
#endif

/* ---- time ---------------------------------------------------------------------------------------------------
 * 시간 */
static void test_time(void)
{
    uint8_t b[16] = { 0 };
    uint64_t t0;

    world_reset(1);                                 /* boot: the wait polls once per microsecond
                                                     * 부팅 중 대기는 마이크로초마다 한 번 폴링한다. */
    t0 = kw_sim_time_us();
    CHECK(kw_spmi_write(BUS, 3, 0, b, 16) == KW_OK && kw_sim_time_us() - t0 >= 18u && kw_sim_time_us() - t0 <= 19u);
    hw.stall = 1;
    t0 = kw_sim_time_us();
    CHECK(kw_spmi_write(BUS, 3, 0, b, 16) == KW_ETIMEOUT);
    CHECK(kw_sim_time_us() - t0 >= 20000u && kw_sim_time_us() - t0 <= 20010u && kw_sim_violations == 0u);
}

/* ---- faults ------------------------------------------------------------------------------------------------------
 * 오류 */
static int reference(uint8_t *b)        /* a write and a read of 7 bytes / 7바이트 쓰기와 읽기 */
{
    int r = kw_spmi_write(BUS, 3, 0x40, (const uint8_t *)"abcdefg", 7);

    return r == KW_OK ? kw_spmi_read(BUS, 3, 0x40, b, 7) : r;
}

static void test_fault_sweep(void)
{
    static uint8_t b[8];
    uint32_t boot, mode, n, total, ok = 0, bad = 0;
    uint64_t a0, t0;
    int r;

    for (boot = 0; boot < 2; boot++) {
        world_reset((int)boot);
        a0 = kw_sim_access_count();
        CHECK(reference(b) == KW_OK && memcmp(b, "abcdefg", 8) == 0);
        total = (uint32_t)(kw_sim_access_count() - a0);
        for (mode = 0; mode < 2; mode++)
            for (n = 1; n <= total + 1u; n++) {
                world_reset((int)boot);
                kw_sim_at_access(n, mode ? xspmi_model_freeze : xspmi_model_kill, &hw);
                t0 = kw_sim_time_us();
                r = reference(b);
                ok += r == KW_OK;
                bad += r != KW_OK;
                CHECK(r == KW_OK || r == KW_ETIMEOUT || r == KW_EIO);
                CHECK(kw_sim_time_us() - t0 < 100000u);
                CHECK(spmi0_data()->bus.lock.nest == 0u && kw_dev_is_ready(BUS));
                /* A device that is stuck with its interrupt on is the one thing that breaks a rule: a storm.
                 * 규칙을 어기는 유일한 경우는 장치가 인터럽트를 켠 채 멈춰 폭주하는 경우다. */
                CHECK(kw_sim_violations == 0u ||
                      (mode == 1u && kw_sim_violations == 1u && strstr(kw_sim_last_violation(), "storm") != NULL));
            }
    }
    printf("fault behind every register access of two sequences: %u ok, %u errors\n", (unsigned)ok, (unsigned)bad);
    CHECK(ok >= 4u && bad >= 20u);
}

/* The sequence ends at every register access of the calls.
 * 호출 중의 모든 레지스터 접근 위치에서 차례로 시퀀스를 끝낸다. */
static void jump(void *arg) { (void)arg; hw.stall = 0; kw_sim_time_advance(100); }

static void test_interrupt_position_sweep(void)
{
    static uint8_t b[8];
    uint32_t boot, n, total;
    uint64_t a0;

    world_reset(0);
    a0 = kw_sim_access_count();
    CHECK(reference(b) == KW_OK);
    total = (uint32_t)(kw_sim_access_count() - a0);
    for (boot = 0; boot < 2; boot++)
        for (n = 1; n <= total; n++) {
            world_reset((int)boot);
            memset(b, 0, sizeof b);
            kw_sim_at_access(n, jump, NULL);
            CHECK(reference(b) == KW_OK && memcmp(b, "abcdefg", 8) == 0);
            CHECK(kw_sim_violations == 0u && kw_drv_irq_missed == 0u && kw_sim_irq_level(KW_DT_SPMI0_IRQ) == 0);
        }
    /* The end comes when the time is up already, in every step of the clean-up. The next call sees nothing of it.
     * 시간 초과 뒤 정리의 각 단계에서 완료가 오는 경우를 시험한다. 다음 호출에 영향이 없어야 한다. */
    for (boot = 0; boot < 2; boot++)
        for (n = 1; n <= 12u; n++) {
            int r;

            world_reset((int)boot);
            hw.stall = 1;
            kw_sim_at_access(boot ? 20000u + n : n, jump, NULL);
            r = kw_spmi_write(BUS, 3, 0x40, (const uint8_t *)"x", 1);
            CHECK(r == KW_OK || r == KW_ETIMEOUT);
            hw.stall = 0;
            CHECK(reference(b) == KW_OK && memcmp(b, "abcdefg", 8) == 0 && kw_sim_violations == 0u);
        }
}

/* ---- contexts and life cycle ----------------------------------------------------------------------------------------
 * 실행 문맥과 수명 주기 */
static void test_masked(void)
{
    static uint8_t b[8];
    uint32_t key;

    world_reset(0);
    key = kw_irq_lock();
    CHECK(kw_spmi_read(BUS, 3, 0, b, 1) == KW_EISR);        /* refused, and the sequence does not go on
                                                             * 거부되고 시퀀스가 계속되지 않는다. */
    kw_irq_unlock(key);
    CHECK(hw.busy == 0u && spmi0_data()->bus.lock.nest == 0u && reference(b) == KW_OK);
}

static void test_life(void)
{
    uint8_t v;

    world_reset(0);                                 /* no clock: nobody touches the registers
                                                     * 클록이 없으면 아무도 레지스터를 건드리지 않는다. */
    CHECK(kw_pm_suspend() == KW_OK);
    simclk_fail = KW_ETIMEOUT;
    CHECK(kw_pm_resume() >= 1 && kw_dev_error(BUS) == KW_ETIMEOUT && kw_spmi_read(BUS, 3, 0, &v, 1) == KW_ENODEV);
    BUS->drv->remove(BUS);                          /* also behind a failed resume(): nothing to stop
                                                     * resume() 실패 뒤에도 멈출 것이 없다. */
    CHECK(simclk_on[1] == 0 && clockless == 0u);

    world_reset(0);                                 /* nothing answers at the address: absent, the clock is off again
                                                     * 해당 주소에서 응답이 없으면 미장착으로 보고 클록을 다시 끈다. */
    CHECK(kw_pm_suspend() == KW_OK);
    xspmi_model_kill(&hw);
    CHECK(kw_pm_resume() >= 1 && kw_dev_error(BUS) == KW_ENODEV && simclk_on[1] == 0 && clockless == 0u);
    BUS->drv->remove(BUS);
    CHECK(simclk_on[1] == 0 && clockless == 0u);

    world_reset(0);
    BUS->drv->remove(BUS);
    CHECK(simclk_on[1] == 0 && clockless == 0u && kw_regfile_get(&hw.regs, XSPMI_CTRL) == 0u && kw_sim_violations == 0u);
}

int main(void)
{
    test_cases();
    test_devices();
    test_time();
    test_fault_sweep();
    test_interrupt_position_sweep();
    test_masked();
    test_life();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

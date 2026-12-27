/* Host test of class i2c, its model controller and a chip on the bus, with a stand-in for the kernel: one host thread,
 * virtual time, every run the same. Beside the common cases: every place at which the hardware can fail or an interrupt can
 * come, the time a transfer takes, the life cycle with a clock that fails.
 * 커널 대역과 호스트 스레드 하나, 가상 시간으로 i2c 클래스, 모델 컨트롤러와 버스의 칩을 매번 똑같이 호스트 테스트한다. 공통
 * 케이스에 더해 하드웨어 오류나 인터럽트가 발생할 수 있는 모든 지점, 전송 시간, 클록 오류가 있는 수명 주기를 확인한다. */
#include "i2c_world.h"
#include "kw_stub_kernel.h"

int checks, failures;

void world_step(void) { kw_sim_time_advance(1); }

/* Power-on state of everything. boot: the devices are up, but nothing schedules and no interrupt is taken.
 * 모든 것을 전원 켠 직후 상태로 둔다. boot이면 장치는 가동 중이지만 스케줄링하지 않고 인터럽트도 받지 않는다. */
static void world_reset(int boot)
{
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof(struct kw_devstate));
    memset(kw_dev_i2c0.data, 0, sizeof(struct xi2c_data));
    kw_drv_irq_missed = 0;
    kw_irq_spurious = 0;
    world_power_on();
    if (!boot)
        kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(BUS));
    xi2c_model_log_clear(&hw);
}

static void test_cases(void)
{
    world_reset(0);
    i2c_cases();
    CHECK(kw_sim_violations == 0u && kw_drv_irq_missed == 0u && kw_irq_spurious == 0u);
    if (kw_sim_violations != 0u)
        printf("%s\n", kw_sim_last_violation());
}

/* ---- time -------------------------------------------------------------------------------------------------
 * 시간 */
static void test_time(void)
{
    const uint32_t tick = 1000000u / KW_CFG_TICK_HZ;
    uint64_t t0;

    /* before the kernel runs every wait polls: the time on the wires and a microsecond per command, no more
     * 커널 실행 전에는 모든 대기가 폴링한다. 선에서 걸리는 시간과 명령당 1마이크로초만 걸린다. */
    world_reset(1);
    CHECK(simclk_on[BUS_CLOCK] == 1);
    t0 = kw_sim_time_us();
    CHECK(kw_i2c_write(BUS, ADDR, "\x10\x01", 2) == KW_OK);
    CHECK(kw_sim_time_us() - t0 >= 290u && kw_sim_time_us() - t0 <= 300u);
    CHECK(kw_sim_time_us() - hw.stop_us <= 12u);
    /* with interrupts: the STOP ends with its interrupt, not at its time limit
     * 인터럽트를 쓰면 STOP은 제한 시각이 아니라 해당 인터럽트가 올 때 끝난다. */
    world_reset(0);
    CHECK(kw_i2c_write(BUS, ADDR, "\x10\x01", 2) == KW_OK && kw_sim_time_us() - hw.stop_us <= tick);
    /* the time-out is the promised one, in both ways of waiting
     * 두 대기 방식 모두 약속된 시간에 시간 초과가 발생한다. */
    world_reset(1);
    xi2c_model_hold_at(&hw, 1, ~0u);
    t0 = kw_sim_time_us();
    CHECK(kw_i2c_write(BUS, ADDR, "\x10\x01", 2) == KW_ETIMEOUT);
    CHECK(kw_sim_time_us() - t0 >= 100270u && kw_sim_time_us() - t0 <= 101000u);
    CHECK(kw_sim_violations == 0u);
}

/* ---- faults -------------------------------------------------------------------------------------------------
 * 오류 */
static int reference(uint8_t *b)        /* 4 bytes out, 4 bytes in / 4바이트를 보내고 4바이트를 받는다. */
{
    return kw_i2c_write_read(BUS, ADDR, "\x40\x01\x02\x03", 4, b, 4);
}
#define REFERENCE_LOG "S5A+40+01+02+03+R5B+00+00+00+00-P"

static void test_fault_sweep(void)
{
    static uint8_t b[4];
    uint32_t boot, mode, n, total, ok = 0, bad = 0;
    uint64_t a0, t0;
    int r;

    for (boot = 0; boot < 2; boot++) {
        world_reset((int)boot);
        a0 = kw_sim_access_count();
        CHECK(reference(b) == KW_OK && strcmp(xi2c_model_log(&hw), REFERENCE_LOG) == 0);
        total = (uint32_t)(kw_sim_access_count() - a0);
        for (mode = 0; mode < 2; mode++)
            for (n = 1; n <= total + 1u; n++) {
                world_reset((int)boot);
                CHECK(kw_i2c_set_timeout(BUS, boot ? 2 : 100) == KW_OK);    /* boot polls every microsecond of it
                     * 부팅 중에는 마이크로초마다 폴링한다. */
                kw_sim_at_access(n, mode ? xi2c_model_freeze : xi2c_model_kill, &hw);
                t0 = kw_sim_time_us();
                r = reference(b);
                ok += r == KW_OK;
                bad += r != KW_OK;
                CHECK(r == KW_OK || r == KW_ETIMEOUT || r == KW_EAGAIN || r == KW_EBUSY || r == KW_ENODEV || r == KW_EIO);
                CHECK(kw_sim_time_us() - t0 < 300000u);
                CHECK(i2c0_data()->bus.lock.nest == 0u && kw_dev_is_ready(BUS));
                /* A device that is stuck with its interrupt on is the one thing that breaks a rule: a storm.
                 * 규칙을 어기는 유일한 경우는 장치가 인터럽트를 켠 채 멈춰 폭주하는 경우다. */
                CHECK(kw_sim_violations == 0u ||
                      (mode == 1u && kw_sim_violations == 1u && strstr(kw_sim_last_violation(), "storm") != NULL));
            }
    }
    printf("fault behind every register access of a transfer: %u ok, %u errors\n", (unsigned)ok, (unsigned)bad);
    CHECK(ok >= 4u && bad > 100u);
}

/* Time passes at one register access, so that the running command ends there and its interrupt comes.
 * 특정 레지스터 접근에서 시간을 진행해 실행 중인 명령이 그때 끝나고 인터럽트가 오게 한다. */
static void jump(void *arg) { kw_sim_time_advance(*(uint32_t *)arg); }

static void test_interrupt_position_sweep(void)
{
    static uint8_t b[4];
    uint32_t steps[3] = { 10, 100, 1000 }, i, n, total;
    uint64_t a0;

    world_reset(0);
    a0 = kw_sim_access_count();
    CHECK(reference(b) == KW_OK);
    total = (uint32_t)(kw_sim_access_count() - a0);
    for (i = 0; i < 6u; i++)
        for (n = 1; n <= total; n++) {
            world_reset(i >= 3u);
            kw_sim_at_access(n, jump, &steps[i % 3u]);
            CHECK(reference(b) == KW_OK && strcmp(xi2c_model_log(&hw), REFERENCE_LOG) == 0);
            CHECK(kw_sim_violations == 0u && kw_drv_irq_missed == 0u && kw_sim_irq_level(KW_DT_I2C0_IRQ) == 0);
        }
}

/* A transfer hangs in its fourth byte until its time is up; the clock line is let go at every register access, before the
 * time-out and in every step of the clean-up behind it. The next transfer must not see anything of it.
 * 네 번째 바이트에서 시간 초과까지 전송이 멈춘다. 시간 초과 전과 이후 정리 과정의 각 단계에서 레지스터에 접근하는 모든 지점을
 * 돌아가며 클록 선을 놓는다. 다음 전송에 영향이 없어야 한다. */
static void let_go(void *arg)
{
    (void)arg;
    xi2c_model_hold_scl(&hw, 0);
    kw_sim_time_advance(100);                       /* the command ends now / 명령이 지금 끝난다. */
}

static void test_late_completion(void)
{
    static uint8_t b[4];
    uint32_t boot, n, held, total, late = 0;
    uint64_t a0;
    int r;

    for (boot = 0; boot < 2u; boot++) {
        total = 1;
        for (n = 0; n <= total; n++) {
            world_reset((int)boot);
            CHECK(kw_i2c_set_timeout(BUS, boot ? 1 : 12) == KW_OK);
            xi2c_model_hold_at(&hw, 3, ~0u);
            a0 = kw_sim_access_count();
            if (n != 0u)
                kw_sim_at_access(n, let_go, NULL);
            r = reference(b);
            held = (uint32_t)(kw_sim_access_count() - a0);
            if (n == 0u)
                total = held;
            CHECK(r == KW_OK || r == KW_ETIMEOUT);
            late += r != KW_OK;
            world_fresh();
            CHECK(kw_i2c_set_timeout(BUS, KW_CFG_I2C_TIMEOUT_MS) == KW_OK);
            CHECK(reference(b) == KW_OK && i2c0_data()->need_stop == 0u && b[0] == 0u);
            CHECK(strcmp(xi2c_model_log(&hw) + (hw.log[0] == 'P'), REFERENCE_LOG) == 0);
            CHECK(kw_sim_violations == 0u && i2c0_data()->bus.lock.nest == 0u);
        }
    }
    CHECK(late > 10u);
}

/* ---- the end of a registration -------------------------------------------------------------------------------
 * 등록 해제 */
#if KW_CFG_I2C_TARGET
/* The other controller sends a byte in the middle of kw_i2c_target_unregister(): its interrupt comes as soon as the driver
 * releases its lock, while the driver still knows the address.
 * kw_i2c_target_unregister() 도중 상대 컨트롤러가 한 바이트를 보낸다. 드라이버가 아직 주소를 알고 있는 동안 잠금을 풀자마자
 * 인터럽트가 온다. */
static void byte_arrives(void *arg)
{
    (void)arg;
    xi2c_model_ext_begin(&hw, XI2C_EXT_WRITE, 5);
    kw_sim_time_advance(1);
}

static void test_unregister(void)
{
    static struct recorder rec;
    uint32_t n;
    int ack;

    for (n = 1; n <= 2u; n++) {                     /* unregister() writes two registers
                                                     * unregister()는 레지스터 두 개에 쓴다. */
        recorder_init(&rec, OWN);
        world_reset(0);
        CHECK(kw_i2c_target_register(BUS, &rec.tgt) == KW_OK && other_start(OWN, 0) == 1);
        kw_sim_at_access(n, byte_arrives, NULL);
        CHECK(kw_i2c_target_unregister(BUS, &rec.tgt) == KW_OK && strcmp(rec.log, "W") == 0);
        world_step();
        CHECK(xi2c_model_ext_done(&hw, &ack) == 1 && ack == 0);         /* refused, not left hanging
             * 대기 상태로 남기지 않고 거부한다. */
        CHECK(kw_sim_violations == 0u);
    }
}
#else
static void test_unregister(void) { }
#endif

/* ---- contexts ---------------------------------------------------------------------------------------------------
 * 실행 문맥 */
static void test_masked(void)
{
    static uint8_t b[4];
    uint32_t key;

    world_reset(0);
    key = kw_irq_lock();
    CHECK(reference(b) == KW_EISR);                 /* refused, and the engine is not left running
                                                     * 거부하고 엔진이 계속 동작하지 않게 한다. */
    kw_irq_unlock(key);
    CHECK(!(kw_reg_read32(KW_DT_I2C0_REG_BASE + XI2C_STATUS) & XI2C_ST_ACTIVE) && i2c0_data()->bus.lock.nest == 0u);
    CHECK(reference(b) == KW_OK);
}

/* ---- life cycle ------------------------------------------------------------------------------------------------------
 * 수명 주기 */
static void test_life(void)
{
    static uint8_t b[1];

    /* no clock: the device fails and nobody touches its registers
     * 클록이 없으면 장치가 실패하고 아무도 레지스터를 건드리지 않는다. */
    world_reset(0);
    CHECK(kw_pm_suspend() == KW_OK);
    simclk_fail = KW_ETIMEOUT;
    CHECK(kw_pm_resume() >= 1 && kw_dev_state(BUS) == KW_DEV_FAILED && kw_dev_error(BUS) == KW_ETIMEOUT);
    CHECK(kw_i2c_read(BUS, ADDR, b, 1) == KW_ENODEV);
    BUS->drv->remove(BUS);                        /* also behind a failed resume(): nothing to stop
                                                   * resume() 실패 뒤에도 멈출 것이 없다. */
    CHECK(simclk_on[BUS_CLOCK] == 0 && clockless == 0u);

    /* nothing answers at the address: absent, and the clock is off again
     * 해당 주소에서 응답이 없으면 미장착으로 보고 클록을 다시 끈다. */
    world_reset(0);
    CHECK(kw_pm_suspend() == KW_OK);
    xi2c_model_kill(&hw);
    CHECK(kw_pm_resume() >= 1 && kw_dev_error(BUS) == KW_ENODEV && simclk_on[BUS_CLOCK] == 0 && clockless == 0u);

    /* remove() of a device that works
     * 정상 동작하는 장치의 remove() */
    world_reset(0);
    BUS->drv->remove(BUS);
    CHECK(simclk_on[BUS_CLOCK] == 0 && clockless == 0u && kw_regfile_get(&hw.regs, XI2C_CTRL) == 0u);
    CHECK(kw_sim_violations == 0u);
}

int main(void)
{
    test_cases();
    test_time();
    test_fault_sweep();
    test_interrupt_position_sweep();
    test_late_completion();
    test_unregister();
    test_masked();
    test_life();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}

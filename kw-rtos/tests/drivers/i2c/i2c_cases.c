/* Class i2c with the model controller and a chip on its bus: the cases that do not depend on what makes time pass. They run
 * on the kernel stand-in and on the real kernel with one and with several cores.
 * 모델 컨트롤러와 그 버스의 칩으로 i2c 클래스를 시험한다. 시간 경과 방식과 관계없는 케이스를 커널 대역과 단일 및 다중 코어의
 * 실제 커널에서 실행한다. */
#include "i2c_world.h"
#include "none/xpmic.h"

static int is(const char *log) { return strcmp(xi2c_model_log(&hw), log) == 0; }

/* A caller's buffer at an odd address, with a guard behind it.
 * 홀수 주소에 놓인 호출자 버퍼다. 뒤에 보호값을 둔다. */
static uint32_t store[40];
static uint8_t *odd(void)
{
    memset(store, 0xEE, sizeof store);
    return (uint8_t *)store + 1;
}

static int works(void)              /* the bus is as good as new / 버스가 처음과 같은 상태다. */
{
    uint8_t *b = odd();
    int r;

    world_fresh();
    r = kw_i2c_write_read(BUS, ADDR, "\x10", 1, b, 2);
    return r == KW_OK && b[0] == 0xA0 && b[1] == 0xA1 && b[2] == 0xEE && is("S5A+10+R5B+A0+A1-P");
}

/* ---- transfers -------------------------------------------------------------------------------------------
 * 전송 */
static void transfers(void)
{
    static const uint8_t out[4] = { 0x40, 1, 2, 3 };
    struct kw_i2c_msg m[3];
    uint8_t *b = odd();
    uint32_t stops;

    world_fresh();
    CHECK(kw_i2c_write_read(BUS, ADDR, "\x10", 1, b, 4) == KW_OK);
    CHECK(is("S5A+10+R5B+A0+A1+A2+A3-P"));
    CHECK(b[0] == 0xA0 && b[1] == 0xA1 && b[2] == 0xA2 && b[3] == 0xA3 && b[4] == 0xEE);

    world_fresh();
    stops = hw.stops;
    CHECK(kw_i2c_write(BUS, ADDR, out, 4) == KW_OK);
    CHECK(chip.reg[0x40] == 1 && chip.reg[0x41] == 2 && chip.reg[0x42] == 3 && hw.stops == stops + 1u);
    CHECK(is("S5A+40+01+02+03+P"));

    world_fresh();                                          /* the pointer of the chip stands at 0x43
                                                             * 칩의 포인터가 0x43에 있다. */
    chip.reg[0x43] = 0x77;
    b = odd();
    CHECK(kw_i2c_read(BUS, ADDR, b, 1) == KW_OK && b[0] == 0x77 && b[1] == 0xEE && is("S5B+77-P"));

    /* an address alone: is somebody there?
     * 주소만 보내 장치가 있는지 확인한다. */
    world_fresh();
    CHECK(kw_i2c_write(BUS, ADDR, NULL, 0) == KW_OK && is("S5A+P"));
    world_fresh();
    CHECK(kw_i2c_write(BUS, 0x2E, NULL, 0) == KW_ENODEV && is("S5C-P"));

    /* three messages, two of them in the same direction
     * 메시지 세 개 중 두 개는 방향이 같다. */
    world_fresh();
    b = odd();
    m[0] = (struct kw_i2c_msg){ .buf = (uint8_t *)(uintptr_t)out, .len = 2, .flags = KW_I2C_M_WRITE };
    m[1] = (struct kw_i2c_msg){ .buf = (uint8_t *)(uintptr_t)"\x11", .len = 1, .flags = KW_I2C_M_WRITE };
    m[2] = (struct kw_i2c_msg){ .buf = b, .len = 1, .flags = KW_I2C_M_READ };
    CHECK(kw_i2c_transfer(BUS, ADDR, m, 3) == KW_OK && b[0] == 0xA1 && is("S5A+40+01+R5A+11+R5B+A1-P"));

    /* a chip that is slow in every byte
     * 바이트마다 느린 칩 */
    world_fresh();
    chip.bus.stretch_us = 700;
    b = odd();
    CHECK(kw_i2c_write_read(BUS, ADDR, "\x20", 1, b, 3) == KW_OK && b[0] == 0xB0 && b[2] == 0xB2);
    CHECK(works());
}

static void arguments(void)
{
    static uint8_t big[1];
    const struct kw_i2c_msg none = { .buf = NULL, .len = 1 };
    uint64_t before;

    world_fresh();
    before = kw_sim_access_count();
    CHECK(kw_i2c_write(BUS, 0x80, big, 1) == KW_EINVAL);
    CHECK(kw_i2c_transfer(BUS, ADDR, &none, 0) == KW_EINVAL && kw_i2c_transfer(BUS, ADDR, NULL, 1) == KW_EINVAL);
    CHECK(kw_i2c_transfer(BUS, ADDR, &none, 1) == KW_EINVAL);
    CHECK(kw_i2c_write(BUS, ADDR, big, 70000) == KW_EINVAL && kw_i2c_read(BUS, ADDR, big, 65536) == KW_EINVAL);
    CHECK(kw_i2c_write_read(BUS, ADDR, big, 65536, big, 1) == KW_EINVAL &&
          kw_i2c_write_read(BUS, ADDR, big, 1, big, 70000) == KW_EINVAL);
    CHECK(kw_i2c_set_speed(BUS, 100) == KW_EINVAL && kw_i2c_set_speed(BUS, KW_I2C_MIN_HZ - 1u) == KW_EINVAL);
    CHECK(kw_i2c_set_timeout(BUS, 0) == KW_EINVAL && kw_i2c_set_timeout(BUS, 60001) == KW_EINVAL);
    CHECK(kw_sim_access_count() == before && i2c0_data()->bus.hz == 100000u);
}

/* ---- what the chip and the wires can do to a transfer --------------------------------------------------------
 * 칩과 배선이 전송에 미치는 영향 */
static void refusals(void)
{
    static const uint8_t out[4] = { 0x50, 1, 2, 3 };
    uint8_t *b = odd();

    world_fresh();
    CHECK(kw_i2c_write_read(BUS, 0x2E, "\x10", 1, b, 4) == KW_ENODEV && is("S5C-P") && b[0] == 0xEE);
    CHECK(works());

    world_fresh();
    chip.nack_at = 3;
    CHECK(kw_i2c_write(BUS, ADDR, out, 4) == KW_EIO && is("S5A+50+01+02-P"));
    CHECK(chip.reg[0x50] == 1 && chip.reg[0x51] == 0);
    CHECK(works());

    /* the second message is refused: the first one has arrived
     * 두 번째 메시지는 거부되었고 첫 번째 메시지는 도착했다. */
    world_fresh();
    chip.nack_at = 1;
    CHECK(kw_i2c_write_read(BUS, ADDR, "\x10", 1, b, 1) == KW_EIO && is("S5A+10-P"));
    CHECK(works());
}

static void arbitration(void)
{
    uint8_t *b = odd();
    uint32_t stops, starts;

    world_fresh();
    stops = hw.stops;
    xi2c_model_lose_at(&hw, 1);
    CHECK(kw_i2c_write(BUS, ADDR, "\x60\x01", 2) == KW_EAGAIN);
    CHECK(is("S5A+A") && hw.stops == stops);                /* the bus belongs to the winner: no STOP
                                                             * 버스는 중재에서 이긴 쪽의 소유이므로 STOP을 보내지 않는다. */
    starts = hw.starts;
    CHECK(kw_i2c_write(BUS, ADDR, "\x60\x01", 2) == KW_EBUSY && hw.starts == starts);
    xi2c_model_bus_busy(&hw, 0);
    CHECK(works());

    world_fresh();                                          /* lost in the address, and behind a repeated START
                                                             * 주소 전송 중과 반복 START 뒤에 중재에서 졌다. */
    xi2c_model_lose_at(&hw, 0);
    CHECK(kw_i2c_read(BUS, ADDR, b, 1) == KW_EAGAIN && is("SA"));
    world_fresh();
    xi2c_model_lose_at(&hw, 2);
    CHECK(kw_i2c_write_read(BUS, ADDR, "\x10", 1, b, 1) == KW_EAGAIN && is("S5A+10+RA"));
    CHECK(works());

    /* somebody else has the bus: one millisecond of patience, nothing on the wires
     * 다른 쪽이 버스를 잡고 있다. 1밀리초만 기다리고 선에 아무것도 보내지 않는다. */
    world_fresh();
    xi2c_model_bus_busy(&hw, 1);
    starts = hw.starts;
    CHECK(kw_i2c_read(BUS, ADDR, b, 1) == KW_EBUSY && hw.starts == starts && is(""));
    CHECK(works());
}

static void held_lines(void)
{
    uint32_t limit = i2c0_data()->bus.timeout_ms * 1000u + 3u * i2c0_data()->bus.byte_us;
    uint8_t *b = odd();
    uint64_t t0;

    /* the clock line is held for good in byte 1 of the message
     * 메시지의 바이트 1에서 클록 선을 계속 잡는다. */
    world_fresh();
    xi2c_model_hold_at(&hw, 1, ~0u);
    t0 = kw_sim_time_us();
    CHECK(kw_i2c_write(BUS, ADDR, "\x60\x01", 2) == KW_ETIMEOUT);
    CHECK(kw_sim_time_us() - t0 >= limit && hw.aborts != 0u);
    CHECK(kw_i2c_read(BUS, ADDR, b, 1) == KW_EBUSY && kw_i2c_read(BUS, ADDR, b, 1) == KW_EBUSY);
    CHECK(kw_i2c_recover(BUS) == KW_ETIMEOUT);              /* no clock pulse comes through either
                                                             * 클록 펄스도 통과하지 못한다. */
    xi2c_model_hold_scl(&hw, 0);
    xi2c_model_hold_sda(&hw, 5);                            /* and now a chip in the middle of a byte holds the data line
                                                             * 이제 바이트를 전송 중인 칩이 데이터 선을 잡는다. */
    CHECK(kw_i2c_recover(BUS) == KW_OK);
    CHECK(works());

    xi2c_model_hold_sda(&hw, ~0u);
    CHECK(kw_i2c_read(BUS, ADDR, b, 1) == KW_EBUSY);
    CHECK(kw_i2c_recover(BUS) == KW_ETIMEOUT);
    CHECK(works());

    /* held during one transfer and let go afterwards: the next transfer sends the STOP that is owed
     * 한 번 전송하는 동안 잡았다가 뒤에 놓는다. 다음 전송에서 아직 보내지 못한 STOP을 보낸다. */
    world_fresh();
    xi2c_model_hold_at(&hw, 1, ~0u);
    CHECK(kw_i2c_write(BUS, ADDR, "\x60\x01", 2) == KW_ETIMEOUT);
    xi2c_model_hold_scl(&hw, 0);
    xi2c_model_log_clear(&hw);
    b = odd();
    CHECK(kw_i2c_write_read(BUS, ADDR, "\x10", 1, b, 1) == KW_OK && b[0] == 0xA0 && is("PS5A+10+R5B+A0-P"));
    CHECK(works());

    /* a time-out of its own
     * 자체 시간 초과 */
    world_fresh();
    CHECK(kw_i2c_set_timeout(BUS, 10) == KW_OK && i2c0_data()->bus.timeout_ms == 10u);
    xi2c_model_hold_at(&hw, 0, 40000);
    t0 = kw_sim_time_us();
    CHECK(kw_i2c_read(BUS, ADDR, b, 1) == KW_ETIMEOUT && kw_sim_time_us() - t0 >= 10000u);
    CHECK(kw_i2c_set_timeout(BUS, KW_CFG_I2C_TIMEOUT_MS) == KW_OK);
    world_fresh();
    CHECK(kw_i2c_recover(BUS) == KW_OK);
    CHECK(works());
}

static void speed(void)
{
    const struct kw_i2c_bus *bus = &i2c0_data()->bus;

    CHECK(bus->hz == 100000u && bus->byte_us == 90u && kw_regfile_get(&hw.regs, XI2C_CLKDIV) == 39u);
    CHECK(kw_i2c_set_speed(BUS, 400000) == KW_OK);
    CHECK(kw_regfile_get(&hw.regs, XI2C_CLKDIV) == 9u && xi2c_model_scl_ns(&hw) == 2500u);
    CHECK(bus->hz == 400000u && bus->byte_us == 23u && kw_i2c_msg_timeout_us(bus, 3) == bus->timeout_ms * 1000u + 92u);
    CHECK(works());
    CHECK(kw_i2c_set_speed(BUS, 300000) == KW_OK && kw_regfile_get(&hw.regs, XI2C_CLKDIV) == 13u);      /* 285,714 Hz: not above
         * 285,714 Hz를 넘지 않는다. */
    CHECK(kw_i2c_set_speed(BUS, 0xFFFFFFFFu) == KW_OK && kw_regfile_get(&hw.regs, XI2C_CLKDIV) == 0u && bus->byte_us == 1u);
    CHECK(kw_i2c_set_speed(BUS, KW_I2C_MIN_HZ) == KW_OK && bus->byte_us == 64286u);
    CHECK(kw_i2c_msg_timeout_us(&(const struct kw_i2c_bus){ .timeout_ms = 60000, .byte_us = 64286 }, 65535) == 4273047296u);
    CHECK(kw_i2c_set_speed(BUS, 100000) == KW_OK);
    CHECK(works());
}

/* ---- the lock -----------------------------------------------------------------------------------------------------
 * 잠금 */
static void nesting(void)
{
    world_fresh();
    CHECK(kw_i2c_lock(BUS) == KW_OK && kw_i2c_lock(BUS) == KW_OK);
    CHECK(kw_i2c_write(BUS, ADDR, "\x10", 1) == KW_OK && i2c0_data()->bus.lock.nest == 2u);
    kw_i2c_unlock(BUS);
    kw_i2c_unlock(BUS);
    CHECK(i2c0_data()->bus.lock.owner == NULL);
}

/* ---- a device on the bus ---------------------------------------------------------------------------------------------
 * 버스에 연결된 장치 */
static void child(void)
{
    uint8_t v = 0;

    world_fresh();
    CHECK(kw_dev_is_ready(&kw_dev_pmic) && kw_dev_state(&kw_dev_absent) == KW_DEV_FAILED &&
          kw_dev_error(&kw_dev_absent) == KW_ENODEV);
    CHECK(xpmic_reg_read(&kw_dev_pmic, 0x12, &v) == KW_OK && v == 0xA2 && is("S5A+12+R5B+A2-P"));
    world_fresh();
    CHECK(xpmic_reg_write(&kw_dev_pmic, 0x70, 0x5C) == KW_OK && chip.reg[0x70] == 0x5C && is("S5A+70+5C+P"));
    CHECK(xpmic_reg_read(&kw_dev_absent, 0x12, &v) == KW_ENODEV && xpmic_reg_write(&kw_dev_absent, 0, 0) == KW_ENODEV);
}

/* ---- the target role ----------------------------------------------------------------------------------------------------
 * 타깃 역할 */
#if KW_CFG_I2C_TARGET
static struct recorder rec;

static void rec_new(void)
{
    rec.log[0] = '\0';
    rec.refuse_start = rec.refuse_at = 0;
    rec.reply = 0x30;
}
static int  rec_is(const char *log)
{
    int same = strcmp(rec.log, log) == 0;

    if (!same)
        printf("target: %s, expected %s\n", rec.log, log);
    rec_new();
    return same;
}

static void target_role(void)
{
    struct kw_i2c_target other_one = { .fn = NULL, .addr = OWN };
    uint8_t refs = kw_dev_i2c0.state->refs;

    world_fresh();
    recorder_init(&rec, OWN);
    rec_new();
    CHECK(other_start(OWN, 0) == 0);                        /* nobody is registered: not our address
                                                             * 아무도 등록하지 않아 우리 주소가 아니다. */
    other_stop();
    CHECK(kw_i2c_target_unregister(BUS, &rec.tgt) == KW_ENOENT && kw_i2c_target_unregister(BUS, NULL) == KW_ENOENT);
    CHECK(kw_i2c_target_register(BUS, NULL) == KW_EINVAL && kw_i2c_target_register(BUS, &other_one) == KW_EINVAL);
    other_one.fn = rec.tgt.fn;
    other_one.addr = 0x80;
    CHECK(kw_i2c_target_register(BUS, &other_one) == KW_EINVAL);
    CHECK(kw_i2c_target_register(BUS, &rec.tgt) == KW_OK && kw_dev_i2c0.state->refs == refs + 1u);
    other_one.addr = OWN;
    CHECK(kw_i2c_target_register(BUS, &rec.tgt) == KW_EBUSY && kw_i2c_target_register(BUS, &other_one) == KW_EBUSY &&
          kw_dev_i2c0.state->refs == refs + 1u);

    /* the other controller writes
     * 다른 컨트롤러가 쓴다. */
    CHECK(other_start(OWN, 0) == 1 && other_write(1) == 1 && other_write(2) == 1 && other_write(3) == 1);
    other_stop();
    CHECK(rec.count == 3u && rec_is("Ww01w02w03P"));
    CHECK(other_start(0x43, 0) == 0);                       /* another address / 다른 주소 */
    other_stop();
    CHECK(rec_is(""));
    rec.refuse_at = 2;
    CHECK(other_start(OWN, 0) == 1 && other_write(7) == 1 && other_write(8) == 0);
    other_stop();
    CHECK(rec_is("Ww07w08P"));
    rec.refuse_start = 1;                                   /* the address is refused: no END, and nothing is left behind
                                                             * 주소가 거부되면 END가 없고 아무것도 남지 않는다. */
    CHECK(other_start(OWN, 0) == 0 && works());
    other_stop();
    CHECK(rec_is("W"));
    CHECK(other_start(OWN, 0) == 1 && other_write(9) == 1);
    other_stop();
    CHECK(rec_is("Ww09P"));
    CHECK(other_start(OWN, 0) == 1);                        /* STOP directly behind the address / 주소 바로 뒤에 STOP */
    other_stop();
    CHECK(rec.count == 0u && rec_is("WP"));

    /* it reads: with an ACK the IP fetches the next byte, which may never be sent
     * 읽기다. ACK가 오면 IP가 다음 바이트를 가져오지만 그 바이트를 끝내 보내지 않을 수도 있다. */
    CHECK(other_start(OWN, 1) == 1 && other_read(1) == 0x30 && other_read(1) == 0x31);
    other_stop();
    CHECK(rec.reply == 0x33 && rec.count == 2u && rec_is("RrrP"));
    CHECK(other_start(OWN, 1) == 1 && other_read(1) == 0x30 && other_read(0) == 0x31);
    other_stop();
    CHECK(rec.reply == 0x32 && rec.count == 2u && rec_is("RrP"));

    /* register number, repeated START, read: the end is reported before the next address, and it is no STOP
     * 레지스터 번호, 반복 START, 읽기 순이다. 다음 주소 전에 종료가 보고되며 STOP에 의한 종료는 아니다. */
    CHECK(other_start(OWN, 0) == 1 && other_write(0x10) == 1 && other_start(OWN, 1) == 1 && other_read(0) == 0x30);
    other_stop();
    CHECK(rec_is("Ww10SRP"));

    /* both roles in turn on one controller
     * 한 컨트롤러에서 두 역할을 번갈아 맡는다. */
    CHECK(works());
    CHECK(other_start(OWN, 0) == 1 && other_write(1) == 1);
    CHECK(kw_i2c_write(BUS, ADDR, "\x10", 1) == KW_EBUSY);  /* not while the other one has the bus
                                                             * 다른 쪽이 버스를 잡은 동안에는 안 된다. */
    other_stop();
    CHECK(rec_is("Ww01P"));
    CHECK(works() && rec_is(""));

    /* a controller with a target is not suspended, and nothing is lost by the attempt
     * 타깃이 있는 컨트롤러는 중단되지 않는다. 중단을 시도해도 아무것도 사라지지 않는다. */
    CHECK(kw_pm_suspend() == KW_EBUSY && kw_dev_is_ready(BUS) && simclk_on[BUS_CLOCK] == 1);
    CHECK(other_start(OWN, 0) == 1);
    other_stop();
    CHECK(rec_is("WP") && works());

    CHECK(kw_i2c_target_unregister(BUS, &other_one) == KW_ENOENT && kw_dev_i2c0.state->refs == refs + 1u);
    CHECK(kw_i2c_target_unregister(BUS, &rec.tgt) == KW_OK && kw_dev_i2c0.state->refs == refs);
    CHECK(kw_i2c_target_unregister(BUS, &rec.tgt) == KW_ENOENT && kw_dev_i2c0.state->refs == refs);
    CHECK(other_start(OWN, 0) == 0);
    other_stop();
    CHECK(rec_is(""));

    /* unregistered in the middle of an exchange: the rest is refused and nobody is called
     * 교환 중에 등록을 해제하면 나머지는 거부되고 아무도 호출하지 않는다. */
    CHECK(kw_i2c_target_register(BUS, &rec.tgt) == KW_OK);
    CHECK(other_start(OWN, 0) == 1 && other_write(1) == 1);
    CHECK(kw_i2c_target_unregister(BUS, &rec.tgt) == KW_OK && rec_is("Ww01"));
    CHECK(other_write(2) == 0);
    other_stop();
    CHECK(rec_is("") && works());

#if KW_CFG_MODULES
    {
        uintptr_t fn = (uintptr_t)rec.tgt.fn, arg = (uintptr_t)rec.tgt.arg, obj = (uintptr_t)&other_one;

        other_one.arg = &rec;                               /* object, function and argument lie in three places
                                                             * 객체, 함수, 인수가 서로 다른 세 곳에 있다. */
        CHECK(kw_i2c_target_purge(0, UINTPTR_MAX) == 0);
        CHECK(kw_i2c_target_register(BUS, &other_one) == KW_OK);
        CHECK(kw_i2c_target_purge(fn + 1u, fn + 64u) == 0 && kw_i2c_target_purge(arg - 64u, arg) == 0);
        CHECK(kw_dev_cb_purge(obj - 1u, obj) == 0 && kw_dev_i2c0.state->refs == refs + 1u);
        CHECK(other_start(OWN, 0) == 1);
        other_stop();
        CHECK(rec_is("WP"));
        CHECK(kw_i2c_target_purge(fn, fn + 1u) == 1 && kw_dev_i2c0.state->refs == refs);        /* the code / 코드 */
        CHECK(kw_i2c_target_register(BUS, &other_one) == KW_OK);
        CHECK(kw_dev_cb_purge(arg, arg + 1u) == 1 && kw_dev_i2c0.state->refs == refs);          /* or the data / 또는 데이터 */
        CHECK(kw_i2c_target_register(BUS, &other_one) == KW_OK);
        CHECK(kw_dev_cb_purge(obj, obj + 1u) == 1 && kw_dev_i2c0.state->refs == refs);          /* or the target itself
             * 또는 타깃 자체 */
        CHECK(kw_i2c_target_purge(fn, fn + 1u) == 0 && kw_i2c_target_unregister(BUS, &other_one) == KW_ENOENT);
        CHECK(other_start(OWN, 0) == 0);
        other_stop();
        CHECK(rec_is(""));
    }
#endif
}
#else
static void target_role(void)
{
    CHECK(other_start(OWN, 0) == 0);                        /* nobody can register: not our address
                                                             * 아무도 등록할 수 없어 우리 주소가 아니다. */
    other_stop();
}
#endif

/* ---- suspend and resume --------------------------------------------------------------------------------------------------
 * 중단과 재개 */
static void power(void)
{
    uint64_t before;

    CHECK(kw_i2c_set_speed(BUS, 400000) == KW_OK && simclk_on[BUS_CLOCK] == 1);
    CHECK(kw_pm_suspend() == KW_OK && simclk_on[BUS_CLOCK] == 0);
    before = kw_sim_access_count();
    CHECK(kw_i2c_write(BUS, ADDR, "\x10", 1) == KW_ENODEV && kw_i2c_set_speed(BUS, 100000) == KW_ENODEV);
    CHECK(kw_i2c_set_timeout(BUS, 5) == KW_ENODEV && kw_i2c_recover(BUS) == KW_ENODEV && kw_i2c_lock(BUS) == KW_ENODEV);
#if KW_CFG_I2C_TARGET
    CHECK(kw_i2c_target_register(BUS, &rec.tgt) == KW_ENODEV);
#endif
    CHECK(kw_sim_access_count() == before);
    kw_regfile_set(&hw.regs, XI2C_CLKDIV, 0);               /* the registers lose their contents / 레지스터 내용이 사라진다. */
    CHECK(kw_pm_resume() == 0 && simclk_on[BUS_CLOCK] == 1 && kw_dev_is_ready(BUS));
    CHECK(kw_regfile_get(&hw.regs, XI2C_CLKDIV) == 9u);     /* the speed in force, not that of the devicetree
                                                             * devicetree 값 대신 현재 적용된 속도 */
    CHECK(works());
    CHECK(kw_i2c_set_speed(BUS, 100000) == KW_OK);

    /* a STOP that was owed is forgotten: the controller starts anew
     * 컨트롤러가 새로 시작하므로 아직 보내지 못한 STOP은 잊는다. */
    world_fresh();
    CHECK(kw_i2c_set_timeout(BUS, 1) == KW_OK);
    xi2c_model_hold_at(&hw, 0, ~0u);
    CHECK(kw_i2c_write(BUS, ADDR, "\x10", 1) == KW_ETIMEOUT && i2c0_data()->need_stop == 1u);
    CHECK(kw_i2c_set_timeout(BUS, KW_CFG_I2C_TIMEOUT_MS) == KW_OK);
    CHECK(kw_pm_suspend() == KW_OK);
    world_fresh();
    CHECK(kw_pm_resume() == 0 && works() && clockless == 0u);
}

/* ---- the driver of i2c1 comes and goes -------------------------------------------------------------------------------------
 * i2c1 드라이버의 로드와 해제 */
#if KW_CFG_DRIVER_MODULES
static void loadable(void)
{
    static uint8_t b[9];
    static const struct kw_i2c_ops half = { .set_speed = NULL };
    struct kw_driver bad = i2cbasic_drv;
    struct kw_i2c_msg m[3] = { { b, 1, 0, 0 }, { b, 1, 0, 0 }, { b, 1, 0, 0 } };

    CHECK(kw_i2c_write(BASIC, 1, b, 1) == KW_ENODEV && kw_i2c_lock(BASIC) == KW_ENODEV);
    bad.api = &half;
    CHECK(kw_i2c_driver_register(&bad, KW_DT_COMPAT_I2CBASIC) == KW_EINVAL);
    CHECK(kw_i2c_driver_register(&i2cbasic_drv, KW_DT_COMPAT_I2CBASIC) == KW_OK);
    i2cbasic_xfers = 0;
    CHECK(kw_i2c_write(BASIC, 1, b, 8) == KW_OK && kw_i2c_transfer(BASIC, 1, m, 2) == KW_OK && i2cbasic_xfers == 2u);
    CHECK(kw_i2c_write(BASIC, 1, b, 0) == KW_ENOTSUP && kw_i2c_write(BASIC, 1, b, 9) == KW_ENOTSUP);
    CHECK(kw_i2c_transfer(BASIC, 1, m, 3) == KW_ENOTSUP && i2cbasic_xfers == 2u);
    CHECK(kw_i2c_recover(BASIC) == KW_ENOTSUP);
#if KW_CFG_I2C_TARGET
    CHECK(kw_i2c_target_register(BASIC, &rec.tgt) == KW_ENOTSUP);
#endif
    CHECK(kw_i2c_set_speed(BASIC, 999) == KW_EINVAL && ((struct kw_i2c_bus *)kw_dev_i2c1.data)->hz == 100000u);
    CHECK(kw_dev_i2c1.state->refs == 0u && ((struct kw_i2c_bus *)kw_dev_i2c1.data)->lock.owner == NULL);
    CHECK(kw_driver_unregister(&i2cbasic_drv) == KW_OK && kw_i2c_write(BASIC, 1, b, 1) == KW_ENODEV);
#ifdef I2C_ON_KERNEL                    /* the stand-in cannot tell a mutex that exists from zeroed memory
                                         * 대역은 이미 있는 mutex와 0으로 채운 메모리를 구별할 수 없다. */
    /* A thread that has asked for the lock before the driver went still has it when the next one is probed.
     * 드라이버가 내려가기 전에 잠금을 요청한 스레드는 다음 드라이버를 probe할 때도 계속 잠금을 보유한다. */
    CHECK(kw_i2c_bus_lock(BASIC) == KW_OK);
    CHECK(kw_i2c_driver_register(&i2cbasic_drv, KW_DT_COMPAT_I2CBASIC) == KW_OK);
    CHECK(((struct kw_i2c_bus *)kw_dev_i2c1.data)->lock.nest == 1u);
    kw_i2c_bus_unlock(BASIC);
#else
    CHECK(kw_i2c_driver_register(&i2cbasic_drv, KW_DT_COMPAT_I2CBASIC) == KW_OK);
#endif
    CHECK(kw_i2c_write(BASIC, 1, b, 1) == KW_OK);
    CHECK(kw_driver_unregister(&i2cbasic_drv) == KW_OK);
}
#else
static void loadable(void) { }
#endif

void i2c_cases(void)
{
    CHECK(works());
    transfers();
    arguments();
    refusals();
    arbitration();
    held_lines();
    speed();
    nesting();
    child();
    target_role();
    power();
    loadable();
    CHECK(works() && clockless == 0u);
}

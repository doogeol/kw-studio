/* Class spmi with the model controller and four slaves: the cases that do not depend on what makes time pass. They run on
 * the kernel stand-in and on the real kernel with one and with several cores.
 * 모델 컨트롤러와 슬레이브 네 개로 spmi 클래스를 시험한다. 시간 경과 방식과 무관한 케이스를 커널 대역과 단일 및 다중 코어의
 * 실제 커널에서 실행한다. */
#include "spmi_world.h"

static int did(const char *text)
{
    const char *now = world_trace();
    int same = strcmp(now, text) == 0;

    if (!same)
        printf("bus: %s, expected %s\n", now, text);
    return same;
}

static uint8_t pattern(uint32_t addr) { return (uint8_t)(addr * 7u + (addr >> 8) + 1u); }

/* ---- the command byte ------------------------------------------------------------------------------------
 * 명령 바이트 */
static void encoder(void)
{
    static const struct { uint8_t op, max, reads; } form[4] = {
        { KW_SPMI_CMD_EXT_WRITE, 16, 0 }, { KW_SPMI_CMD_EXT_READ, 16, 1 },
        { KW_SPMI_CMD_EXT_WRITEL, 8, 0 }, { KW_SPMI_CMD_EXT_READL, 8, 1 },
    };
    uint32_t i, n, bad = 0;

    CHECK(kw_spmi_wire_cmd(KW_SPMI_CMD_EXT_WRITE, 0xB5, 2, 0) == 0x01 && kw_spmi_wire_cmd(KW_SPMI_CMD_EXT_READ, 0x0E, 4, 0) == 0x23);
    CHECK(kw_spmi_wire_cmd(KW_SPMI_CMD_EXT_READL, 0x4744, 7, 0) == 0x3E && kw_spmi_wire_cmd(KW_SPMI_CMD_ZERO_WRITE, 0, 1, 0x25) == 0xA5);
    /* every length, address and value: the byte is that of its form, and the bus counts as many frames as were asked for
     * 모든 길이, 주소, 값에서 바이트가 해당 형식에 맞고 버스가 요청한 만큼의 프레임을 세는지 확인한다. */
    for (i = 0; i < 4u; i++)
        for (n = 1; n <= form[i].max; n++)
            bad += kw_spmi_wire_cmd(form[i].op, 0xFFFF, n, 0xFF) != form[i].op + n - 1u ||
                   spmi_bus_model_frames(kw_spmi_wire_cmd(form[i].op, 0, n, 0)) != 1u + (i < 2u ? 1u : 2u) + n;
    for (n = 0; n < 32u; n++)
        bad += kw_spmi_wire_cmd(KW_SPMI_CMD_WRITE, (uint16_t)n, 1, 0xFF) != 0x40u + n ||
               kw_spmi_wire_cmd(KW_SPMI_CMD_READ, (uint16_t)n, 1, 0xFF) != 0x60u + n;
    for (n = 0; n < 128u; n++)
        bad += kw_spmi_wire_cmd(KW_SPMI_CMD_ZERO_WRITE, 0, 1, (uint8_t)n) != 0x80u + n;
    for (n = KW_SPMI_CMD_RESET; n <= KW_SPMI_CMD_WAKEUP; n++)
        bad += kw_spmi_wire_cmd((uint8_t)n, 0, 1, 0) != n;
    CHECK(bad == 0u);
}

/* ---- ranges -------------------------------------------------------------------------------------------------
 * 범위 */
static void ranges(void)
{
    static const uint16_t at[5] = { 0x00, 0xF8, 0xFF, 0x100, 0xFFE8 };
    static const uint8_t length[5] = { 1, 8, 9, 16, 17 };
    static uint32_t store[8];
    uint8_t out[17], *in = (uint8_t *)store + 1;
    uint32_t a, l, i, bad;

    for (a = 0; a < 5u; a++)
        for (l = 0; l < 5u; l++) {
            for (i = 0; i < 17u; i++)
                out[i] = (uint8_t)(pattern(at[a] + i) ^ (l * 16u));
            memset(store, 0xEE, sizeof store);
            CHECK(kw_spmi_write(BUS, 3, at[a], out, length[l]) == KW_OK && kw_spmi_read(BUS, 3, at[a], in, length[l]) == KW_OK);
            for (bad = 0, i = 0; i < length[l]; i++)
                bad += in[i] != out[i] || spmi_slave_reg(s3, (uint16_t)(at[a] + i)) != out[i];
            CHECK(bad == 0u && in[length[l]] == 0xEE && ((uint8_t *)store)[0] == 0xEE);
        }
    (void)world_trace();
    CHECK(kw_spmi_write(BUS, 3, 0xF8, out, 17) == KW_OK && did("07/3@F8 37/3@100 30/3@108"));
    CHECK(kw_spmi_read(BUS, 3, 0x00, in, 17) == KW_OK && did("2F/3@0 20/3@10"));
    CHECK(kw_spmi_read(BUS, 3, 0xFFF8, in, 8) == KW_OK && did("3F/3@FFF8"));    /* the last registers there are
         * 존재하는 마지막 레지스터들 */
}

static void refusals(void)
{
    uint8_t b[17] = { 0 };
    uint64_t before = kw_sim_access_count();

    (void)world_trace();
    CHECK(kw_spmi_read(BUS, 0x10, 0, b, 1) == KW_EINVAL && kw_spmi_write(BUS, 0x20, 0, b, 1) == KW_EINVAL);
    CHECK(kw_spmi_read(BUS, 3, 0, b, 0) == KW_EINVAL && kw_spmi_write(BUS, 3, 0, b, 0) == KW_EINVAL);
    CHECK(kw_spmi_read(BUS, 3, 0xFFFF, b, 2) == KW_EINVAL && kw_spmi_write(BUS, 3, 1, b, 65536) == KW_EINVAL);
    CHECK(kw_spmi_write(BUS, 3, 1, b, 0xFFFFFFFFu) == KW_EINVAL && kw_spmi_read(BUS, 3, 0, NULL, 1) == KW_EINVAL);
    CHECK(kw_spmi_read(BUS, KW_SPMI_SID_GROUP | 9, 0, b, 1) == KW_EINVAL && kw_spmi_update(BUS, KW_SPMI_SID_GROUP | 9, 0, 1, 1) == KW_EINVAL);
    CHECK(kw_spmi_reg_read(BUS, KW_SPMI_SID_GROUP | 9, 0, b) == KW_EINVAL && kw_spmi_ext_read(BUS, KW_SPMI_SID_GROUP | 9, 0, b, 1) == KW_EINVAL &&
          kw_spmi_extl_read(BUS, KW_SPMI_SID_GROUP | 9, 0, b, 1) == KW_EINVAL);
    CHECK(kw_spmi_reg_read(BUS, 3, 0x20, b) == KW_EINVAL && kw_spmi_reg_write(BUS, 3, 0x20, 0) == KW_EINVAL);
    CHECK(kw_spmi_reg0_write(BUS, 3, 0x80) == KW_EINVAL && kw_spmi_reg0_write(BUS, 0x13, 0) == KW_EINVAL);
    CHECK(kw_spmi_ext_read(BUS, 3, 0, b, 17) == KW_EINVAL && kw_spmi_ext_write(BUS, 3, 0xF8, b, 9) == KW_EINVAL &&
          kw_spmi_ext_write(BUS, 3, 0, b, 0) == KW_EINVAL);
    CHECK(kw_spmi_extl_read(BUS, 3, 0, b, 9) == KW_EINVAL && kw_spmi_extl_write(BUS, 3, 0xFFF9, b, 8) == KW_EINVAL);
    CHECK(kw_spmi_command(BUS, 3, 0x14) == KW_EINVAL && kw_spmi_command(BUS, 3, KW_SPMI_CMD_EXT_WRITE) == KW_EINVAL &&
          kw_spmi_command(BUS, 0x23, KW_SPMI_CMD_RESET) == KW_EINVAL);
    CHECK(did("") && kw_sim_access_count() == before);
}

static void exact(void)
{
    uint8_t b[16];
    uint32_t i;

    for (i = 0; i < 16u; i++)
        b[i] = (uint8_t)(0xC0u + i);
    (void)world_trace();
    CHECK(kw_spmi_reg_write(BUS, 3, 0x1F, 0x81) == KW_OK && kw_spmi_reg_read(BUS, 3, 0x1F, b) == KW_OK && b[0] == 0x81);
    CHECK(did("5F/3 7F/3"));
    CHECK(kw_spmi_reg0_write(BUS, 3, 0x7F) == KW_OK && spmi_slave_reg(s3, 0) == 0x7F && did("FF/3"));
    CHECK(kw_spmi_ext_write(BUS, 3, 0xF0, b, 16) == KW_OK && kw_spmi_ext_read(BUS, 3, 0xFF, b, 1) == KW_OK && b[0] == 0xCF);
    CHECK(did("0F/3@F0 20/3@FF"));
    CHECK(kw_spmi_extl_write(BUS, 3, 0x0010, b, 8) == KW_OK && kw_spmi_extl_read(BUS, 3, 0xFFF8, b, 8) == KW_OK);
    CHECK(did("37/3@10 3F/3@FFF8"));
}

/* ---- what the bus answers --------------------------------------------------------------------------------------
 * 버스 응답 */
static void answers(void)
{
    uint8_t b[4] = { 0x11, 0x22, 0x33, 0x44 }, three[17], v = 0x99;
    uint32_t frame;

    memset(three, 0x3C, sizeof three);

    CHECK(kw_spmi_read(BUS, 12, 0, &v, 1) == KW_EIO && v == 0x99);              /* nobody has the number 12
         * 번호 12를 가진 장치가 없다. */
    CHECK(kw_spmi_write(BUS, 12, 0, b, 1) == KW_EIO && kw_spmi_command(BUS, 12, KW_SPMI_CMD_RESET) == KW_EIO);
    CHECK(kw_spmi_write(BUS, 12 | KW_SPMI_SID_NOACK, 0, b, 1) == KW_OK);
    CHECK(kw_spmi_write(BUS, 5, 0x40, b, 1) == KW_EIO && spmi_slave_reg(s5, 0x40) == 0x11);     /* it never acknowledges
         * ACK를 전혀 보내지 않는다. */
    CHECK(kw_spmi_write(BUS, 5 | KW_SPMI_SID_NOACK, 0x41, b + 1, 1) == KW_OK);
    CHECK(kw_spmi_read(BUS, 5 | KW_SPMI_SID_NOACK, 0x41, &v, 1) == KW_OK && v == 0x22);
    CHECK(kw_spmi_read(BUS, 12 | KW_SPMI_SID_NOACK, 0x41, &v, 1) == KW_EIO);    /* a read shows that nobody is there
         * 읽어 보면 아무도 없다는 것을 알 수 있다. */

    /* wrong parity in each frame of a sequence: command, address, four bytes
     * 시퀀스의 각 프레임에서 패리티가 틀린 경우다. 명령, 주소, 4바이트를 시험한다. */
    for (frame = 1; frame <= 6u; frame++) {
        spmi_slave_define(s3, 0x60, 0xA5, 0);
        wires.parity_at = frame;
        CHECK(kw_spmi_write(BUS, 3, 0x60, b, 4) == KW_EIO && spmi_slave_reg(s3, 0x60) == 0xA5);
        wires.parity_at = frame;
        memset(b, 0x77, 4);
        CHECK(kw_spmi_read(BUS, 3, 0x60, b, 4) == KW_EIO && b[0] == 0x77 && b[3] == 0x77);
        b[0] = 0x11; b[1] = 0x22; b[2] = 0x33; b[3] = 0x44;
    }
    CHECK(kw_spmi_write(BUS, 3, 0x60, b, 4) == KW_OK && kw_spmi_read(BUS, 3, 0x63, &v, 1) == KW_OK && v == 0x44);

    /* the second of three commands fails: the first has landed, the third is not sent
     * 명령 세 개 중 두 번째가 실패한다. 첫 번째는 전달되었고 세 번째는 보내지 않는다. */
    (void)world_trace();
    wires.parity_after = 1;
    wires.parity_at = 2;
    CHECK(kw_spmi_write(BUS, 3, 0xF8, three, 17) == KW_EIO && did("07/3@F8 37/3@100"));
    CHECK(spmi_slave_reg(s3, 0xFF) == 0x3C && spmi_slave_reg(s3, 0x100) != 0x3C);

    /* groups: the bit has the opposite sense
     * 그룹에서는 해당 비트의 의미가 반대다. */
    CHECK(kw_spmi_write(BUS, KW_SPMI_SID_GROUP | 9, 0x70, b, 2) == KW_OK && did("01/9g@70"));
    CHECK(spmi_slave_reg(s3, 0x71) == 0x22 && spmi_slave_reg(s7, 0x71) == 0x22);
    s7->rejects = 1;
    CHECK(kw_spmi_write(BUS, KW_SPMI_SID_GROUP | 9, 0x70, b + 2, 1) == KW_EIO && spmi_slave_reg(s3, 0x70) == 0x33);
    CHECK(kw_spmi_write(BUS, 7, 0x70, b, 1) == KW_EIO);
    s7->rejects = 0;
    CHECK(kw_spmi_write(BUS, KW_SPMI_SID_GROUP | 2, 0x70, b, 1) == KW_OK);      /* nobody belongs to it: not to be seen
         * 누구도 속하지 않지만 이를 알 수 없다. */
}

static void commands(void)
{
    uint8_t v = 0x7E;

    spmi_slave_define(s3, 0x80, 0x12, 0);
    CHECK(kw_spmi_write(BUS, 3, 0x80, &v, 1) == KW_OK);
    (void)world_trace();
    CHECK(kw_spmi_command(BUS, 3, KW_SPMI_CMD_SLEEP) == KW_OK && s3->power == SPMI_SLEEP);
    CHECK(kw_spmi_read(BUS, 3, 0x80, &v, 1) == KW_OK && v == 0x7E);
    CHECK(kw_spmi_command(BUS, 3, KW_SPMI_CMD_SHUTDOWN) == KW_OK && s3->power == SPMI_SHUTDOWN);
    CHECK(kw_spmi_read(BUS, 3, 0x80, &v, 1) == KW_EIO);
    CHECK(kw_spmi_command(BUS, 3, KW_SPMI_CMD_WAKEUP) == KW_OK && s3->power == SPMI_ACTIVE);
    CHECK(kw_spmi_command(BUS, 3, KW_SPMI_CMD_RESET) == KW_OK && spmi_slave_reg(s3, 0x80) == 0x12);
    CHECK(did("11/3 20/3@80 12/3 20/3@80 13/3 10/3"));
    CHECK(kw_spmi_command(BUS, KW_SPMI_SID_GROUP | 9, KW_SPMI_CMD_SLEEP) == KW_OK && s3->power == SPMI_SLEEP && s7->power == SPMI_SLEEP);
    CHECK(kw_spmi_command(BUS, KW_SPMI_SID_GROUP | 9, KW_SPMI_CMD_WAKEUP) == KW_OK && s7->power == SPMI_ACTIVE);
}

static void update(void)
{
    spmi_slave_define(s3, 0x90, 0xF0, 0);
    (void)world_trace();
    CHECK(kw_spmi_update(BUS, 3, 0x90, 0x3C, 0x0C) == KW_OK && spmi_slave_reg(s3, 0x90) == 0xCC && did("20/3@90 00/3@90"));
    CHECK(kw_spmi_update(BUS, 3, 0x90, 0x0C, 0xFF) == KW_OK && spmi_slave_reg(s3, 0x90) == 0xCC && did("20/3@90"));
    CHECK(kw_spmi_update(BUS, 3, 0x1234, 0xFF, 0x01) == KW_OK && spmi_slave_reg(s3, 0x1234) == 1 && did("38/3@1234 30/3@1234"));
    CHECK(kw_spmi_update(BUS, 12, 0x90, 0xFF, 0x01) == KW_EIO && did("20/12@90"));      /* no write behind a failed read
         * 읽기 실패 뒤에는 쓰지 않는다. */
    CHECK(spmi0_data()->bus.lock.nest == 0u);
}

/* The controller never finishes: the sequence is ended, and the next one runs.
 * 컨트롤러가 끝내지 않으면 시퀀스를 종료하고 다음 시퀀스를 실행한다. */
static void stuck(void)
{
    uint8_t v = 0;
    uint64_t t0 = kw_sim_time_us();
    uint32_t aborts = hw.aborts;

    (void)world_trace();
    hw.stall = 1;
    CHECK(kw_spmi_read(BUS, 3, 0x90, &v, 1) == KW_ETIMEOUT && kw_sim_time_us() - t0 >= 20000u && hw.aborts == aborts + 1u);
    CHECK(kw_spmi_write(BUS, 3, 0, &v, 20) == KW_ETIMEOUT && hw.aborts == aborts + 2u);         /* one command, no second
         * 명령은 하나뿐이며 두 번째는 없다. */
    hw.stall = 0;
    CHECK(kw_spmi_read(BUS, 3, 0x90, &v, 1) == KW_OK && v == 0xCC && did("20/3@90"));
}

static void power(void)
{
    uint8_t v = 0;
    uint64_t before;

    CHECK(simclk_on[1] == 1 && kw_pm_suspend() == KW_OK && simclk_on[1] == 0);
    before = kw_sim_access_count();
    CHECK(kw_spmi_read(BUS, 3, 0, &v, 1) == KW_ENODEV && kw_spmi_write(BUS, 3, 0, &v, 1) == KW_ENODEV);
    CHECK(kw_spmi_update(BUS, 3, 0, 1, 1) == KW_ENODEV && kw_spmi_command(BUS, 3, KW_SPMI_CMD_RESET) == KW_ENODEV &&
          kw_spmi_reg_read(BUS, 3, 0, &v) == KW_ENODEV);
    CHECK(kw_sim_access_count() == before && did(""));              /* nor is any slave told to sleep
         * 어떤 슬레이브에도 절전 명령을 보내지 않는다. */
    CHECK(kw_pm_resume() == 0 && simclk_on[1] == 1);
    CHECK(kw_spmi_read(BUS, 3, 0x90, &v, 1) == KW_OK && v == 0xCC && clockless == 0u);
}

void spmi_cases(void)
{
    encoder();
    refusals();
    ranges();
    exact();
    answers();
    commands();
    update();
    stuck();
    power();
}

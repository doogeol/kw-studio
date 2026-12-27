/* Self test of the eMMC device model against the standard: transitions, status bits, EXT_CSD, data, faults, and the rules
 * whose violation it reports. The host here is a few lines, so nothing of the firmware takes part.
 * eMMC 장치 모델이 표준을 따르는지 자체 테스트한다. 상태 전이와 상태 비트, EXT_CSD, 데이터, 결함, 위반을 보고하는 규칙을
 * 확인한다. 여기서는 호스트를 몇 줄로 구현하므로 펌웨어는 전혀 관여하지 않는다. */
#include <stdio.h>
#include <string.h>
#include "emmc_card_model.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define RCA     0x00010000u
#define OCR_ARG 0x40FF8080u
#define POOL    64u

static struct emmc_card c;
static uint8_t pool[POOL * EMMC_CHUNK_BYTES], in[512], out[512], junk[512];
static uint64_t now;
static uint32_t rsp[4];
static int crc_ok;

static int cmd(uint8_t index, uint32_t arg) { return emmc_card_cmd(&c, index, arg, rsp, &crc_ok, now); }
static int rd(void) { return emmc_card_read_block(&c, out, now); }
static int wr(void) { return emmc_card_write_block(&c, in, now); }
static int low(void) { return emmc_card_dat0_low(&c, now); }
static uint32_t state(void) { return rsp[0] >> 9 & 15u; }       /* of the last R1: before that command
                                                                 * 마지막 R1에 담긴 해당 명령 전의 상태 */

/* New bus conditions, with the time that a host has to leave before them and behind them.
 * 버스 조건을 변경하며 전후에 호스트가 지켜야 할 대기 시간을 둔다. */
static void bus(uint32_t hz, uint8_t width, uint8_t hs)
{
    now += 1000;
    (void)low();
    emmc_card_bus(&c, hz, width, hs);
    now += 1000;
}

/* Lets the busy phase end.
 * 사용 중인 구간이 끝날 때까지 시간을 진행한다. */
static void settle(void)
{
    int n;

    for (n = 0; n < 100 && low(); n++)
        now += 100;
}
/* R1 of a CMD13: state after everything so far.
 * CMD13의 R1은 지금까지의 모든 처리가 끝난 상태다. */
static uint32_t status(void) { return cmd(13, RCA) == EMMC_RSP_48 ? rsp[0] : 0xFFFFFFFFu; }
/* CMD6 with its busy phase and the check.
 * CMD6 실행과 사용 중 구간, 결과 확인 */
static uint32_t sw(uint32_t arg)
{
    cmd(6, arg);
    settle();
    return status();
}
/* From any state to stand-by, one line, 400 kHz.
 * 어떤 상태에서든 라인 하나와 400 kHz를 사용해 대기 상태로 전환한다. */
static void identify(void)
{
    bus(400000, 1, 0);
    cmd(0, 0);
    cmd(1, OCR_ARG);
    cmd(2, 0);
    cmd(3, RCA);
    bus(20000000, 1, 0);
}
static void select_card(void) { identify(); cmd(7, RCA); }
/* Violations since the last question.
 * 마지막 조회 이후의 위반 횟수 */
static uint32_t seen;
static uint32_t broken(void)
{
    uint32_t n = emmc_card_violations(&c), d = n - seen;

    seen = n;
    return d;
}
static void fixture(char part)
{
    seen = 0;
    emmc_card_fixture(&c, part, pool, POOL);
    now = 1000;
}
static void ready(char part) { fixture(part); select_card(); }
#define CLEAN() CHECK(broken() == 0u)
#define BROKEN(n) CHECK(broken() == (n))
static void pattern(uint8_t seed)
{
    uint32_t i;

    for (i = 0; i < 512u; i++)
        in[i] = (uint8_t)(seed + i * 7u);
}
static int holds(uint32_t area, uint32_t block, uint8_t seed)
{
    uint8_t want[512];

    memcpy(want, in, 512);
    pattern(seed);
    emmc_card_peek(&c, area, block, junk);
    checks++;
    seed = memcmp(junk, in, 512) == 0;
    memcpy(in, want, 512);
    return seed;
}

static void test_identification(void)
{
    fixture('A');
    CHECK(cmd(0, 0) == EMMC_RSP_NONE);
    BROKEN(1u);                                         /* no clock / 클록 없음 */
    bus(400000, 1, 0);
    CHECK(cmd(0, 0) == EMMC_RSP_NONE);
    CHECK(cmd(1, 0) == EMMC_RSP_48 && rsp[0] == 0x40FF8080u);           /* a question changes nothing
         * 조회로는 아무것도 바뀌지 않는다. */
    c.fault.cmd1_busy_polls = 2;
    CHECK(cmd(1, OCR_ARG) == EMMC_RSP_48 && rsp[0] == 0x40FF8080u && crc_ok == 0);
    CHECK(cmd(1, OCR_ARG) == EMMC_RSP_48 && rsp[0] == 0x40FF8080u);
    CHECK(cmd(1, OCR_ARG) == EMMC_RSP_48 && rsp[0] == 0xC0FF8080u);
    CHECK(cmd(1, OCR_ARG) == EMMC_RSP_NONE);            /* ready: illegal now / 준비 상태가 돼 이제는 허용되지 않는다. */
    CHECK(cmd(2, 0) == EMMC_RSP_136 && crc_ok && rsp[3] == 0x11014B4Bu && memcmp(rsp, emmc_card_cid(&c), 16) == 0);
    CHECK(cmd(2, 0) == EMMC_RSP_NONE && cmd(9, RCA) == EMMC_RSP_NONE && cmd(13, RCA) == EMMC_RSP_NONE);
    CHECK(cmd(3, RCA) == EMMC_RSP_48 && state() == EMMC_IDENT);
    CHECK((rsp[0] & 0x00400000u) != 0u);                /* the illegal ones are told once
                                                         * 허용되지 않는 명령은 한 번만 알린다. */
    CHECK(status() == (EMMC_STBY << 9 | 0x100u));
    CHECK(cmd(1, OCR_ARG) == EMMC_RSP_NONE && cmd(3, RCA) == EMMC_RSP_NONE);        /* not after the address
         * 주소 뒤에는 해당하지 않는다. */
    CHECK(cmd(9, RCA) == EMMC_RSP_136 && (rsp[3] >> 26 & 15u) == 4u && (rsp[3] & 0xFFu) == 0x32u);
    CHECK(cmd(9, 0x00020000u) == EMMC_RSP_NONE && cmd(10, RCA) == EMMC_RSP_136 && rsp[3] == 0x11014B4Bu);
    CHECK(cmd(17, 0) == EMMC_RSP_NONE && cmd(6, 0x03B90100u) == EMMC_RSP_NONE);
    CHECK(cmd(7, RCA) == EMMC_RSP_48 && state() == EMMC_STBY && (rsp[0] & 0x00400000u));
    CHECK(status() == (EMMC_TRAN << 9 | 0x100u));
    CHECK(cmd(9, RCA) == EMMC_RSP_NONE && cmd(7, RCA) == EMMC_RSP_NONE && cmd(12, 0) == EMMC_RSP_NONE);
    CHECK(status() == (EMMC_TRAN << 9 | 0x100u | 0x00400000u) && status() == (EMMC_TRAN << 9 | 0x100u));
    CHECK(cmd(16, 512) == EMMC_RSP_48 && rsp[0] == 0x900u && cmd(16, 1024) == EMMC_RSP_48 && (rsp[0] & 0x20000000u));
    CHECK(cmd(7, 0) == EMMC_RSP_NONE && (status() & 0x1E00u) == EMMC_STBY << 9);    /* deselected / 선택 해제됨 */
    CHECK(cmd(55, 0) == EMMC_RSP_NONE);                 /* no SD card / SD 카드가 아니다. */
    CLEAN();

    /* An argument without sector addresses switches a large device off until its power goes.
     * 대용량 장치에 섹터 주소를 쓰지 않는 인자를 보내면 전원이 끊길 때까지 비활성화된다. */
    fixture('A');
    bus(400000, 1, 0);
    CHECK(cmd(1, 0x00FF8080u) == EMMC_RSP_NONE && cmd(0, 0) == EMMC_RSP_NONE && cmd(1, OCR_ARG) == EMMC_RSP_NONE);
    emmc_card_power_cycle(&c, now);
    CHECK(cmd(1, OCR_ARG) == EMMC_RSP_48 && rsp[0] >> 31);
    CLEAN();
    fixture('B');
    bus(400000, 1, 0);
    CHECK(cmd(1, 0x00FF8080u) == EMMC_RSP_48 && rsp[0] == 0x80FF8080u);
    CLEAN();

    /* No device, a supply that rises, a device that is never ready.
     * 장치가 없거나 전압이 올라가는 중이거나 장치가 끝내 준비되지 않는 경우 */
    fixture('A');
    c.fault.absent = 1;
    select_card();
    CHECK(cmd(13, RCA) == EMMC_RSP_NONE && !low());
    fixture('A');
    c.fault.silent_us = 30000;
    bus(400000, 1, 0);
    CHECK(cmd(1, OCR_ARG) == EMMC_RSP_NONE);
    now += 28999;                                       /* bus() has taken 1000 / bus()에서 이미 1000이 지났다. */
    CHECK(cmd(1, OCR_ARG) == EMMC_RSP_NONE);
    now += 1;
    CHECK(cmd(1, OCR_ARG) == EMMC_RSP_48);
    fixture('A');
    c.fault.cmd1_busy_polls = 0xFFFFFFFFu;
    bus(400000, 1, 0);
    CHECK(cmd(1, OCR_ARG) == EMMC_RSP_48 && cmd(1, OCR_ARG) == EMMC_RSP_48 && !(rsp[0] >> 31));
    CHECK(c.fault.cmd1_busy_polls == 0xFFFFFFFFu);
    CLEAN();
}

static void test_status(void)
{
    ready('A');
    c.fault.silent_cmd = 1;
    CHECK(status() == 0x900u && status() == 0xFFFFFFFFu);       /* the second one is lost / 두 번째 항목은 사라진다. */
    CHECK(status() == (0x900u | 0x00800000u) && status() == 0x900u);
    c.fault.rsp_crc_cmd = 0;
    CHECK(cmd(23, 4) == EMMC_RSP_48 && !crc_ok);
    CHECK(status() == 0x900u && crc_ok);                /* no violation: the host does not know that the count was taken
                                                         * 호스트는 개수가 수락된 것을 알지 못하므로 위반이 아니다. */
    c.fault.rsp_crc_cmd = 0;
    CHECK(cmd(6, 0x03B70100u) == EMMC_RSP_48 && !crc_ok && rsp[0] == 0x900u);       /* the state before it / 그 직전의 상태 */
    CHECK(low() && status() == EMMC_PRG << 9);          /* it was executed all the same; not ready
                                                         * 그래도 명령은 실행됐다. 아직 준비되지 않았다. */
    settle();
    CHECK(status() == 0x900u && emmc_card_ext_csd(&c)[183] == 1u);
    CHECK(c.fault.rsp_crc_cmd == -1 && c.fault.silent_cmd == -1);
    CLEAN();
}

static void test_ext_csd(void)
{
    uint8_t *e;

    ready('A');
    e = emmc_card_ext_csd(&c);
    CHECK(cmd(8, 0) == EMMC_RSP_48 && state() == EMMC_TRAN && (status() & 0x1E00u) == EMMC_DATA << 9);
    CHECK(rd() == 1 && rd() == 0 && status() == 0x900u);
    CHECK((out[212] | out[213] << 8 | out[214] << 16 | (uint32_t)out[215] << 24) == 30535680u);
    CHECK(out[192] == 8u && out[196] == 0x57u && out[226] == 4u && out[248] == 0x0Au && out[199] == 0x0Au && out[231] == 0x55u);
    CHECK(out[216] == 0x0Au && out[162] == 0u && out[166] == 0x15u && out[61] == 0u);

    /* The three access modes on byte 179, and the values that select the areas.
     * 바이트 179에 대한 세 가지 접근 모드와 영역을 선택하는 값 */
    CHECK(sw(0x01B30100u) == 0x900u && (e[179] & 7u) == 1u);
    CHECK(sw(0x02B30700u) == 0x900u && e[179] == 0u);
    CHECK(sw(0x01B30200u) == 0x900u && e[179] == 2u && sw(0x02B30700u) == 0x900u);
    CHECK(sw(0x01B30400u) == 0x980u && e[179] == 0u);   /* no such area: SWITCH_ERROR, unchanged
                                                         * 해당 영역이 없어 SWITCH_ERROR가 나고 값은 그대로다. */
    CLEAN();
    e[179] = 0x48;
    CHECK(sw(0x01B30100u) == 0x900u && e[179] == 0x49u && sw(0x02B30700u) == 0x900u && e[179] == 0x48u);
    CLEAN();
    CHECK(sw(0x03B34900u) == 0x900u && e[179] == 0x49u);
    BROKEN(1u);
    CHECK(sw(0x02B34000u) == 0x900u && e[179] == 0x09u);
    BROKEN(1u);
    CHECK(sw(0x03B30100u) == 0x900u && e[179] == 0x01u);        /* it does not name the boot source, and clears it
                                                                 * 부팅 소스를 지정하지 않아 부팅 소스가 지워진다. */
    BROKEN(1u);
    e[179] = 0x09;

    CHECK(sw(0x03B90100u) == 0x900u && sw(0x03B70200u) == 0x900u && sw(0x03BB0100u) == 0x900u && sw(0x03AF0100u) == 0x900u);
    CHECK(e[185] == 1u && e[183] == 2u && e[187] == 1u && e[175] == 1u);
    bus(52000000, 8, 1);
    CHECK(cmd(8, 0) == EMMC_RSP_48 && rd() == 1 && out[183] == 0u && out[185] == 1u);       /* the width cannot be read
         * 버스 폭은 읽을 수 없다. */
    CHECK(sw(0x03B70300u) == 0x980u && sw(0x03B90500u) == 0x980u && sw(0x03BB1000u) == 0x980u && sw(0x03AF0200u) == 0x980u);
    CHECK(e[185] == 1u && e[183] == 2u && e[187] == 1u && e[175] == 1u);
    CLEAN();
    CHECK(sw(0x03C00100u) == 0x980u && e[192] == 8u);   /* read-only / 읽기 전용 */
    BROKEN(1u);
    CHECK(sw(0x03A20100u) == 0x900u && e[162] == 1u);   /* one time only, and only once
                                                         * 한 번만 프로그램할 수 있으며 실제로 한 번만 된다. */
    BROKEN(1u);
    CHECK(sw(0x03A20200u) == 0x980u && e[162] == 1u);
    BROKEN(1u);
    c.fault.switch_error_index = 185;
    CHECK(sw(0x03B90000u) == 0x980u && sw(0x03B90000u) == 0x980u && e[185] == 1u && sw(0x03B70100u) == 0x900u);
    c.fault.switch_error_index = 0;

    /* CMD0 clears the volatile bytes and only those; power also the bits that last until then.
     * CMD0은 휘발성 바이트만 지운다. 전원을 끄면 그때까지 유지되는 비트도 지워진다. */
    e[173] = 0x01;
    identify();
    CHECK(e[185] == 0u && e[183] == 0u && e[187] == 0u && e[175] == 0u && e[179] == 0x08u);
    CHECK(e[173] == 1u && e[162] == 1u);
    emmc_card_rst_n(&c, now);
    CHECK(e[173] == 0u && e[162] == 1u && e[179] == 0x08u);
    bus(400000, 1, 0);
    CHECK(cmd(1, OCR_ARG) == EMMC_RSP_48);              /* it is idle again / 다시 유휴 상태다. */
    CLEAN();

    /* RST_n that the device ignores.
     * 장치가 무시하는 RST_n 신호 */
    ready('A');
    emmc_card_rst_n(&c, now);
    CHECK(status() == 0x900u);
    emmc_card_ext_csd(&c)[162] = 1;
    c.fault.ignore_rst_n = 1;
    emmc_card_rst_n(&c, now);
    CHECK(status() == 0x900u);
    CLEAN();

    /* Boot areas and high speed that a part does not have; a byte of a later revision.
     * 이 부품에 없는 부팅 영역과 고속 모드, 나중 리비전의 바이트 */
    ready('B');
    CHECK(sw(0x01B30100u) == 0x980u && sw(0x03B90100u) == 0x900u && sw(0x03210100u) == 0x980u && sw(0x03220100u) == 0x980u);
    bus(26000000, 1, 1);
    CHECK(status() == 0x900u);
    CLEAN();
    bus(52000000, 1, 1);
    CHECK(status() == 0x900u);
    BROKEN(1u);
    ready('C');
    e = emmc_card_ext_csd(&c);
    CHECK(e[202] == 0x10u && e[200] == 0x03u && e[203] == 0x21u && e[201] == 0x12u);
}

static void test_transfers(void)
{
    uint32_t i;

    ready('A');
    /* Single blocks. The device is busy after a write, and the state is that before the command.
     * 단일 블록을 검사한다. 쓰기 뒤에는 장치가 사용 중이고 표시된 상태는 명령 전의 상태다. */
    pattern(1);
    CHECK(cmd(24, 100) == EMMC_RSP_48 && rsp[0] == 0x900u && (status() & 0x1E00u) == EMMC_RCV << 9);
    CHECK(wr() == 2 && low() && status() == EMMC_PRG << 9 && wr() == 0);
    now += 299;
    CHECK(low());
    now += 1;
    CHECK(!low() && status() == 0x900u);
    CHECK(cmd(17, 100) == EMMC_RSP_48 && rd() == 1 && memcmp(in, out, 512) == 0 && rd() == 0 && status() == 0x900u);
    CHECK(cmd(17, 101) == EMMC_RSP_48 && rd() == 1 && out[0] == 0u && out[511] == 0u);      /* never written
         * 한 번도 쓰지 않았다. */
    CHECK(c.nchunks == 1u);

    /* A counted transfer ends by itself; CMD12 is illegal then.
     * 개수를 지정한 전송은 스스로 끝난다. 그때는 CMD12를 허용하지 않는다. */
    CHECK(cmd(23, 3) == EMMC_RSP_48 && cmd(25, 30) == EMMC_RSP_48);
    for (i = 0; i < 3u; i++) {
        pattern((uint8_t)(10u + i));
        CHECK(wr() == 2);
        settle();
    }
    CHECK(status() == 0x900u && holds(0, 30, 10) && holds(0, 31, 11) && holds(0, 32, 12));
    CHECK(cmd(23, 3) == EMMC_RSP_48 && cmd(18, 30) == EMMC_RSP_48 && rd() == 1 && rd() == 1 && rd() == 1 && rd() == 0);
    CHECK(cmd(12, 0) == EMMC_RSP_NONE && status() == (0x900u | 0x00400000u));
    /* The count is for the next command only.
     * 개수는 바로 다음 명령에만 적용된다. */
    CHECK(cmd(18, 30) == EMMC_RSP_48 && rd() == 1 && rd() == 1 && rd() == 1 && rd() == 1);
    CHECK((status() & 0x1E00u) == EMMC_DATA << 9 && cmd(12, 0) == EMMC_RSP_48 && state() == EMMC_DATA && status() == 0x900u);
    CHECK(cmd(25, 40) == EMMC_RSP_48 && wr() == 2);
    settle();
    CHECK((status() & 0x1E00u) == EMMC_RCV << 9 && cmd(12, 0) == EMMC_RSP_48 && state() == EMMC_RCV && low());
    settle();
    CHECK(status() == 0x900u);

    /* Addresses. Out of range: bit 31 in this response, no data, the state stays.
     * 주소를 검사한다. 범위를 넘으면 이번 응답에 비트 31이 설정되고 데이터가 없으며 상태가 유지된다. */
    CHECK(cmd(17, 30535679u) == EMMC_RSP_48 && rd() == 1);
    CHECK(cmd(17, 30535680u) == EMMC_RSP_48 && rsp[0] == 0x80000900u && rd() == 0 && status() == 0x900u);
    CHECK(cmd(24, 30535680u) == EMMC_RSP_48 && rsp[0] == 0x80000900u && wr() == 0 && status() == 0x900u);
    CHECK(cmd(18, 30535679u) == EMMC_RSP_48 && rd() == 1 && rd() == 0 && (status() & 0x80000000u));     /* past the end
         * 끝을 벗어났다. */
    CHECK((status() & 0x1E00u) == EMMC_DATA << 9 && cmd(12, 0) == EMMC_RSP_48);
    c.fault.range_err_cmd = 1;
    CHECK(cmd(17, 0) == EMMC_RSP_48 && rsp[0] == 0x900u && rd() == 1);
    CHECK(cmd(17, 0) == EMMC_RSP_48 && rsp[0] == 0x80000900u && rd() == 0 && cmd(17, 0) == EMMC_RSP_48 && rd() == 1);

    /* The boot areas have blocks of their own.
     * 부팅 영역에는 각각 별도 블록이 있다. */
    pattern(20);
    sw(0x01B30100u);
    CHECK(cmd(24, 100) == EMMC_RSP_48 && wr() == 2);
    settle();
    CHECK(cmd(17, 1024) == EMMC_RSP_48 && rsp[0] >> 31 && cmd(17, 1023) == EMMC_RSP_48 && rd() == 1);
    sw(0x02B30700u);
    CHECK(holds(1, 100, 20) && holds(0, 100, 1) && !holds(2, 100, 20));
    BROKEN(3u);                         /* answered as the standard says, and counted: a driver knows where the end is
                                         * 표준에 따라 응답하고 위반으로도 센다. 드라이버가 끝 위치를 알고 있기 때문이다. */

    /* Write protection: the data are dropped, and the status after the write says so.
     * 쓰기 보호 상태에서는 데이터를 버리고 쓰기 뒤 상태로 이를 알린다. */
    c.cfg.boot_wp = 2;
    sw(0x01B30200u);
    CHECK(cmd(24, 0) == EMMC_RSP_48 && rsp[0] == 0x900u && wr() == 2);
    settle();
    CHECK(status() == 0x04000900u && status() == 0x900u && !holds(2, 0, 20));
    CLEAN();

    /* Byte addresses; no multi-block transfer of 4 KiB sectors is short of one.
     * 바이트 주소를 검사한다. 4 KiB 섹터의 다중 블록 전송은 섹터 하나라도 모자라면 안 된다. */
    ready('B');
    pattern(30);
    CHECK(cmd(24, 5u * 512u) == EMMC_RSP_48 && wr() == 2);
    settle();
    CHECK(holds(0, 5, 30) && cmd(17, 513) == EMMC_RSP_48 && rsp[0] == 0x40000900u && rd() == 0);
    CHECK(cmd(17, 2097151u * 512u) == EMMC_RSP_48 && rd() == 1 && cmd(17, 2097152u * 512u) == EMMC_RSP_48 && rsp[0] >> 31);
    BROKEN(1u);
    fixture('A');
    c.cfg.native_4k = 1;
    emmc_card_ext_csd(&c)[61] = 1;
    select_card();
    CHECK(cmd(17, 0) == EMMC_RSP_NONE && cmd(23, 8) == EMMC_RSP_48 && cmd(18, 8) == EMMC_RSP_48 && !(rsp[0] >> 30));
    CLEAN();
}

static void test_data_faults(void)
{
    ready('A');
    pattern(1);
    emmc_card_poke(&c, 0, 0, in);
    emmc_card_poke(&c, 0, 1, in);
    c.fault.rd_crc_block = 1;
    CHECK(cmd(23, 3) == EMMC_RSP_48 && cmd(18, 0) == EMMC_RSP_48 && rd() == 1 && rd() == -1 && memcmp(in, out, 512) != 0);
    CHECK((status() & 0x1E00u) == EMMC_DATA << 9 && cmd(12, 0) == EMMC_RSP_48 && status() == 0x900u);
    pattern(2);
    c.fault.wr_crc_block = 1;
    CHECK(cmd(23, 3) == EMMC_RSP_48 && cmd(25, 0) == EMMC_RSP_48 && wr() == 2);
    settle();
    CHECK(wr() == 5 && wr() == 0 && (status() & 0x1E00u) == EMMC_RCV << 9);
    CHECK(cmd(12, 0) == EMMC_RSP_48);
    settle();
    CHECK(status() == 0x900u && holds(0, 0, 2) && holds(0, 1, 1));

    /* The power goes: block 1 is garbage, 0 is new, 2 old. A reliable write leaves the old block.
     * 전원이 끊기면 블록 1은 쓰레기 값, 0은 새 값, 2는 이전 값이다. 신뢰성 쓰기는 이전 블록을 유지한다. */
    pattern(3);
    c.fault.power_cut_block = 1;
    CHECK(cmd(23, 3) == EMMC_RSP_48 && cmd(25, 0) == EMMC_RSP_48 && wr() == 2);
    settle();
    CHECK(wr() == 0 && !low() && cmd(13, RCA) == EMMC_RSP_NONE);
    emmc_card_peek(&c, 0, 1, junk);
    CHECK(junk[0] == 0xA5u && junk[511] == 0xA5u && holds(0, 0, 3) && !holds(0, 2, 3));
    bus(400000, 1, 0);
    CHECK(cmd(0, 0) == EMMC_RSP_NONE && cmd(1, OCR_ARG) == EMMC_RSP_NONE);
    emmc_card_power_cycle(&c, now);
    select_card();
    pattern(5);
    emmc_card_poke(&c, 0, 1, in);
    pattern(4);
    c.fault.power_cut_block = 1;
    CHECK(cmd(23, 0x80000003u) == EMMC_RSP_48 && cmd(25, 0) == EMMC_RSP_48 && wr() == 2);
    settle();
    CHECK(wr() == 0 && holds(0, 0, 4) && holds(0, 1, 5));
    CLEAN();

    /* A broken line spoils every width that uses it, and only data.
     * 고장 난 라인을 쓰는 모든 버스 폭에서 데이터만 손상된다. */
    ready('A');
    c.fault.broken_line_mask = 0x10;
    CHECK(cmd(8, 0) == EMMC_RSP_48 && rd() == 1 && sw(0x03B70200u) == 0x900u);
    bus(20000000, 8, 0);
    CHECK(cmd(8, 0) == EMMC_RSP_48 && rd() == -1);
    CHECK(sw(0x03B70100u) == 0x900u);
    bus(20000000, 4, 0);
    CHECK(cmd(8, 0) == EMMC_RSP_48 && rd() == 1);
    CLEAN();

    /* A programming phase that never ends: only a reset helps, and the next phase is healthy.
     * 끝나지 않는 프로그램 단계는 리셋으로만 복구된다. 다음 단계는 정상이다. */
    c.fault.stuck_prg = 1;
    CHECK(cmd(6, 0x03AF0100u) == EMMC_RSP_48);
    now += 1000000000u;
    CHECK(low() && status() == EMMC_PRG << 9);
    emmc_card_bus(&c, 0, 1, 0);
    emmc_card_bus(&c, 400000, 1, 0);
    CHECK(cmd(0, 0) == EMMC_RSP_NONE && !low());
    CLEAN();
    select_card();
    CHECK(sw(0x03AF0100u) == 0x900u);
    CLEAN();
}

static void test_options(void)
{
    uint8_t *e;
    struct emmc_card_cfg cfg;

    fixture('A');
    cfg = c.cfg;
    cfg.has_cache = 1;
    emmc_card_init(&c, &cfg);
    seen = 0;
    e = emmc_card_ext_csd(&c);
    CHECK((e[249] | e[250] << 8) * 1024 / 8 == (int)EMMC_CACHE_BLOCKS * 512);
    select_card();
    pattern(1);
    emmc_card_poke(&c, 0, 7, in);
    /* Without a flush CMD0 drops what is only in the cache.
     * 플러시하지 않으면 CMD0이 캐시에만 있는 데이터를 버린다. */
    CHECK(sw(0x03210100u) == 0x900u && e[33] == 1u);
    pattern(2);
    CHECK(cmd(24, 7) == EMMC_RSP_48 && wr() == 2);
    settle();
    CHECK(cmd(17, 7) == EMMC_RSP_48 && rd() == 1 && memcmp(in, out, 512) == 0);
    select_card();
    CHECK(e[33] == 0u && holds(0, 7, 1));
    /* A flush keeps it, and a flush that fails says so.
     * 플러시하면 데이터가 유지된다. 플러시가 실패하면 그 사실을 알린다. */
    sw(0x03210100u);
    CHECK(cmd(24, 7) == EMMC_RSP_48 && wr() == 2);
    settle();
    c.fault.flush_fails = 1;
    CHECK(sw(0x03200100u) == (0x900u | 0x00080000u) && c.ncached == 1u);
    c.fault.flush_fails = 0;
    CHECK(sw(0x03200100u) == 0x900u && c.ncached == 0u && e[32] == 0u);
    select_card();
    CHECK(holds(0, 7, 2));
    /* One that fails and has lost the data: told once, and the next has nothing to do.
     * 실패하며 데이터까지 잃은 경우 한 번만 알리고 다음 플러시에는 할 일이 없다. */
    sw(0x03210100u);
    pattern(6);
    CHECK(cmd(24, 7) == EMMC_RSP_48 && wr() == 2);
    settle();
    c.fault.flush_loses = 1;
    CHECK(sw(0x03200100u) == (0x900u | 0x00080000u) && c.ncached == 0u && holds(0, 7, 2) && c.fault.flush_loses == 0u);
    CHECK(sw(0x03200100u) == 0x900u && status() == 0x900u);
    c.fault.not_ready = 1;
    CHECK(status() == 0x800u && status() == 0x900u);
    /* A reliable write goes past the cache.
     * 신뢰성 쓰기는 캐시를 거치지 않는다. */
    sw(0x03210100u);
    pattern(3);
    CHECK(cmd(24, 7) == EMMC_RSP_48 && wr() == 2);
    settle();
    pattern(4);
    CHECK(cmd(23, 0x80000001u) == EMMC_RSP_48 && cmd(25, 7) == EMMC_RSP_48 && wr() == 2);
    settle();
    select_card();
    CHECK(holds(0, 7, 4));
    CLEAN();

    /* The power-off notification: every command takes it back, on the way to sleep not.
     * 전원 차단 통지는 명령이 올 때마다 취소된다. 절전 상태로 들어가는 중에는 취소되지 않는다. */
    CHECK(sw(0x03220100u) == 0x900u && e[34] == 1u);
    CHECK(sw(0x03220000u) == 0x980u && e[34] == 1u);
    CHECK(cmd(6, 0x03220200u) == EMMC_RSP_48);
    settle();
    CHECK(e[34] == 2u && status() == 0x900u && e[34] == 1u);
    CHECK(cmd(6, 0x03220400u) == EMMC_RSP_48);
    settle();
    CHECK(cmd(7, 0) == EMMC_RSP_NONE && cmd(5, RCA | 0x8000u) == EMMC_RSP_48 && e[34] == 4u && low());
    settle();
    CHECK(cmd(13, RCA) == EMMC_RSP_NONE && cmd(7, RCA) == EMMC_RSP_NONE && cmd(5, RCA) == EMMC_RSP_48 && state() == EMMC_SLP);
    settle();
    CHECK(cmd(7, RCA) == EMMC_RSP_48 && state() == EMMC_STBY);
    CLEAN();

    /* Trim and discard, and the order of the three commands.
     * trim과 discard, 세 명령의 순서를 검사한다. */
    CHECK(cmd(35, 7) == EMMC_RSP_48 && cmd(36, 7) == EMMC_RSP_48 && cmd(38, 1) == EMMC_RSP_48 && low());
    settle();
    CHECK(cmd(17, 7) == EMMC_RSP_48 && rd() == 1 && out[0] == 0u && out[1] == 0u && status() == 0x900u);
    CHECK(cmd(35, 7) == EMMC_RSP_48 && cmd(38, 1) == EMMC_RSP_48 && rsp[0] == 0x10000900u);
    CHECK(cmd(35, 7) == EMMC_RSP_48 && cmd(36, 6) == EMMC_RSP_48 && rsp[0] == 0x08000900u);
    CHECK(cmd(35, 7) == EMMC_RSP_48 && status() == 0x900u && cmd(16, 512) == EMMC_RSP_48 && rsp[0] == (0x900u | 0x2000u));
    CHECK(cmd(36, 7) == EMMC_RSP_48 && rsp[0] == 0x10000900u);          /* another command ends the sequence
         * 다른 명령이 오면 시퀀스가 끝난다. */
    e[181] = 1;
    CHECK(cmd(35, 7) == EMMC_RSP_48 && cmd(36, 8) == EMMC_RSP_48 && cmd(38, 1) == EMMC_RSP_48);
    settle();
    CHECK(cmd(17, 8) == EMMC_RSP_48 && rd() == 1 && out[0] == 0xFFu);
    e[231] = 0;
    CHECK(cmd(35, 7) == EMMC_RSP_48 && cmd(36, 8) == EMMC_RSP_48 && cmd(38, 1) == EMMC_RSP_48 && rsp[0] == 0x08000900u);
    BROKEN(3u);                         /* CMD38 without CMD36, an end before the start, CMD36 without CMD35
                                         * CMD36 없는 CMD38, 시작보다 앞선 끝, CMD35 없는 CMD36 */
}

/* What no host here has a use for, and a transfer that its host has kept back.
 * 여기서 호스트가 쓸 일이 없는 명령과 호스트가 보류한 전송 */
static void test_harm(void)
{
    static const uint8_t harm[] = { 4, 15, 26, 27, 28, 29, 42, 56, 60, 61, 62, 63 };
    uint32_t i;

    ready('A');
    for (i = 0; i < sizeof harm; i++)
        (void)cmd(harm[i], RCA);
    BROKEN(12u);
    ready('A');
    CHECK(cmd(35, 7) == EMMC_RSP_48 && cmd(36, 7) == EMMC_RSP_48);
    (void)cmd(38, 0x80000000u);                                         /* secure / 보안 모드 */
    BROKEN(1u);
    ready('A');
    CHECK(cmd(23, 4) == EMMC_RSP_48 && status() == 0x900u);
    BROKEN(1u);                         /* a command between CMD23 and its transfer / CMD23과 해당 전송 사이의 명령 */
    ready('A');
    CHECK(cmd(23, 4) == EMMC_RSP_48);
    emmc_card_no_transfer(&c);
    CHECK(status() == 0x900u && cmd(18, 0) == EMMC_RSP_48 && rd() == 1 && cmd(12, 0) == EMMC_RSP_48);
    CLEAN();
}

/* Requests that run over the end of an area, and a range that the test has closed.
 * 영역의 끝을 넘는 요청과 테스트에서 차단한 범위 */
static void test_judge(void)
{
    ready('A');
    CHECK(cmd(23, 4) == EMMC_RSP_48 && cmd(18, 30535676u) == EMMC_RSP_48 && rd() == 1 && cmd(12, 0) == EMMC_RSP_48);
    CLEAN();
    CHECK(cmd(23, 5) == EMMC_RSP_48 && cmd(18, 30535676u) == EMMC_RSP_48 && rd() == 1 && cmd(12, 0) == EMMC_RSP_48);
    BROKEN(1u);
    emmc_card_forbid(&c, 0, 100, 200);
    CHECK(cmd(17, 150) == EMMC_RSP_48 && rd() == 1);
    CHECK(cmd(24, 99) == EMMC_RSP_48 && wr() == 2);
    settle();
    CHECK(cmd(24, 200) == EMMC_RSP_48 && wr() == 2);
    settle();
    CLEAN();
    CHECK(cmd(24, 100) == EMMC_RSP_48 && wr() == 2);
    settle();
    BROKEN(1u);
    CHECK(cmd(35, 0) == EMMC_RSP_48 && cmd(36, 99) == EMMC_RSP_48);
    CLEAN();
    CHECK(cmd(35, 0) == EMMC_RSP_48 && cmd(36, 100) == EMMC_RSP_48);
    BROKEN(1u);
    CHECK(cmd(35, 30535680u) == EMMC_RSP_48);
    BROKEN(1u);
}

/* Everything that the host must not do.
 * 호스트가 해서는 안 되는 모든 동작 */
static void test_rules(void)
{
    static const uint32_t too_fast[] = { 400001u, 26000001u, 52000001u };
    uint32_t i;

    fixture('A');
    bus(too_fast[0], 1, 0);
    cmd(1, OCR_ARG);
    BROKEN(1u);
    ready('A');
    bus(26000000, 1, 0);
    status();
    CLEAN();
    bus(too_fast[1], 1, 0);
    status();
    BROKEN(1u);
    bus(26000000, 1, 0);
    sw(0x03B90100u);
    bus(52000000, 1, 1);
    status();
    CLEAN();
    bus(too_fast[2], 1, 1);
    status();
    BROKEN(1u);
    ready('A');
    emmc_card_csd(&c)[3] = (emmc_card_csd(&c)[3] & ~0xFFu) | 0x2Au;     /* 20 MHz / 주파수는 20 MHz */
    status();
    CLEAN();
    bus(26000000, 1, 0);
    status();
    BROKEN(1u);

    /* Data on another width or timing than the device has.
     * 장치에 설정된 버스 폭 또는 타이밍과 다른 데이터 전송 */
    ready('A');
    bus(20000000, 4, 0);
    CHECK(cmd(8, 0) == EMMC_RSP_48 && rd() == -1);
    BROKEN(1u);
    bus(20000000, 1, 1);
    CHECK(cmd(24, 0) == EMMC_RSP_48 && wr() == 5);
    BROKEN(1u);

    /* While DAT0 is low: CMD12 and CMD13 only, the clock stays, and one way out.
     * DAT0이 Low일 때는 CMD12와 CMD13만 허용하고 클록을 유지한다. 빠져나올 방법은 하나다. */
    ready('A');
    cmd(6, 0x03AF0100u);
    status();
    CLEAN();
    cmd(17, 0);
    BROKEN(1u);
    settle();
    status();
    cmd(6, 0x03AF0100u);
    emmc_card_bus(&c, 0, 1, 0);
    now += 1000;
    CHECK(low());                                       /* it lets go only with a clock / 클록이 있을 때만 놓는다. */
    emmc_card_bus(&c, 20000000, 1, 0);
    settle();
    status();
    BROKEN(1u);
    cmd(6, 0x03AF0100u);
    emmc_card_bus(&c, 400000, 1, 0);
    cmd(1, OCR_ARG);                                    /* not CMD0 / CMD0은 허용되지 않는다. */
    BROKEN(1u);
    settle();
    cmd(6, 0x03AF0100u);
    cmd(0, 0);                                          /* without a change to a slow clock / 느린 클록으로 바꾸지 않은 상태 */
    BROKEN(1u);
    select_card();
    CHECK(cmd(25, 0) == EMMC_RSP_48 && wr() == 2 && wr() == 2);
    BROKEN(1u);
    settle();
    cmd(12, 0);
    settle();

    /* CMD23 and its transfer are a pair.
     * CMD23과 해당 전송은 한 쌍이다. */
    cmd(23, 2);
    status();
    BROKEN(1u);
    cmd(23, 2);
    cmd(17, 0);
    BROKEN(1u);
    rd();
    c.fault.silent_cmd = 1;
    cmd(23, 2);
    cmd(18, 0);
    status();                                           /* the transfer was lost: nothing is broken
                                                         * 전송이 사라졌지만 위반은 없다. */
    status();
    CLEAN();
    cmd(1, OCR_ARG);
    select_card();
    CLEAN();
    fixture('A');
    c.fault.cmd1_busy_polls = 5;
    bus(400000, 1, 0);
    cmd(1, OCR_ARG);
    cmd(1, 0x40000080u);
    BROKEN(1u);
    cmd(0, 0xF0F0F0F0u);
    BROKEN(1u);
    ready('A');
    sw(0x01B30300u);
    BROKEN(1u);
    ready('B');
    cmd(23, 0x80000001u);
    cmd(25, 0);
    BROKEN(1u);

    /* The clock goes on for 8 periods behind a response, a block and a busy phase: 20 us at 400 kHz.
     * 응답과 블록, 사용 중 구간이 끝난 뒤 8주기 동안 클록을 유지한다. 400 kHz에서는 20 us다. */
    for (i = 0; i < 6u; i++) {
        ready('A');
        bus(400000, 1, 0);
        if (i < 2u) {
            status();
        } else if (i < 4u) {
            CHECK(cmd(17, 0) == EMMC_RSP_48);
            now += 100;
            CHECK(rd() == 1);
        } else {
            CHECK(cmd(6, 0x03AF0100u) == EMMC_RSP_48);
            now += c.fault.busy_us;
        }
        now += i & 1u ? 20u : 19u;
        CHECK(!low());
        emmc_card_bus(&c, i < 4u ? 0 : 20000000, 1, 0);
        BROKEN(!(i & 1u));
    }
    /* From the start of the clock to the first command: 1 ms, and 74 periods.
     * 클록 시작부터 첫 명령까지 1 ms와 74주기를 모두 채운다. */
    for (i = 0; i < 4u; i++) {
        fixture('A');
        (void)low();
        emmc_card_bus(&c, i < 2u ? 400000 : 50000, 1, 0);
        now += (i < 2u ? 1000u : 1480u) - !(i & 1u);
        cmd(i < 2u ? 0 : 1, i < 2u ? 0 : OCR_ARG);
        BROKEN(!(i & 1u));
        cmd(0, 0);                                      /* only the first one / 첫 번째만 해당한다. */
        CLEAN();
    }

    /* A pool that is too small.
     * 너무 작은 풀 */
    emmc_card_fixture(&c, 'A', pool, 2);
    seen = 0;
    for (i = 0; i < 2u; i++)
        emmc_card_poke(&c, 0, i * EMMC_CHUNK_BLOCKS, in);
    emmc_card_poke(&c, 0, 1, in);
    BROKEN(0u);
    emmc_card_poke(&c, 1, 0, in);
    BROKEN(1u);
    CHECK(c.what != NULL);
}

static uint32_t reported;
static void on_violation(void *host, const char *what, uint32_t a, uint32_t b)
{
    (void)host; (void)what; (void)a; (void)b;
    reported++;
}
static uint64_t on_now(void *host) { (void)host; return now; }

static void every_other_crc(void *arg, struct emmc_card *card, uint8_t index, uint32_t cmd_arg)
{
    (void)cmd_arg;
    ++*(uint32_t *)arg;
    if (index == 13u)
        card->fault.rsp_crc_cmd = 0;
}

static void test_tools(void)
{
    static struct emmc_card_model m;
    static const struct kw_sim_env env = { .violation = on_violation, .now_us = on_now };
    const struct kw_sim_model_cfg part = { .param = { 'B' } };
    uint32_t calls = 0;

    ready('A');
    emmc_card_log_clear(&c);
    now = 5000;
    status();
    bus(1000000, 4, 0);
    cmd(17, 9);
    rd();
    CHECK(c.nlog == 3u && c.commands[13] == 1u && c.commands[17] == 1u && c.log[0].us == 5000u && c.log[0].what == 13u);
    CHECK(c.log[0].arg == RCA && c.log[0].rsp == EMMC_RSP_48 && c.log[1].what == EMMC_EV_BUS && c.log[1].hz == 1000000u);
    CHECK(c.log[1].width == 4u && c.log[2].what == 17u && c.log[2].arg == 9u);
    c.hook = every_other_crc;
    c.hook_arg = &calls;
    status();
    CHECK(calls == 1u && !crc_ok);
    cmd(16, 512);
    CHECK(calls == 2u && crc_ok);

    /* As a host loads it, whatever the memory held before.
     * 이전 메모리 내용과 관계없이 호스트가 적재하듯 초기화한다. */
    memset(&m, 0xA5, sizeof m);
    CHECK(emmc_card_model_desc.size == sizeof m && emmc_card_model_desc.ops == NULL);
    emmc_card_model_desc.init(&m, &env, &part);
    CHECK(m.card.cfg.sec_count == 2097152u && emmc_card_violations(&m.card) == 0u);
    CHECK(emmc_card_cmd(&m.card, 0, 0, rsp, &crc_ok, now) == EMMC_RSP_NONE && reported == 1u);
    emmc_card_model_init(&m, &env, NULL);
    CHECK(m.card.cfg.sec_count == 30535680u && (void *)&m.card == (void *)&m);
    /* With a host the time of a change of the clock is known.
     * 호스트가 있으면 클록이 변경된 시점을 알 수 있다. */
    reported = 0;
    c = m.card;
    c.cfg.pool = pool;
    select_card();
    cmd(6, 0x03AF0100u);
    now += 1000;
    emmc_card_bus(&c, 26000000, 1, 0);
    status();
    CHECK(reported == 0u);
    cmd(6, 0x03AF0100u);
    emmc_card_bus(&c, 20000000, 1, 0);
    status();
    CHECK(reported == 1u);
}

int main(void)
{
    test_identification();
    test_status();
    test_ext_csd();
    test_transfers();
    test_data_faults();
    test_options();
    test_harm();
    test_judge();
    test_rules();
    test_tools();
    printf("1 cores, %d checks, %d failures\n", checks, failures);
    return failures != 0;
}

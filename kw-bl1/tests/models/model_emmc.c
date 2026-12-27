/* kw-bl1 host tests: the eMMC device, as far as contract 3.1 and the write of one block use it (JEDEC eMMC 5.1).
 *
 * States idle, ready, ident, stby, tran, data, rcv, prg. A command that is illegal in the present state gets no answer
 * and sets ILLEGAL_COMMAND in the next status. Properties that matter to BL1:
 * - CMD0 works in every state and selects the user area again;
 * - a block refused with a negative CRC status, or for write protection, leaves the device in the receive state until
 *   CMD0 or CMD12;
 * - DAT0 is let go only by card clocks, so a device that was cut off inside a block stays "busy" while they are off.
 * What BL1 has no business sending (erase, CMD6 on anything but the access bits, CMD8) fails the test.
 * kw-bl1 호스트 테스트에서 규약 3.1과 단일 블록 쓰기에 필요한 eMMC 장치를 모델링한다(JEDEC eMMC 5.1). 상태는 idle, ready,
 * ident, stby, tran, data, rcv, prg다. 현재 상태에서 허용되지 않는 명령에는 응답하지 않고 다음 상태에 ILLEGAL_COMMAND를
 * 설정한다. BL1에 중요한 특성은 다음과 같다. CMD0은 모든 상태에서 동작하며 사용자 영역을 다시 선택한다. CRC 실패 상태나 쓰기
 * 금지로 블록을 거부하면 CMD0 또는 CMD12가 올 때까지 장치는 수신 상태에 남는다. 카드 클록이 있어야 DAT0을 놓으므로 블록 도중
 * 끊긴 장치는 클록이 꺼져 있는 동안 계속 "사용 중"이다. BL1이 보낼 일이 없는 명령(지우기, 접근 비트 외의 CMD6, CMD8)은 테스트
 * 실패로 처리한다. */
#include "host.h"

#define E_ILLEGAL  0x00400000u
#define E_SWITCH   0x00000080u
#define E_PROTECT  0x04000000u
#define CLEARED_BY_READ (E_ILLEGAL | E_SWITCH | E_PROTECT)

struct emmc_knobs emmc_k;
struct emmc_seen emmc_seen;
static struct {
    int state, need_clocks, multi, reliable, odd;
    uint32_t area, busy, errors, addr, count, polls;
} d;

void emmc_power_on(void)
{
    memset(&d, 0, sizeof(d));
    d.need_clocks = 1;
}

void emmc_leave(int state, uint32_t area, uint32_t busy)
{
    d.state = state;
    d.area = area;
    d.busy = busy;
}

int emmc_state(void)
{
    return d.state;
}

void emmc_set_up(void)
{
    emmc_seen.inits++;
    emmc_seen.wait_until = now_ms() + KW_DT_EMMC0_POWER_MS;
}

void emmc_clock(void)
{
    if (d.busy && d.busy != FOR_EVER && !--d.busy && d.state == ST_PRG)
        d.state = ST_TRAN;
}

int emmc_dat0_low(void)
{
    return !emmc_k.absent && (d.busy || emmc_k.dat0_stuck);
}

int emmc_host_dead(void)
{
    return emmc_k.host_dead && emmc_seen.cmds + 1 >= emmc_k.host_dead;
}

static int switch_byte(uint32_t arg)
{
    uint32_t access = arg >> 24, index = arg >> 16 & 0xFFu, value = arg >> 8 & 0xFFu;

    if (index != 179 || (access != 1 && access != 2) || value > 7 || (arg & 0xFFu)) {
        t_fail("CMD6 %08X: only the access bits of PARTITION_CONFIG are BL1's", arg);
        return 0;
    }
    d.state = ST_PRG;
    d.busy = 5;
    if (++emmc_seen.switches == emmc_k.switch_error_at || emmc_k.switch_error_at == FOR_EVER) {
        d.errors |= E_SWITCH;                           /* the answer to CMD6 comes before, the next status tells it
                                                         * CMD6 응답은 그 전에 오므로 다음 상태에서 확인한다. */
        return 1;
    }
    d.area = access == 1 ? d.area | value : d.area & ~value;
    if (d.area > 2) {
        d.area = 0;
        d.errors |= E_SWITCH;
    }
    return 1;
}

/* Executes a command: 1 = legal in this state.
 * 명령을 실행한다. 1이면 이 상태에서 허용된다. */
static int execute(uint32_t idx, uint32_t arg, uint32_t *resp)
{
    int state = d.state;
    uint32_t count = d.count, block = emmc_k.by_byte ? arg / 512 : arg;

    *resp = d.errors | (uint32_t)state << 9 | (state == ST_PRG ? 0 : 0x100u);
    d.count = 0;
    switch (idx) {
    case 0:
        d.state = ST_IDLE;
        d.area = d.busy = d.errors = d.polls = 0;
        return 1;
    case 1:
        if (state != ST_IDLE)
            return 0;
        CHECK(arg == 0x40FF8080u, "CMD1 with argument %08X", arg);
        *resp = 0x00FF8080u | (!emmc_k.by_byte != !emmc_k.says_other ? 0 : 0x40000000u);
        if (d.polls++ >= emmc_k.ready_after) {
            *resp |= 0x80000000u;
            d.state = ST_READY;
            if (++emmc_seen.ready == emmc_k.bit30_lost_at)
                *resp &= ~0x40000000u;
        }
        return 1;
    case 2:
        if (state != ST_READY)
            return 0;
        d.state = ST_IDENT;
        return 1;
    case 3:
        if (state != ST_IDENT)
            return 0;
        CHECK(arg == 0x10000u, "CMD3 with argument %08X", arg);
        d.state = ST_STBY;
        return 1;
    case 6:
        return state == ST_TRAN && switch_byte(arg);
    case 7:
        if (state != ST_STBY || arg != 0x10000u)
            return 0;
        d.state = ST_TRAN;
        return 1;
    case 12:
        if (state != ST_RCV && state != ST_DATA)
            return 0;
        d.state = ST_TRAN;
        return 1;
    case 13:
        return state >= ST_STBY && arg == 0x10000u;
    case 17:
    case 24:
    case 25:
        if (state != ST_TRAN)
            return 0;
        /* One address that is no multiple of 512 belongs to the identification: does the device refuse it?
         * 식별 과정에서 512의 배수가 아닌 주소 하나를 보내 장치가 거부하는지 확인한다. */
        CHECK(!emmc_k.by_byte || arg % 512 == 0 || emmc_k.says_other || (idx == 17 && arg == (KW_DT_BOOT_EMMC == 2 ? 2305u : 129u)),
              "CMD%u: byte address %X", idx, arg);
        d.odd = emmc_k.by_byte && arg % 512;
        if ((emmc_k.blocks && block >= emmc_k.blocks) || (d.odd && !emmc_k.misalign_ok)) {
            *resp |= 0x80000000u;                       /* OUT_OF_RANGE: no data / OUT_OF_RANGE면 데이터가 없다. */
            return 1;
        }
        CHECK(idx != 25 || count == 1, "CMD25 without a CMD23 for one block: it would never end");
        d.addr = block * 512;
        d.reliable = idx == 25 && d.reliable;
        d.multi = idx == 25;
        d.state = idx == 17 ? ST_DATA : ST_RCV;
        if (idx == 17 && emmc_seen.asked <= sizeof(emmc_seen.ask) / sizeof(emmc_seen.ask[0]))
            emmc_seen.ask[emmc_seen.asked - 1].data = 1;
        return 1;
    case 23:
        if (state != ST_TRAN || emmc_k.no_cmd23 == 1)
            return 0;
        if (emmc_k.no_cmd23) {                          /* it knows the command and not this argument: OUT_OF_RANGE or ERROR
                                                         * 명령은 알지만 이 인수를 지원하지 않아 OUT_OF_RANGE 또는 ERROR를
                                                         * 반환한다. */
            *resp |= emmc_k.no_cmd23 == 2 ? 0x80000000u : 0x00080000u;
            return 1;
        }
        d.count = arg & 0xFFFFu;
        d.reliable = arg >> 31 != 0;
        return 1;
    default:
        t_fail("CMD%u %08X is not a command of BL1", idx, arg);
        return 0;
    }
}

int emmc_cmd(uint32_t idx, uint32_t arg, uint32_t *resp, uint32_t flags)
{
    int legal, lost;

    lost = ++emmc_seen.cmds == emmc_k.lost_at || emmc_seen.cmds <= emmc_k.silent_first;
    emmc_seen.last = idx;
    emmc_seen.idx[idx & 63u]++;
    *resp = 0;
    if (idx == 17 && emmc_seen.asked++ < sizeof(emmc_seen.ask) / sizeof(emmc_seen.ask[0])) {
        emmc_seen.ask[emmc_seen.asked - 1].area = d.area;
        emmc_seen.ask[emmc_seen.asked - 1].arg = arg;
        emmc_seen.ask[emmc_seen.asked - 1].data = 0;
    }
    CHECK(now_ms() >= emmc_seen.wait_until, "CMD%u %.2f ms before the supply is up", idx, emmc_seen.wait_until - now_ms());
    if (emmc_k.absent)
        return 0;
    CHECK((flags & EMMC_FAST) || d.state != ST_TRAN || idx < 6 || idx == 7, "CMD%u without the divider for the transfer", idx);
    CHECK((flags & EMMC_SLOW) || d.state >= ST_STBY, "CMD%u above 400 kHz before the device is identified", idx);
    if (d.need_clocks && !(flags & EMMC_74CLK))
        return 0;                                       /* it is not awake yet / 아직 깨어나지 않았다. */
    if (lost && !(emmc_k.lost_done && emmc_seen.cmds == emmc_k.lost_at))
        return 0;
    d.need_clocks = 0;
    legal = execute(idx, arg, resp);
    if (legal)
        d.errors &= ~(*resp & CLEARED_BY_READ);
    else
        d.errors |= E_ILLEGAL;
    return legal && !lost && idx != 0 && idx != emmc_k.mute;
}

int emmc_bad_answer(int has_crc)
{
    if (emmc_seen.cmds != emmc_k.bad_answer_at || (!emmc_k.bad_answer_kind && !has_crc))
        return 0;
    emmc_seen.bad_answers++;
    return 1;
}

int emmc_block_out(uint8_t *dst)
{
    uint32_t n;

    if (d.state != ST_DATA)
        return 2;                                       /* a block that was refused is no read
                                                         * 거부된 블록은 읽기로 세지 않는다. */
    n = ++emmc_seen.reads;
    if (d.odd)                                          /* misalign_ok: bytes of two blocks; nobody may use them
                                                         * misalign_ok이면 두 블록에서 온 바이트다. 아무도 쓰면 안 된다. */
        memset(dst, 0x3C, 512);
    else
        memcpy(dst, storage_read(KW_DT_BOOT_EMMC, d.area, d.addr), 512);
    d.state = ST_TRAN;
    if (n - emmc_k.bad_read_at < emmc_k.bad_reads) {
        if (!emmc_k.bad_read_whole)
            dst[17] ^= 0x10;
        return 1 + emmc_k.bad_read_kind;
    }
    return 0;
}

int emmc_block_in(const uint8_t *src)
{
    uint8_t *p;
    uint32_t i;

    if (d.state != ST_RCV)
        return 0;
    p = storage_write(KW_DT_BOOT_EMMC, d.area, d.addr, src, 512);
    emmc_seen.writes++;
    if (emmc_seen.writes <= emmc_k.refuse)
        return 0;                                       /* negative CRC status: still waiting for a good block
                                                         * CRC 실패 상태라 정상 블록을 계속 기다린다. */
    if (emmc_k.protect && p == slot_ptr(KW_DT_BOOT_EMMC, emmc_k.protect) + 512) {
        d.errors |= E_PROTECT;
        if (!emmc_k.protect_rcv) {
            d.state = ST_PRG;
            d.busy = 5;
        }
        return 1;
    }
    /* Only a reliable write leaves the old or the new block; a plain one that is cut leaves neither.
     * 신뢰성 쓰기만 기존 블록이나 새 블록을 남긴다. 일반 쓰기가 도중에 끊기면 어느 쪽도 남지 않는다. */
    switch ((emmc_k.cut == CUT_OLD || emmc_k.cut == CUT_NEW) && !d.reliable ? CUT_GARBAGE : emmc_k.cut) {
    case CUT_NONE:
        break;
    case CUT_GARBAGE:
        for (i = 0; i < 512; i++)
            p[i] = (uint8_t)(i * 29u + 0x3Cu);
        cut_power();
    case CUT_NEW:
    case CUT_AFTER:
        memcpy(p, src, 512);
        cut_power();
    default:                                            /* CUT_BEFORE, CUT_OLD: the old block stays
                                                         * CUT_BEFORE, CUT_OLD에서는 기존 블록이 남는다. */
        cut_power();
    }
    if (!emmc_k.drop_writes)
        memcpy(p, src, 512);
    d.state = ST_PRG;
    d.busy = !emmc_k.write_ms ? 200 : emmc_k.write_ms == FOR_EVER ? FOR_EVER : emmc_k.write_ms * KW_POLLS_PER_MS;
    return 1;
}

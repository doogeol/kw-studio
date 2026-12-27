/* Host tests: eMMC device behind either host model. It knows the eight commands of contract 3.1 and nothing else: a
 * command that writes or erases, or any other one, is a failure of the test.
 *
 * What makes it stricter than a device in a good mood:
 *   - it is deaf until its supply is up, its clock runs and 74 clocks have passed, and then answers CMD1 only when it
 *     has heard a CMD0;
 *   - DAT0, once low, goes high only while the card clock runs, also after the work is done;
 *   - the access bits of PARTITION_CONFIG live until CMD0; setting bits without clearing them first selects a wrong
 *     area; the boot enable bits beside them must never change;
 *   - at most 400 kHz until CMD7, at most 20 MHz after it;
 *   - a switch counts only when CMD13 has said so: tran, READY_FOR_DATA, no SWITCH_ERROR. The next switch or read before
 *     that is a failure of the test, and so is anything but CMD0 after an answer that was damaged or missing.
 * 호스트 테스트에서 두 호스트 모델에 연결하는 eMMC 장치다. 규약 3.1의 명령 8개만 지원한다. 쓰기와 지우기를 포함해 그 밖의
 * 명령이 오면 테스트가 실패한다. 정상적으로 잘 응답하는 장치보다 다음 조건을 엄격히 검사한다. 전원이 안정되고 클럭이 동작해
 * 74클럭이 지날 때까지 명령을 듣지 않으며 그 뒤에도 CMD0을 받은 경우에만 CMD1에 응답한다. 한 번 낮아진 DAT0은 작업이 끝난
 * 뒤에도 카드 클럭이 동작할 때만 높아진다. PARTITION_CONFIG의 접근 비트는 CMD0까지 유지된다. 먼저 지우지 않고 비트를 설정하면
 * 잘못된 영역이 선택된다. 옆의 부팅 활성화 비트는 절대 바뀌면 안 된다. CMD7까지 최대 400 kHz, 이후 최대 20 MHz다. CMD13이
 * tran, READY_FOR_DATA, SWITCH_ERROR 없음으로 확인해야 전환이 완료된다. 그전에 다음 전환이나 읽기를 시도하면 실패하며
 * 손상되거나 누락된 응답 뒤에 CMD0 이외의 명령이 와도 실패한다. */
#include "harness.h"

enum { IDLE, READY, IDENT, STBY, TRAN, DATA, PRG = 7, OFF };    /* as in the status register, bits 12:9; OFF is ours
                                                                 * 상태 레지스터의 비트 12:9와 같다. OFF는 모델에서 추가했다. */
#define SWITCH_ERROR  (1u << 7)
#define ILLEGAL       (1u << 22)
#define OUT_OF_RANGE  (1u << 31)
#define PART_CONFIG   0x48u             /* boot enable and acknowledge bits a product may have set
                                         * 제품에서 설정했을 수 있는 부팅 활성화 및 확인 비트 */
#define SWITCH_TIME   US(100)
#define FOREVER       UINT64_MAX

struct card card;
static uint32_t state, errors, part, clock_hz, polls, bad_left, switch_left, last_idx, late_left;
static uint64_t supplied_at, clock_since, clocks, busy_until;
static int supplied, low, block_kind, unproven, start_again;
static const uint8_t *block;

void card_reset(void)
{
    static const uint32_t warm_state[] = { TRAN, PRG, DATA };

    errors = polls = clock_hz = 0;
    clock_since = clocks = busy_until = 0;
    part = PART_CONFIG;
    supplied = low = unproven = start_again = 0;
    state = OFF;
    last_idx = 99;
    bad_left = card.bad ? card.bad_times : 0;
    switch_left = card.switch_errors;
    late_left = card.late != 0;
    if (!start.cold) {                                  /* the reset of the SoC does not reach the device
                                                         * SoC 리셋이 장치까지 전달되지 않는다 */
        supplied = 1;
        clocks = 74;
        supplied_at = 0;
        state = warm_state[card.warm];
        part |= 1;
        low = card.warm != WARM_IDLE;                   /* WARM_SENDING: the clock stopped at a data bit that is 0
                                                         * WARM_SENDING이면 값이 0인 데이터 비트에서 클럭이 멈췄다 */
        busy_until = card.warm == WARM_WRITING ? MS(card.warm_ms) : 0;
        polls = card.warm == WARM_WRITING ? 0 : card.cmd1_polls;
    }
    if (card.stuck_busy == 2) {
        low = 1;
        busy_until = FOREVER;
    }
}

void card_supply(int on)
{
    if (on && !supplied)
        supplied_at = now;
    supplied = on || !start.cold;                       /* after a warm reset the board keeps it on
                                                         * 웜 리셋 뒤에도 보드가 전원을 유지한다 */
}

static void count_clocks(void)
{
    clocks += (now - clock_since) * clock_hz / KW_DT_RESET_HZ;
    clock_since = now;
}

static void settle(void)
{
    if (clock_hz && now >= busy_until) {
        low = 0;
        if (state == PRG || (state == DATA && !block))
            state = TRAN;
    }
}

void card_clock(uint32_t hz)
{
    settle();
    count_clocks();
    if (!hz && state == DATA && block) {                /* stopped inside a block: DAT0 stays at the bit it showed
                                                         * 블록 도중에 멈춰 DAT0은 당시 표시하던 비트를 유지한다 */
        block = 0;
        low = 1;
        busy_until = now;
    }
    clock_hz = hz;
}

int card_dat0_low(void)
{
    settle();
    return low && !card.absent;
}

void card_missed(void)
{
    start_again = 1;
}

static uint32_t status(void)
{
    uint32_t st = state << 9 | ((state == STBY || state == TRAN) && !low ? 0x100u : 0u) | errors;

    errors = 0;
    return st;
}

static void cmd6(uint32_t arg)
{
    uint32_t mode = arg >> 24, bits = arg >> 8 & 0xFFu, next;

    CHECK((mode == 1 || mode == 2) && (arg >> 16 & 0xFFu) == 179 && !(bits & ~7u) && !(arg & 7u),
          "CMD6 %08x changes something else than the access bits of PARTITION_CONFIG", arg);
    next = mode == 1 ? part | bits : part & ~bits;
    if (switch_left || (next & 7u) > card.areas)
        errors |= SWITCH_ERROR;
    else
        part = next;
    if (switch_left)
        switch_left--;
    state = PRG;
    low = 1;
    busy_until = card.stuck_busy ? FOREVER : now + (card.switch_ms ? MS(card.switch_ms) : SWITCH_TIME);
    unproven = 1;
}

static void cmd17(uint32_t arg)
{
    uint32_t area = part & 7u, lba = card.byte_addressed ? arg / 512 : arg;
    uint32_t size = (area ? BOOT_AREA_SIZE : USER_AREA_SIZE) / 512;

    if (card.blocks)
        size = card.blocks;
    block = 0;
    if (!(card.byte_addressed && arg % 512))            /* else the device refuses it: no block is read
                                                         * 아니면 장치가 거부해 블록을 읽지 않는다 */
        judge_read(KW_DT_BOOT_EMMC, area, lba < 0x800000u ? 512 * lba : 0xFFFFFFFFu);
    if ((card.byte_addressed && arg % 512 && !card.misalign_ok) || lba >= size) {
        errors |= OUT_OF_RANGE;
        return;
    }
    block = (area ? boot_area[area - 1] : user_area) + 512 * lba + (card.byte_addressed ? arg % 512 : 0);
    block_kind = 0;
    if (bad_left && area == card.bad_area && lba == card.bad_lba) {
        bad_left--;
        block_kind = card.bad;
    }
    state = DATA;
}

int card_command(uint32_t idx, uint32_t arg, uint32_t *resp)
{
    static const uint8_t needs[18] = { [2] = 1 << READY, [3] = 1 << IDENT, [6] = 1 << TRAN, [7] = 1 << STBY,
                                       [17] = 1 << TRAN };
    int answer = ANSWERED;

    settle();
    count_clocks();
    last_idx = idx;
    run.commands++;
    if (idx > 17 || !(1u << idx & 0x220CFu)) {
        t_fail("CMD%u is not in contract 3.1%s", idx, idx >= 23 && idx <= 38 ? ": it writes or erases" : "");
        return SILENT;
    }
    if (idx == 2)
        run.inits++;
    if (idx == 17 && run.asked++ < COUNT(run.ask)) {
        run.ask[run.asked - 1].area = part & 7u;
        run.ask[run.asked - 1].arg = arg;
        run.ask[run.asked - 1].data = 0;
    }
    CHECK(!start_again || !idx, "CMD%u after an answer that was damaged or missing: CMD0 was due", idx);
    start_again = 0;
    if (!idx)
        unproven = 0;
    CHECK(!unproven || (idx != 6 && idx != 17), "CMD%u, but CMD13 did not say that the last switch is done", idx);
    if (card.absent || (card.dies_at && run.commands >= card.dies_at) || !supplied ||
        now < supplied_at + MS(card.supply_ms) || !clock_hz || clocks < 74)
        return idx ? SILENT : NO_ANSWER_DUE;
    CHECK(clock_hz <= (idx && idx != 6 && idx < 8 ? 400000u : 20000000u), "CMD%u at %u Hz", idx, clock_hz);

    if (!idx) {                                         /* legal in every state, whatever DAT0 shows
                                                         * DAT0 상태와 무관하게 모든 상태에서 허용된다 */
        state = IDLE;
        part = PART_CONFIG;
        errors = 0;
        block = 0;
        if (card.stuck_busy == 1)
            busy_until = now;
        return NO_ANSWER_DUE;
    }
    if ((needs[idx] && !(needs[idx] >> state & 1u)) || (idx == 1 && state != IDLE) || (idx == 13 && state < STBY) ||
        state == OFF || ((idx == 6 || idx == 17) && low)) {
        errors |= ILLEGAL;
        return SILENT;
    }
    CHECK(idx != 1 || arg == 0x40FF8080u, "CMD1 with argument %08x", arg);
    CHECK((idx != 3 && idx != 7 && idx != 13) || arg == 0x10000u, "CMD%u with argument %08x: the RCA is 1", idx, arg);
    switch (idx) {
    case 1:
        *resp = 0x00FF8080u | (!card.byte_addressed != !card.says_other ? 0u : 1u << 30);
        if (polls >= card.cmd1_polls && now >= busy_until) {
            *resp |= 1u << 31;
            state = READY;
        } else {
            polls++;
        }
        break;
    case 2:
        *resp = 0x12345678;
        state = IDENT;
        break;
    case 3:
        *resp = status();
        state = STBY;
        break;
    case 7:
        *resp = status();
        state = TRAN;
        break;
    case 13:
        *resp = status();
        if (late_left && unproven) {
            late_left = 0;
            *resp = card.late == LATE_PRG ? (*resp & ~0x1E00u) | PRG << 9 : *resp & ~0x100u;
        }
        unproven = (*resp & 0x1F80u) != 0x0900u;
        break;
    case 6:
        *resp = status();
        cmd6(arg);
        break;
    default:
        cmd17(arg);
        if (run.asked <= COUNT(run.ask))
            run.ask[run.asked - 1].data = block != 0;
        *resp = status();
    }
    if (idx == card.mute) {
        answer = SILENT;
        start_again = 1;
    }
    if (run.commands == card.fault_at) {                /* the device did its work; only the answer suffers
                                                         * 장치는 작업을 마쳤고 응답에만 문제가 생긴다 */
        if (card.fault == FAULT_LOST)
            answer = SILENT;
        else if (card.fault == FAULT_GARBLED)
            answer = GARBLED;
        else if (idx == 1)                              /* CMD1 has no CRC: nobody can notice this one
                                                         * CMD1에는 CRC가 없어 이 오류를 알아챌 수 없다 */
            *resp ^= card.fault == FAULT_BIT31 ? 1u << 31 : 1u << 30;
        if (answer != ANSWERED) {
            *resp ^= 0x00100400u;
            start_again = 1;
        }
    }
    return answer;
}

const uint8_t *card_block(void)
{
    return state == DATA ? block : 0;
}

int card_block_bad(void)
{
    return block_kind;
}

void card_block_sent(void)
{
    state = TRAN;
    block = 0;
}

void card_end(void)
{
    /* A device without supply or clock, or a dead one, does not hear the CMD0 either; it has to be sent all the same.
     * 전원이나 클럭이 없거나 멈춘 장치는 CMD0도 듣지 못한다. 그래도 보내야 한다. */
    int dead = state == OFF || (card.dies_at && run.commands >= card.dies_at);

    CHECK(last_idx == 0 && (dead || (state == IDLE && part == PART_CONFIG)), "the last command was CMD%u, device state %u",
          last_idx, state);
}

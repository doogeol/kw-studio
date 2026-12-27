/* The stand-in firmware of the chain test. THIS IS NOT kw-rtos and not a part of it.
 *
 * On the chips with a Cortex-M0 this small program takes the place of kw-rtos as the third binary, because kw-rtos has no board with
 * one of them yet. The Cortex-M3 chip runs kw-rtos itself and has no test port, so this program cannot run there. It does what
 * contract 4.3 and 5.4 ask of a firmware as far as it can be seen from outside, and nothing else:
 *
 *   1. it believes the shared block only if r0, r1, version and CRC fit;
 *   2. it reads the request, and clears bits 15:0 and what is done of its own bits;
 *   3. it releases core 1 through the gate;
 *   4. if a trial was asked for and came back, it sets tried[0] of the image that is still pending;
 *   5. it waits for one line on the UART. If the line is CONFIRM_LINE, it sets the confirm word of the BL1 slot (when bl1_how is 2
 *      or 3), then that of its own slot (when fw_how is 2 or 3).
 *
 * It has no storage driver: state words go through the test port of the chain test (class TestPort in bench.py), which no chip has.
 * make_fw.py compiles it and passes UART_BASE, STACK_TOP, CONFIRM_LINE and TRIAL_BIT. It uses the stack and no variables in RAM.
 * 체인 테스트용 대체 펌웨어다. kw-rtos와 별개인 프로그램이다. Cortex-M0 칩용 보드가 kw-rtos에 아직 없어 이 작은 프로그램이 세
 * 번째 바이너리로 kw-rtos를 대신한다. Cortex-M3 칩은 kw-rtos 자체를 실행하고 테스트 포트가 없으므로 이 프로그램을 실행할 수
 * 없다. 외부에서 확인할 수 있는 범위에서 계약 4.3과 5.4가 펌웨어에 요구하는 일만 한다. 1. r0, r1, 버전, CRC가 맞을 때만 공유
 * 블록을 신뢰한다. 2. 요청을 읽고 비트 15:0과 자체 비트 중 처리한 것을 지운다. 3. 게이트로 코어 1의 실행을 허용한다. 4. 시험
 * 시작을 요청하고 돌아왔으면 아직 대기 중인 이미지의 tried[0]을 설정한다. 5. UART에서 한 줄을 기다린다. CONFIRM_LINE이면 BL1
 * slot의 확정 워드(bl1_how가 2 또는 3일 때)를 먼저 설정하고 자기 slot의 확정 워드(fw_how가 2 또는 3일 때)를 설정한다. 저장
 * 장치 드라이버가 없다. 상태 워드는 실제 칩에는 없는 체인 테스트의 테스트 포트(bench.py의 TestPort 클래스)를 거친다.
 * make_fw.py가 컴파일하며 UART_BASE, STACK_TOP, CONFIRM_LINE, TRIAL_BIT를 넘긴다. 스택만 쓰고 RAM에 변수는 두지 않는다. */
#include <stddef.h>
#include <stdint.h>

#define BOOT_WORD     0x4342574Bu       /* contract 7: r1 at the jump / 계약 7의 점프 시 r1 */
#define REQUEST_MAGIC 0x3151524Bu       /* contract 5.3 / 계약 5.3 */
#define GATE_STOP     0x53544F50u       /* contract 5.4 / 계약 5.4 */
#define GATE_SEEN     0x5345454Eu
#define GATE_GO       0x474F4F4Fu
#define CONFIRM_XOR   0x4B4F4B4Fu       /* contract 2.5 / 규약 2.5 */
#define TRIAL_XOR     0x4C495254u
#define TRIED_XOR     0x44495254u

struct gate { volatile uint32_t cmd, ack, entry; };

struct shared {                         /* contract 5: the first bytes of data RAM / 계약 5의 데이터 RAM 시작 바이트 */
    uint32_t vectors;
    uint32_t version, rom;
    uint8_t  medium, reset, cores, flags, bl1_slot, bl1_how, fw_slot, fw_how;
    uint8_t  reject[4];
    uint32_t bl1_version, clk_hz, crc;
    uint32_t rq_magic, rq_cmd, rq_check;
    struct gate gate[1];
};

struct port { volatile uint32_t medium, slot, offset, word; };
struct uart { volatile uint32_t data, status, ctrl, divider; };         /* class PlaceholderUart in hosts.py
     * hosts.py의 PlaceholderUart 클래스 */

#define PORT ((struct port *)0x4FFF0000u)
#define UART ((struct uart *)UART_BASE)

static void barrier(void)
{
    __asm volatile ("dmb" ::: "memory");
}

__attribute__((naked)) static void core1_main(void)
{
    __asm volatile ("1: wfe\n b 1b");   /* no stack: contract 5.4 leaves the stack pointer undefined
                                         * 계약 5.4에서 스택 포인터를 정하지 않으므로 스택을 쓰지 않는다. */
}

static uint32_t crc32(const uint8_t *p, uint32_t n)
{
    uint32_t crc = 0xFFFFFFFFu;

    while (n--) {
        crc ^= *p++;
        for (int bit = 0; bit < 8; bit++)
            crc = crc >> 1 ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static uint32_t slot_word(uint32_t slot, uint32_t offset)
{
    PORT->slot = slot;
    PORT->offset = offset;
    return PORT->word;
}

static void set_word(uint32_t slot, uint32_t offset, uint32_t xor)
{
    uint32_t value = slot_word(slot, 124) ^ xor;        /* bound to the image by its hdr_crc / hdr_crc로 이미지에 연결된다. */

    if (slot_word(slot, offset) != value)
        PORT->word = value;
}

static int is_set(uint32_t slot, uint32_t offset, uint32_t xor)
{
    return slot_word(slot, offset) == (slot_word(slot, 124) ^ xor);
}

static void put(const char *text)
{
    for (; *text; text++) {
        while (!(UART->status & 2u))    /* no room in the transmit FIFO / 송신 FIFO에 빈자리가 없다. */
            ;
        UART->data = (uint8_t)*text;
    }
}

static int confirm_asked(void)
{
    static const char want[] = CONFIRM_LINE;
    uint32_t at = 0;
    int same = 1;

    for (;;) {
        char c;

        while (!(UART->status & 1u))
            ;
        c = (char)UART->data;
        if (c == '\r')
            return same && at == sizeof want - 1;
        if (at >= sizeof want - 1 || c != want[at])
            same = 0;
        else
            at++;
    }
}

static void release_core1(struct gate *g)
{
    g->ack = 0;
    barrier();
    g->cmd = GATE_STOP;
    barrier();
    for (uint32_t i = 0; i < 10000u; i++) {             /* bounded: a core that does not answer stays where it is
                                                         * 대기 시간을 제한한다. 응답하지 않는 코어는 그 자리에 남는다. */
        if (g->ack == GATE_SEEN) {
            g->entry = (uint32_t)core1_main | 1u;
            barrier();
            g->cmd = GATE_GO;
            return;
        }
    }
    put("core 1 does not answer\r\n");
}

/* The one slot whose image waits for a trial that is over: trial set, not tried, not confirmed. 0 if there is none or more.
 * 시험이 끝났지만 이미지가 대기 중인 유일한 slot이다. trial만 설정됐고 tried와 confirmed는 설정되지 않았다. 없거나 여럿이면
 * 0이다. */
static uint32_t pending_slot(void)
{
    uint32_t found = 0;

    for (uint32_t slot = 1; slot <= 4; slot++)
        if (slot_word(slot, 0) == 0x474D494Bu && !is_set(slot, 0x200, CONFIRM_XOR) && is_set(slot, 0x210, TRIAL_XOR) &&
            !is_set(slot, 0x220, TRIED_XOR))
            found = found ? 5 : slot;
    return found <= 4 ? found : 0;
}

__attribute__((used, noreturn)) void standin_main(struct shared *s, uint32_t word)
{
    uint32_t trial_sent = 0;
    int on_trial;

    UART->divider = UART_DIVIDER;
    UART->ctrl = 0x301;                 /* on, 8N1, no interrupt / 켜짐, 8N1, 인터럽트 없음 */
    put("chain-test stand-in, not kw-rtos\r\n");
    if (word != BOOT_WORD || s->version != 1 || crc32((const uint8_t *)&s->version, 28) != s->crc) {
        put("no valid block\r\n");
        for (;;)
            ;
    }
    on_trial = s->fw_how == 2 || s->bl1_how == 2;
    if (s->rq_magic == REQUEST_MAGIC && s->rq_check == ~s->rq_cmd) {
        trial_sent = s->rq_cmd & TRIAL_BIT;
        s->rq_cmd = on_trial ? s->rq_cmd & 0xFFFF0000u : s->rq_cmd & 0xFFFF0000u & ~TRIAL_BIT;
        s->rq_check = ~s->rq_cmd;
    }
    if (s->cores > 1)
        release_core1(&s->gate[0]);
    PORT->medium = s->medium;
    if (s->medium != 4 && trial_sent && !on_trial) {
        uint32_t slot = pending_slot();

        if (slot)
            set_word(slot, 0x220, TRIED_XOR);
    }
    for (;;) {
        if (!confirm_asked() || s->medium == 4)
            continue;
        if (s->bl1_slot && s->bl1_how != 1)
            set_word(s->bl1_slot, 0x200, CONFIRM_XOR);
        if (s->fw_slot && s->fw_how != 1)
            set_word(s->fw_slot, 0x200, CONFIRM_XOR);
        put("confirmed\r\n");
    }
}

__attribute__((naked, used)) static void standin_start(void)
{
    __asm volatile ("ldr r3, =standin_main\n bx r3");   /* r0 and r1 go on untouched / r0과 r1은 그대로 넘긴다. */
}

__attribute__((section(".table"), used)) static const struct { uint32_t sp; void (*start)(void); } table = { STACK_TOP, standin_start };
